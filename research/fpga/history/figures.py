"""Generate vector figures from the frozen evidence inventory."""
import csv
from pathlib import Path

import matplotlib.pyplot as plt
from matplotlib.ticker import MaxNLocator

ROOT = Path(__file__).resolve().parent
OUT = ROOT / "figures"
OUT.mkdir(exist_ok=True)
plt.rcParams.update({"font.size": 10, "axes.spines.top": False,
                     "axes.spines.right": False, "pdf.fonttype": 42})


def read(name):
    with (ROOT / name).open(newline="", encoding="utf-8") as stream:
        return list(csv.DictReader(stream))


def save(fig, name):
    fig.tight_layout()
    for suffix in ("pdf", "svg"):
        fig.savefig(OUT / f"{name}.{suffix}", bbox_inches="tight")
    plt.close(fig)


historical = read("historical.csv")
profiles = read("profiles.csv")
fig, ax = plt.subplots(figsize=(8, 3.3))
for field, label in zip(("keygen_ms", "encaps_ms", "decaps_ms"),
                        ("Key generation", "Encapsulation", "Decapsulation")):
    ax.plot([float(row[field]) if row[field] else float("nan") for row in historical],
            marker="o", label=label)
ax.set(xticks=range(len(historical)), xticklabels=[row["profile"] for row in historical],
       ylabel="Reported latency (ms)", yscale="log", title="Original campaign and MCU reference")
ax.tick_params(axis="x", rotation=32)
ax.legend(frameon=False, ncol=3)
save(fig, "historical")

fig, ax = plt.subplots(figsize=(7.5, 3.1))
labels = ["v4 FPGA", "Experiment 7", "Uncached MCU", "Optimized MCU", "B5 warm"]
bars = ax.barh(labels, [678, 45.34, 15.76, 7.53, 7.283], color=["#526780"] * 3 + ["#188170"] * 2)
ax.bar_label(bars, labels=["678", "45.34", "15.76", "7.53", "7.283"], padding=4)
ax.set(xscale="log", xlim=(1, 1800), xlabel="Reported encapsulation latency (ms)",
       title="Cross-campaign context | differing timing boundaries")
ax.invert_yaxis()
save(fig, "comparison")

fig, axes = plt.subplots(1, 2, figsize=(8, 3.4))
wire = profiles[:7]
for ax, field, unit in zip(axes, ("min_wire_B", "min_frames"), ("Bytes", "Frames")):
    ax.barh([r["profile"] for r in wire], [int(r[field]) for r in wire], color="#346d8a")
    ax.set(xlabel=unit, title="B0 historical count; others minima")
    ax.xaxis.set_major_locator(MaxNLocator(5, integer=True))
    ax.invert_yaxis()
save(fig, "wire")

fig, axes = plt.subplots(1, 2, figsize=(7.4, 3))
designs = [profiles[i] for i in (0, 4, 6)]
for ax, field, label in zip(axes, ("comb", "fmax_mhz"), ("Packed COMB cells", "Routed fabric fmax (MHz)")):
    ax.bar([r["profile"] for r in designs], [float(r[field]) for r in designs], color="#346d8a")
    ax.set(ylabel=label)
axes[1].axhline(24, linestyle="--", color="#923a30", label="24 MHz constraint")
axes[1].legend(frameon=False)
save(fig, "resources")

fig, axes = plt.subplots(1, 2, figsize=(9, 3.7), gridspec_kw={"width_ratios": [2, 1]})
phase_rows = read("experiment7-phases.csv")
for j, (field, label) in enumerate((("encaps_ms", "Encapsulation"), ("decaps_ms", "Decapsulation"))):
    axes[0].barh([i + (j - .5) * .34 for i in range(len(phase_rows))],
                 [float(row[field]) for row in phase_rows], height=.32, label=label)
axes[0].set(yticks=range(len(phase_rows)), yticklabels=[r["phase"] for r in phase_rows],
            xlabel="Reported phase counter (ms)", title="Experiment 7, supplied trial 1")
axes[0].invert_yaxis()
axes[0].legend(frameon=False, fontsize=8, loc="lower right")
axes[1].bar([r["profile"] for r in designs], [int(r["core_cycles"]) / 1000 for r in designs],
            color="#346d8a")
