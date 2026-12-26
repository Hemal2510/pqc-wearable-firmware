"""Regenerate the figure from the two experimenter-reported estimates."""
from pathlib import Path

import matplotlib.pyplot as plt


fig, ax = plt.subplots(figsize=(7, 2.6))
bars = ax.barh(["Optimized MCU", "B5 resident key"], [7.53, 7.283],
               color=["#58718a", "#197567"])
ax.bar_label(bars, labels=["≈ 7.53", "≈ 7.283"], padding=5)
ax.set(xlim=(0, 8.7), xlabel="Warm encapsulation latency (ms)",
       title="Experimenter-reported estimates")
ax.text(0, -.44, "Raw captures and aggregation are pending.",
        transform=ax.transAxes, fontsize=9)
fig.subplots_adjust(left=.23, bottom=.35, right=.96, top=.86)
fig.savefig(Path(__file__).with_name("reported-warm-encapsulation.png"), dpi=160)
