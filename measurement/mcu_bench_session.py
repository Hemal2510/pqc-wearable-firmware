"""Plan and analyze the isolated PPK2 session using the existing capture tools."""
import argparse
import csv
import json
import math
from pathlib import Path
import re
import subprocess
import sys

from analyze_gates import summarize
from data_recorder import read_samples
from energy_calculator import integrate

ROOT = Path(__file__).resolve().parent.parent
NAMES = ("Empty gate and settled idle", "ML-KEM key generation", "ML-KEM public-key import",
         "ML-KEM encapsulation", "ML-KEM decapsulation", "ML-DSA initialization",
         "ML-DSA key generation", "ML-DSA signing", "ML-DSA verification", "HKDF",
         "ChaCha20-Poly1305 encryption", "ChaCha20-Poly1305 decryption", "RNG initialization",
         "Steady RNG", "Hardware entropy API", "DRBG reseed", "Resident ML-KEM matrix expansion",
         "Isolated report pipeline")
EXPERIMENTS = {f"E{i:02}": ("resident-kem" if i == 16 else "primitive", i, name)
               for i, name in enumerate(NAMES)}
EXPERIMENTS.update({
    "R01": ("kem-library", 3, "Library cache flag only"),
    "R02": ("resident-kem", 3, "Imported public matrix"),
    "R03": ("resident-dsa", 7, "Signer public matrix"),
    "R04": ("resident-both", 17, "Combined residency"),
    "O01": ("thumb2", 3, "Thumb-2 versus C"),
    "O02": ("cpu128", 3, "128 MHz versus default clock"),
    "O03": ("speed", 3, "Speed versus default compiler optimization"),
    "O04": ("lto-control", 3, "Local ISR-table control"),
    "O05": ("lto", 3, "LTO with local ISR tables"),
})
REFERENCES = {"R01": "E03", "R02": "E03", "R03": "E07", "R04": "E17",
              "O01": "E03", "O02": "E03", "O03": "E03", "O04": "E03", "O05": "O04"}
COUNTS = {0: 30, 7: 150, 17: 75}
DURATIONS = {0: 12, 1: 45, 6: 75, 7: 75, 8: 45, 12: 45, 17: 90}


def settings(exp):
    profile, op, name = EXPERIMENTS[exp]
    count, duration = COUNTS.get(op, 60), DURATIONS.get(op, 30)
    directory = Path(f"build/research-matrix/{profile}-op{op}-n{count}-w0-idle100")
    return profile, op, name, count, duration, directory


def plan():
    print("| ID | Purpose | Profile | Op | D2 count | Capture after power-on |")
    print("|---|---|---|---:|---:|---:|")
    for exp in EXPERIMENTS:
        profile, op, name, count, duration, _ = settings(exp)
        print(f"| {exp} | {name} | {profile} | {op} | {count} | {duration} s |")
    for exp in EXPERIMENTS:
        profile, op, _, count, _, directory = settings(exp)
        print(f"\n### {exp}\n\n```powershell")
        print(f".\\measurement\\build_profile.ps1 -Profile {profile} -Operation {op} "
              f"-Iterations {count} -Warmup 0 -IdleMs 100")
        print(f"west flash -d {directory.as_posix()}")
        print("# Disconnect programming power and restore measurement wiring before capture.")
        print(f"py -3.12 measurement/mcu_bench_session.py capture {exp} r01 --port $Port "
              "--voltage 3.0 --hardware $Hardware --confirm-wiring")
        print(f"py -3.12 measurement/mcu_bench_session.py analyze {exp} r01 --voltage 3.0")
        print("```")


def run_script(name, *args):
    subprocess.run([sys.executable, str(ROOT / "measurement" / name), *map(str, args)],
                   cwd=ROOT, check=True)


def read_json(path):
    return json.loads(path.read_text(encoding="utf-8-sig"))


def capture(args, folder, directory):
    if folder.exists():
        raise ValueError("Run ID already exists. Use a fresh replicate suffix.")
    profile, op, _, _, duration, _ = settings(args.experiment)
    build = read_json(directory / "profile.json")
    config = directory / "zephyr/.config"
    lines = config.read_text().splitlines()
    if build["tracked_source_dirty"] or not build["controller_free"]:
        raise ValueError("Use a clean, isolated build.")
    if any(flag + "=y" in lines for flag in ("CONFIG_BT", "CONFIG_I2C", "CONFIG_SERIAL",
                                             "CONFIG_SOC_NRF53_CPUNET_ENABLE", "CONFIG_BOARD_ENABLE_CPUNET")):
        raise ValueError("Generated configuration contains an interfering subsystem.")
    count = settings(args.experiment)[3]
    required = ("CONFIG_WEARABLE_CRYPTO_BENCHMARK=y",
                f"CONFIG_WEARABLE_BENCH_OPERATION={op}",
                f"CONFIG_WEARABLE_BENCH_ITERATIONS={count}")
    if not all(line in lines for line in required) or build["profile"] != profile:
        raise ValueError("Firmware settings differ from experiment plan.")
    run_script("archive_build.py", directory, folder / "build")
    run_script("measure.py", "capture", "--port", args.port, "--millivolts",
               round(args.voltage * 1000), "--duration", args.duration or duration,
               "--pre-roll", 2, "--firmware-commit", build["firmware_commit"],
               "--hardware", args.hardware, "--conditions",
               f"{args.experiment} {args.run} {profile} op {op}; isolated synthetic input",
               "--board-mode", "nrf-only", "--results", folder, "--firmware-config",
               config, "--confirm-wiring")