axes[1].set(ylabel="Thousands of simulated cycles", title="Different operation scopes")
save(fig, "phases")

fig, axes = plt.subplots(1, 2, figsize=(8, 3.2))
jobs = range(1, 21)
axes[0].plot(jobs, [9.612 / n for n in jobs], color="#188170")
axes[0].set(xlabel="Encapsulations per key load", ylabel="Added ms per operation",
            title="Cold provisioning wire floor / reuse")
for rate in (4, 8):
    axes[1].plot([4, 5, 6, 7], [t - 0.5 - 9.424 / rate for t in (4, 5, 6, 7)],
                 marker="o", label=f"{rate} MHz ideal")
axes[1].set(xlabel="Target wall time (ms)", ylabel="Remaining core budget (ms)",
            title="After wire + 0.5 ms service allowance")
axes[1].legend(frameon=False)
save(fig, "projection")


def diagram(name, rows, title):
    fig, ax = plt.subplots(figsize=(9, 1 + .92 * len(rows)))
    ax.set(xlim=(0, 1), ylim=(0, len(rows) + .5))
    ax.axis("off")
    ax.set_title(title, loc="left", fontweight="bold")
    for i, (heading, boxes) in enumerate(rows):
        y = len(rows) - i - .35
        ax.text(.015, y + .29, heading, weight="bold", fontsize=9)
        for j, label in enumerate(boxes):
            x = (j + .5) / len(boxes)
            ax.text(x, y - .05, label, ha="center", va="center", fontsize=9,
                    bbox={"boxstyle": "round,pad=.35", "facecolor": "#eef5f8", "edgecolor": "#57738b"})
            if j:
                boundary = j / len(boxes)
                ax.annotate("", (boundary + .015, y - .05), (boundary - .015, y - .05),
                            arrowprops={"arrowstyle": "->", "color": "#39576d"})
    save(fig, name)


diagram("evolution", [
    ("MCU-only", ["Sensor / report", "wolfSSL KEM and ML-DSA", "BLE / server"]),
    ("Early FPGA, each transform", ["MCU packs input", "SPI LOAD / RUN", "FPGA butterfly + RAM", "SPI READ / MCU resumes"]),
    ("Protocol 2, matrix boundary", ["MCU G and sampling", "Packed y", "FPGA 4 dot products", "MCU errors and packing"]),
    ("Protocol 3, KEM boundary", ["MCU fresh m", "FPGA G and CBD", "FPGA polynomial engine", "FPGA compress; MCU commit"]),
], "Functional partition by generation")
diagram("b5", [
    ("Cold setup", ["Validate ek on MCU", "Decode t and expand A^T", "Load 12 polys + H(ek)", "Commit public cache"]),
    ("Warm hashing and sample", ["32-byte m", "G(m || H(ek))", "K and PRF seed", "Seven SHAKE256 / CBD"]),
    ("Polynomial schedule", ["Three forward NTTs", "12 products / MACs", "Four inverse NTTs", "Add e and message"]),
    ("Completion", ["Compress u at 10 bits", "Compress v at 4 bits", "Read c || K + CRC", "Scrub, then publish"]),
], "B5 operations and ownership")
diagram("datapath", [
    ("Polynomial engine", ["Twiddle / gamma ROM", "Butterfly and reducer", "Pair products / MAC", "Two parity RAM banks"]),
    ("Resident slots", ["0–2: ephemeral y", "3–6: inverse outputs", "7–15: A^T", "16–18: t"]),
    ("Compact Keccak round", ["Read 64-bit lanes", "Column parity / theta", "Rotate and permute", "Row chi + iota"]),
    ("Keccak storage", ["State lane store", "Alternate lane store", "Parity and row registers", "Scrub on clear"]),
], "Resident storage and shared datapaths")
diagram("sequence", [
    ("Cold path | separate setup interval", ["Import and validate", "12 packed loads", "Hash load and status", "First encapsulation"]),
    ("Warm path | sequential dependencies", ["ENCAP 36 B", "BUSY + STATUS", "READ 1,126 B", "CLEAN + STATUS"]),
    ("Measurement points | conceptual", ["SCLK: wire clocks", "BUSY: fabric duration", "UART: firmware totals", "Rail: pending energy"]),
], "Cold and warm transactions (not to scale)")
