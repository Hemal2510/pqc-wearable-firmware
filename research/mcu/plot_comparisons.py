"""Regenerate the comparison plots and table from the archived capture summaries."""

import json
from pathlib import Path

import matplotlib.pyplot as plt


HERE = Path(__file__).resolve().parent
GROUPS = {
    "resident": ("Public matrix residency", {
        "E03": "ML-KEM reference", "R01": "Library flag only", "R02": "Resident ML-KEM",
        "E07": "ML-DSA reference", "R03": "Resident ML-DSA",
        "E17": "Report crypto reference", "R04": "Resident report crypto",
    }),
    "mcu-variants": ("ML-KEM encapsulation build variants", {
        "E03": "Reference C, 64 MHz", "O01": "Thumb-2", "O02": "128 MHz",
        "O03": "Compiler speed", "O04": "Local ISR tables", "O05": "Local ISR tables + LTO",
    }),
}
METRICS = (
    ("gross_uj_mean", "Mean gross energy (µJ)"),
    ("latency_ms_mean", "Mean latency (ms)"),
    ("flash_bytes", "Linked flash (KiB)"),
    ("ram_bytes", "Linked RAM (KiB)"),
)


def main():
    rows = json.loads((HERE / "results.json").read_text(encoding="utf-8"))
    primary = {row["experiment"]: row for row in rows
               if row["run"] == "r01" and row["energy_resolved"]}
    comparisons = (
        ("ML-KEM-768 encapsulation", "E03", "R02"),
        ("ML-DSA-65 signing", "E07", "R03"),
        ("Isolated report cryptography", "E17", "R04"),
    )
    lines = ["# Primary resident comparisons", "",
             "| Operation | Reference (µJ) | Resident (µJ) | Reduction |",
             "|---|---:|---:|---:|"]
    for name, reference, resident in comparisons:
        before = primary[reference]["gross_uj_mean"]
        after = primary[resident]["gross_uj_mean"]
        lines.append(f"| {name} ({reference} → {resident}) | {before:,.2f} | "
                     f"{after:,.2f} | {100 * (before - after) / before:.2f}% |")
    (HERE / "headline-comparisons.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    for filename, (title, labels) in GROUPS.items():
        figure, axes = plt.subplots(2, 2, figsize=(12, 7), layout="constrained")
        figure.suptitle(f"{title} · primary capture r01")
        for axis, (key, unit) in zip(axes.flat, METRICS):
            subset = [(experiment, label, primary[experiment][key])
                      for experiment, label in labels.items()
                      if experiment in primary and primary[experiment].get(key) is not None]
            divisor = 1024 if key.endswith("_bytes") else 1
            axis.barh([f"{experiment} {label}" for experiment, label, _ in subset],
                      [value / divisor for _, _, value in subset], color="#216b82")
            axis.invert_yaxis()
            axis.set_xlabel(unit)
            axis.grid(axis="x", alpha=0.2)
            axis.set_axisbelow(True)
        figure.savefig(HERE / f"{filename}.png", dpi=140)
        plt.close(figure)


if __name__ == "__main__":
    main()