def analyze(args, folder):
    count = settings(args.experiment)[3]
    files = list(folder.glob("*/raw.csv"))
    if len(files) != 1:
        raise ValueError("Expected one native capture under the run directory.")
    raw = files[0]
    meta = read_json(raw.parent / "metadata.json")
    capture_info = read_json(raw.parent / "capture.json")
    build = read_json(folder / "build/build.json")
    rate = capture_info["sample_rate_hz"]
    def samples():
        return read_samples(raw, "time_s", "current_ua", "digital", 1, 1)

    gates = {name: list(integrate(samples(), rate, bit))
             for name, bit in (("init", 0), ("operation", 2), ("success", 3))}
    expected = {"init": 1, "operation": count, "success": 1}
    errors = [f"{name} expected {expected[name]}, saw {len(windows)}"
              for name, windows in gates.items() if len(windows) != expected[name]]
    if not capture_info["complete"]:
        errors.append("PPK2 sample count failed completeness check")
    if any(not window.valid for windows in gates.values() for window in windows):
        errors.append("clipped gate or discontinuity")
    idle_ma = None
    if not errors:
        init, success = gates["init"][0], gates["success"][0]
        ops = gates["operation"]
        if not (init.end_s <= ops[0].start_s and ops[-1].end_s <= success.start_s
                and .015 <= success.end_s - success.start_s <= .030):
            errors.append("marker sequence or success pulse width")
        t0, t1 = success.end_s + 1, success.end_s + 3
        tail = integrate((sample for sample in samples() if t0 <= sample[0] < t1), rate)
        idle = next(tail, None)
        if idle is None or idle.samples < 1.99 * rate or not idle.valid:
            errors.append("missing settled idle tail")
        else:
            idle_ma = idle.metrics(args.voltage)["mean_ua"] / 1000
    if raw.parent.joinpath("error.txt").exists():
        errors.append("capture error")
    if abs(args.voltage - meta["millivolts"] / 1000) > .05:
        errors.append("measured voltage differs from source setpoint by >50 mV")
    manifest = dict(firmware_commit=meta["firmware_commit"],
                    dependency_revisions=build["revisions"],
                    source_digest=build["wolfssl_source_sha256"],
                    build_configuration=build["profile"], voltage=args.voltage,
                    clock_hz=128000000 if args.experiment == "O02" else 64000000,
                    clock_basis="configured / expected; reconcile with diagnostic evidence",
                    boundary="P22 DUT-side VDD_nRF; nRF ONLY", hardware=meta["hardware"],
                    workload=meta["conditions"], sample_rate_hz=rate,
                    gates={"init": 0, "operation": 2, "success": 3},
                    matched_idle_ma=idle_ma)
    (folder / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
    status = dict(experiment=args.experiment, run=args.run, errors=errors, expected=count,
                  observed=len(gates["operation"]), confirmed_failures=0 if not errors else None,
                  short_windows=sum(w.samples < 5 for w in gates["operation"]),
                  idle_ma=idle_ma)
    (folder / "acceptance.json").write_text(json.dumps(status, indent=2), encoding="utf-8")
    run_script("analyze_gates.py", raw, folder / "manifest.json", folder / "analysis", "--plot")
    print(json.dumps(status, indent=2))
    return bool(errors)


def aggregate(root):
    rows = []
    for path in sorted(root.glob("*/*/acceptance.json")):
        status = read_json(path)
        report = read_json(path.parent / "analysis/report.json")
        manifest = report["manifest"]
        with (path.parent / "analysis/windows.csv").open(newline="", encoding="utf-8") as stream:
            ops = [w for w in csv.DictReader(stream) if w["gate"] == "operation"]
        row = {**status, **{k: manifest[k] for k in ("voltage", "clock_hz", "boundary",
                                                      "hardware", "firmware_commit", "source_digest")}}
        row["idle_mw"] = None if row["idle_ma"] is None else row["idle_ma"] * row["voltage"]
        row["init_uj"] = report["gates"]["init"]["gross_uj"].get("mean")
        diagnostic = path.parent / "diagnostic.json"
        row["stack_used_bytes"] = read_json(diagnostic).get("stack_used_bytes") if diagnostic.exists() else None
        map_path = path.parent / "build/app-zephyr.map"
        if map_path.exists():
            # Size the target from the linker symbols when present; retain the map regardless.
            map_text = map_path.read_text(errors="replace")
            for region, symbol in (("flash_bytes", "_flash_used"),
                                   ("ram_bytes", "_image_ram_size")):
                match = re.search(r"(?m)^\s*(0x[0-9a-fA-F]+)\s+" + symbol + r"\s+=", map_text)
                row[region] = int(match[1], 16) if match else None
        accepted = not status["errors"] and not status["short_windows"]
        row["energy_resolved"] = accepted
        if accepted:
            row["first_uj"] = float(ops[0]["gross_uj"])
            row["peak_ma"] = max(float(w["peak_ma"]) for w in ops)
            warm = ops[1:]
            duration = sum(float(w["latency_ms"]) for w in warm)
            row["active_ma"] = sum(float(w["charge_uc"]) for w in warm) / duration
            row["active_mw"] = row["active_ma"] * row["voltage"]
            for metric in ("latency_ms", "gross_uj", "incremental_uj"):
                row.update({f"{metric}_{key}": val for key, val in
                            summarize([float(w[metric]) for w in warm]).items()})
        rows.append(row)
    keys = ("hardware", "boundary", "firmware_commit", "source_digest")

    def paired(row, experiment, allow_clock_change=False):
        return next((ref for ref in rows if ref["experiment"] == experiment
                     and ref["run"] == row["run"] and ref["energy_resolved"]
                     and abs(ref["voltage"] - row["voltage"]) <= .01
                     and all(ref[k] == row[k] for k in keys)
                     and (allow_clock_change or ref["clock_hz"] == row["clock_hz"])), None)

    for row in rows:
        exp = row["experiment"]
        if exp not in REFERENCES or not row["energy_resolved"]:
            continue
        if exp == "R02":
            flag_only = paired(row, "R01")
            expansion = paired(row, "E16")
            if flag_only and expansion:
                saving = flag_only["gross_uj_mean"] - row["gross_uj_mean"]
                if saving > 0:
                    row["matrix_only_break_even"] = math.ceil(expansion["gross_uj_mean"] / saving)
        reference = paired(row, REFERENCES[exp], allow_clock_change=exp == "O02")
        if reference is None:
            continue
        for metric in ("latency_ms", "gross_uj", "incremental_uj"):
            field = f"{metric}_mean"
            if reference[field] > 0:
                row[f"{metric}_improvement_pct"] = 100 * (reference[field] - row[field]) / reference[field]
        row["init_delta_uj"] = row["init_uj"] - reference["init_uj"]
        premium = row["init_delta_uj"] + row["first_uj"] - reference["first_uj"]
        saving = reference["gross_uj_mean"] - row["gross_uj_mean"]
        if exp in {"R02", "R03", "R04"} and saving > 0:
            row["setup_plus_first_break_even"] = 1 + math.ceil(max(0, premium) / saving)
    if not rows:
        raise ValueError("No analyzed runs.")
    columns = list(dict.fromkeys(key for row in rows for key in row))
    with (root / "results.csv").open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, columns)
        writer.writeheader()
        writer.writerows(rows)
    (root / "results.json").write_text(json.dumps(rows, indent=2), encoding="utf-8")
    resolved = [row for row in rows if row["energy_resolved"]]
    if resolved:
        import matplotlib.pyplot as plt
        labels = [f'{r["experiment"]}/{r["run"]}' for r in resolved]
        for field, ylabel, filename in (("gross_uj", "Gross energy (uJ)", "energy.png"),
                                        ("latency_ms", "Latency (ms)", "latency.png")):
            fig, ax = plt.subplots(figsize=(max(8, len(labels)*.27), 4), layout="constrained")
            ax.plot(labels, [r[field+"_median"] for r in resolved], "o", label="Median")
            ax.plot(labels, [r[field+"_p95"] for r in resolved], ".", label="P95")
            ax.tick_params(axis="x", rotation=90)
            ax.set_ylabel(ylabel)
            ax.legend()
            fig.savefig(root / filename, dpi=150)
            plt.close(fig)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--root", type=Path, default=ROOT / "build/mcu-bench-session")
    actions = parser.add_subparsers(dest="action", required=True)
    for action in ("plan", "aggregate"):
        actions.add_parser(action)
    for action in ("capture", "analyze"):
        command = actions.add_parser(action)
        command.add_argument("experiment", choices=EXPERIMENTS)
        command.add_argument("run")
        command.add_argument("--voltage", type=float, required=True)
        if action == "capture":
            command.add_argument("--port", required=True)
            command.add_argument("--hardware", required=True)
            command.add_argument("--duration", type=float)
            command.add_argument("--confirm-wiring", action="store_true", required=True)
    args = parser.parse_args()
    if args.action == "plan":
        plan()
    elif args.action == "aggregate":
        aggregate(args.root)
    else:
        if not re.fullmatch(r"r[0-9]+", args.run) or not 1.7 <= args.voltage <= 3.6:
            parser.error("Use a run name such as r01 and a valid VDD voltage.")
        folder = args.root / args.experiment / args.run
        if args.action == "capture":
            capture(args, folder, ROOT / settings(args.experiment)[-1])
        else:
            return analyze(args, folder)
    return 0


if __name__ == "__main__":
    sys.exit(main())
