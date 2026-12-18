"""Offline PPK2 analysis without any instrument power control."""
import argparse
import json
import math
import shutil
from datetime import datetime, timezone
from pathlib import Path

from data_recorder import read_samples
from energy_calculator import integrate
from plot_generator import plot_windows
from statistical_analysis import summarize


def main():
    cli = argparse.ArgumentParser()
    commands = cli.add_subparsers(dest="command", required=True)
    commands.add_parser("check")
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
    args = cli.parse_args()
    if args.command == "check":
        print("Offline CSV analysis available. No PPK2 commands sent.")
        return 0

    if not math.isfinite(args.voltage) or args.voltage <= 0:
        cli.error("voltage must be positive")
    if not math.isfinite(args.sample_rate) or args.sample_rate <= 0:
        cli.error("sample rate must be positive")

    if args.expected_windows is not None and args.expected_windows <= 0:
        cli.error("expected windows must be positive")

    out = args.results / datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%S.%fZ")
    out.mkdir(parents=True)
    raw = out / "raw.csv"
    shutil.copyfile(args.csv, raw)
    (out / "metadata.json").write_text(json.dumps(vars(args), default=str, indent=2),
                                       encoding="utf-8")
    try:
        if args.server_events is not None:
            shutil.copyfile(args.server_events, out / "server-events.jsonl")
        samples = read_samples(raw, args.time_column, args.current_column,
                               args.digital_column if args.digital_bit is not None else None,
                               {"s": 1, "ms": .001, "us": .000001}[args.time_unit],
                               {"uA": 1, "mA": 1000, "A": 1000000}[args.current_unit])
        windows = [window.metrics(args.voltage)
                   for window in integrate(samples, args.sample_rate, args.digital_bit)]
        valid = [window for window in windows if window["valid"]]
        failed = [window for window in windows if not window["valid"]]
        count_matches = args.expected_windows is None or len(windows) == args.expected_windows
        results = {"windows": windows, "failed_windows": failed,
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


if __name__ == "__main__":
    raise SystemExit(main())
