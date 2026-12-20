"""Capture PPK2 traces and analyze current, GPIO gates, and server outcomes."""
import argparse
import json
import math
import shutil
from datetime import datetime, timezone
from pathlib import Path

PROFILES = ("baseline", "benchmark", "routine", "idle", "sensor-only",
            "ble-only", "periodic", "operation")

from data_recorder import read_samples
from energy_calculator import integrate
from plot_generator import plot_windows
from ppk2_controller import capture, discover
from statistical_analysis import summarize
from system_experiment import summarize_server_events


def main():
    cli = argparse.ArgumentParser()
    commands = cli.add_subparsers(dest="command", required=True)
    check = commands.add_parser("check")
    check.add_argument("--ppk2", action="store_true", help="list USB ports without opening them")
    live = commands.add_parser("capture", help="record a configured nRF5340 VDD source-meter run")
    live.add_argument("--port", required=True)
    live.add_argument("--millivolts", required=True, type=int)
    live.add_argument("--duration", required=True, type=float)
    live.add_argument("--pre-roll", type=float, default=1)
    live.add_argument("--firmware-commit", required=True)
    live.add_argument("--hardware", required=True)
    live.add_argument("--conditions", required=True)
    live.add_argument("--results", type=Path, default=Path("results"))
    live.add_argument("--confirm-wiring", action="store_true")
    report = commands.add_parser("report", help="analyze a raw or Nordic CSV export")
    report.add_argument("csv", type=Path)
    report.add_argument("--voltage", type=float, required=True)
    report.add_argument("--sample-rate", type=float, required=True)
    report.add_argument("--firmware-commit", required=True)
    report.add_argument("--conditions", required=True)
    report.add_argument("--hardware", required=True)
    report.add_argument("--digital-bit", type=int, choices=range(8))
    report.add_argument("--time-column", default="time_s")
    report.add_argument("--current-column", default="current_ua")
    report.add_argument("--digital-column", default="digital")
    report.add_argument("--time-unit", choices=("s", "ms", "us"), default="s")
    report.add_argument("--current-unit", choices=("uA", "mA", "A"), default="uA")
    report.add_argument("--results", type=Path, default=Path("results"))
    report.add_argument("--expected-windows", type=int)
    report.add_argument("--server-events", type=Path)
    report.add_argument("--no-plots", action="store_true")
    for command in (live, report):
        command.add_argument("--profile", choices=PROFILES)
        command.add_argument("--board-mode", choices=("default", "nrf-only"))
        command.add_argument("--firmware-config", type=Path, nargs="+",
                             help="archive app and network-core generated configs")
    report.add_argument("--start-s", type=float, help="first timestamp to include")
    report.add_argument("--end-s", type=float, help="last timestamp to include")
    args = cli.parse_args()
    if args.command == "check":
        if args.ppk2:
            try:
                for port in discover():
                    print(f"{port.device}  {port.description}")
            except ImportError as exc:
                cli.error(str(exc))
        print("Offline CSV analysis available. No PPK2 commands sent.")
        return 0

    for config in args.firmware_config or []:
        if not config.is_file():
            cli.error(f"configuration file does not exist: {config}")

    if args.command == "capture":
        if not args.confirm_wiring:
            cli.error("verify source-meter wiring and voltage before passing --confirm-wiring")
        try:
            ports = {port.device for port in discover()}
        except ImportError as exc:
            cli.error(str(exc))
        if args.port not in ports:
            cli.error("selected port was not identified as a PPK2")
        out = new_result_directory(args)
        try:
            result = capture(args.port, args.millivolts, args.duration, args.pre_roll, out)
        except (Exception, KeyboardInterrupt) as exc:
            (out / "error.txt").write_text(repr(exc), encoding="utf-8")
            cli.exit(1, f"{out}: {exc}\n")
        (out / "capture.json").write_text(json.dumps(result, indent=2), encoding="utf-8")
        print(out.resolve())
        return 0 if result["complete"] else 1

    if not math.isfinite(args.voltage) or args.voltage <= 0:
        cli.error("voltage must be positive")
    if not math.isfinite(args.sample_rate) or args.sample_rate <= 0:
        cli.error("sample rate must be positive")

    if args.expected_windows is not None and args.expected_windows <= 0:
        cli.error("expected windows must be positive")

    for boundary in (args.start_s, args.end_s):
        if boundary is not None and not math.isfinite(boundary):
            cli.error("trace boundaries must be finite")
    if args.start_s is not None and args.end_s is not None and args.start_s >= args.end_s:
        cli.error("trace start must precede trace end")

    out = new_result_directory(args)
    raw = out / "raw.csv"
    try:
        shutil.copyfile(args.csv, raw)
        server_summary = None
        if args.server_events is not None:
            events = out / "server-events.jsonl"
            shutil.copyfile(args.server_events, events)
            with events.open(encoding="utf-8-sig") as stream:
                server_summary = summarize_server_events(stream)
        samples = read_samples(raw, args.time_column, args.current_column,
                               args.digital_column if args.digital_bit is not None else None,
                               {"s": 1, "ms": .001, "us": .000001}[args.time_unit],
                               {"uA": 1, "mA": 1000, "A": 1000000}[args.current_unit])
        if args.start_s is not None or args.end_s is not None:
            samples = trace_window(samples, args.start_s, args.end_s)
        windows = [window.metrics(args.voltage)
                   for window in integrate(samples, args.sample_rate, args.digital_bit)]
        valid = [window for window in windows if window["valid"]]
        failed = [window for window in windows if not window["valid"]]
        count_matches = args.expected_windows is None or len(windows) == args.expected_windows
        results = {"windows": windows, "failed_windows": failed,
                   "server": server_summary,
                   "expected_windows": args.expected_windows,
                   "window_count_matches": count_matches,
                   "complete": bool(valid) and not failed and count_matches,
                   "summary": {field: summarize([window[field] for window in valid])
                               for field in ("duration_s", "energy_uj", "charge_uc",
                                             "peak_ua", "mean_ua", "mean_power_uw")}}
        (out / "analysis.json").write_text(json.dumps(results, indent=2), encoding="utf-8")
        if valid and not args.no_plots:
            plot_windows(out, valid)
        print(out.resolve())
        return 0 if results["complete"] else 1
    except (ValueError, OSError, ImportError) as exc:
        (out / "error.txt").write_text(str(exc), encoding="utf-8")
        cli.exit(1, f"{out}: {exc}\n")



def trace_window(samples, start_s, end_s):
    """Keep original timestamps and let gate analysis flag clipped markers."""
    for sample in samples:
        if start_s is not None and sample[0] < start_s:
            continue
        if end_s is not None and sample[0] > end_s:
            break
        yield sample


def new_result_directory(args):
    out = args.results / datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S.%fZ")
    out.mkdir(parents=True)
    (out / "metadata.json").write_text(json.dumps(vars(args), default=str, indent=2),
                                       encoding="utf-8")
    for index, config in enumerate(args.firmware_config or [], start=1):
        shutil.copyfile(config, out / f"firmware-config-{index}.txt")
    return out


if __name__ == "__main__":
    raise SystemExit(main())
