"""Analyze synchronized PPK2 CSV gates with an explicit run manifest."""
import argparse
import csv
import json
import math
import statistics
from dataclasses import asdict
from pathlib import Path

from data_recorder import read_samples
from energy_calculator import integrate


def summarize(values):
    if not values:
        return {}
    ordered = sorted(values)

    def percentile(p):
        index = (len(ordered) - 1) * p
        low, high = math.floor(index), math.ceil(index)
        return ordered[low] + (ordered[high] - ordered[low]) * (index - low)

    return dict(mean=statistics.mean(values), median=statistics.median(values),
                stdev=statistics.stdev(values) if len(values) > 1 else None,
                min=ordered[0], max=ordered[-1], p05=percentile(.05),
                p95=percentile(.95), p99=percentile(.99))


def analyze(samples, rate, voltage, gates, idle_ma):
    windows = []
    for name, bit in gates.items():
        for window in integrate(samples, rate, bit):
            metrics = window.metrics(voltage)
            duration = metrics["duration_s"]
            windows.append(dict(asdict(window), gate=name, overlaps=set(),
                                latency_ms=duration * 1000,
                                mean_ma=None if not duration else metrics["mean_ua"] / 1000,
                                peak_ma=window.peak_ua / 1000,
                                mean_mw=None if not duration else metrics["mean_power_uw"] / 1000,
                                gross_uj=metrics["energy_uj"],
                                incremental_uj=None if idle_ma is None else
                                metrics["energy_uj"] - idle_ma * 1000 * voltage * duration))
    windows.sort(key=lambda row: row["start_s"])
    active = []
    for row in windows:
        active = [other for other in active if other["end_s"] > row["start_s"]]
        if row["end_s"] > row["start_s"]:
            for other in active:
                other["overlaps"].add(row["gate"])
                row["overlaps"].add(other["gate"])
            active.append(row)
    for row in windows:
        row["overlaps"] = sorted(row["overlaps"])
    return windows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("capture", type=Path)
    parser.add_argument("manifest", type=Path)
    parser.add_argument("output", type=Path)
    parser.add_argument("--plot", action="store_true")
    args = parser.parse_args()
    manifest = json.loads(args.manifest.read_text(encoding="utf-8"))
    required = {"firmware_commit", "dependency_revisions", "build_configuration",
                "clock_hz", "voltage", "boundary", "workload", "sample_rate_hz", "gates"}
    if missing := required - manifest.keys():
        parser.error(f"missing manifest fields: {sorted(missing)}")
    rate, voltage, gates = (manifest[key] for key in ("sample_rate_hz", "voltage", "gates"))
    if not all(math.isfinite(n) and n > 0 for n in (rate, voltage)):
        parser.error("sample rate and voltage must be positive")
    if not gates or any(type(bit) is not int or not 0 <= bit < 8 for bit in gates.values()):
        parser.error("gates must assign channels 0–7")
    if len(set(gates.values())) != len(gates):
        parser.error("each enabled gate must use a distinct channel")
    columns = manifest.get("columns", {})
    read_args = (args.capture, columns.get("time", "time_s"),
                 columns.get("current", "current_ua"), columns.get("digital", "digital"),
                 columns.get("time_scale", 1), columns.get("current_scale", 1))
    # Reopen the capture for each channel to bound sample memory on long PPK2 runs.
    class Capture:
        def __iter__(self):
            return read_samples(*read_args)

    capture = Capture()
    idle = manifest.get("matched_idle_ma")
    if idle is not None and not (math.isfinite(idle) and idle >= 0):
        parser.error("matched_idle_ma must be finite and nonnegative")
    windows = analyze(capture, rate, voltage, gates, idle)
    fields = ("mean_ma", "peak_ma", "mean_mw", "gross_uj", "incremental_uj", "latency_ms")
    summary = {}
    operation_failures = manifest.get("operation_failures", {})
    if operation_failures.keys() - gates.keys():
        parser.error("operation failure counts must name configured gates")
    for name in gates:
        rows = [row for row in windows if row["gate"] == name]
        valid = [row for row in rows if row["valid"]]
        failures = operation_failures.get(name)
        if failures is not None and (type(failures) is not int or not 0 <= failures <= len(rows)):
            parser.error(f"operation failure count for {name} exceeds observed windows")
        summary[name] = dict(count=len(rows), valid=len(valid), incomplete=len(rows)-len(valid),
                             failures=failures, failure_rate=failures / len(rows)
                             if failures is not None and rows else None,
                             overlapping=sum(bool(row["overlaps"]) for row in rows),
                             **{field: summarize([row[field] for row in valid
                                                  if row[field] is not None])
                                for field in fields})
    workload = next(integrate(capture, rate), None)
    if workload is None:
        parser.error("capture is empty")
    delivery = manifest.get("delivery")
    if delivery is not None:
        attempts, accepted = delivery["attempted"], delivery["authenticated"]
        if type(attempts) is not int or type(accepted) is not int or not 0 <= accepted <= attempts:
            parser.error("delivery counts must satisfy 0 <= authenticated <= attempted")
        delivery = dict(delivery, failure_rate=(attempts - accepted) / attempts if attempts else None,
                        gross_uj_per_authenticated_report=workload.charge_uc * voltage / accepted
                        if accepted and workload.valid else None)
    args.output.mkdir(parents=True, exist_ok=True)
    workload_metrics = workload.metrics(voltage)
    workload_metrics.update(mean_ma=workload_metrics["mean_ua"] / 1000,
                            peak_ma=workload.peak_ua / 1000,
                            mean_mw=workload_metrics["mean_power_uw"] / 1000)
    report = dict(manifest=manifest, gates=summary, workload=workload_metrics, delivery=delivery)
    (args.output / "report.json").write_text(json.dumps(report, indent=2), encoding="utf-8")
    with (args.output / "windows.csv").open("w", newline="", encoding="utf-8") as stream:
        writer = csv.DictWriter(stream, fieldnames=("gate", "start_s", "end_s", "samples",
                                  "charge_uc", "peak_ua", "valid", "overlaps", *fields))
        writer.writeheader()
        writer.writerows(windows)
    lines = ["# PPK2 gate analysis", "", "Valid windows include concurrent rail loads.", "",
             "| Gate | Count | Incomplete | Overlapping | Median µJ | P95 ms |",
             "|---|---:|---:|---:|---:|---:|"]
    for name, row in summary.items():
        energy = row["gross_uj"].get("median", float("nan"))
        latency = row["latency_ms"].get("p95", float("nan"))
        lines.append(f'| {name} | {row["count"]} | {row["incomplete"]} | '
                     f'{row["overlapping"]} | {energy:.3g} | {latency:.3g} |')
    (args.output / "report.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    if args.plot:
        import matplotlib.pyplot as plt

        groups = [(name, [row["gross_uj"] for row in windows
                          if row["valid"] and row["gate"] == name]) for name in gates]
        groups = [(name, values) for name, values in groups if values]
        if groups:
            fig, ax = plt.subplots(layout="constrained")
            ax.boxplot([values for _, values in groups])
            ax.set_xticks(range(1, len(groups) + 1), [name for name, _ in groups], rotation=30)
            ax.set_ylabel("Gross gate energy (µJ)")
            fig.savefig(args.output / "energy.png", dpi=160)
            plt.close(fig)


if __name__ == "__main__":
    main()
