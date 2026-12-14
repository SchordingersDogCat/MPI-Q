#!/usr/bin/env python3
"""Standard weak/strong scaling figure for the SPE manuscript.

Reads the raw logs in results/standard_scaling/ (world sizes 2..12, 10 repeats,
four rounds per run; rounds 1--3 are steady state) and writes the GHZ-8
terminal-sampling scaling figure.  The displayed points are medians of the ten
per-run steady-round medians; shaded bands show the per-run range.
"""
from __future__ import annotations
import re, statistics
from pathlib import Path
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from plot_style import PALETTE, apply_nature_style, panel_label

ROOT = Path(__file__).resolve().parents[2]
DATA = ROOT / "results" / "standard_scaling"


def parse(path: Path):
    rows = []
    for line in path.read_text(errors="ignore").splitlines():
        m = re.search(r"sampling round (\d+):.*elapsed=([0-9.]+)ms", line)
        if m:
            rows.append((int(m.group(1)), float(m.group(2))))
    return [ms for rnd, ms in rows if rnd >= 1]


def run_medians(mode: str, n: int):
    vals = []
    for r in range(1, 11):
        rounds = parse(DATA / f"{mode}_w{n}_r{r}.txt")
        if rounds:
            vals.append(statistics.median(rounds))
    return vals


def stats(mode: str, n: int):
    vals = run_medians(mode, n)
    return statistics.median(vals), min(vals), max(vals)


workers = np.arange(1, 12)
weak_stats = [stats("weak", n) for n in range(2, 13)]
strong_stats = [stats("strong", n) for n in range(2, 13)]
weak = np.array([v[0] for v in weak_stats])
weak_lo = np.array([v[1] for v in weak_stats])
weak_hi = np.array([v[2] for v in weak_stats])
strong = np.array([v[0] for v in strong_stats])
strong_lo = np.array([v[1] for v in strong_stats])
strong_hi = np.array([v[2] for v in strong_stats])
weak_throughput = workers * 1_000_000 / (weak / 1000) / 1e6  # M samples/s
weak_tp_lo = workers * 1_000_000 / (weak_hi / 1000) / 1e6
weak_tp_hi = workers * 1_000_000 / (weak_lo / 1000) / 1e6
strong_speedup = strong[0] / strong
strong_sp_lo = strong[0] / strong_hi
strong_sp_hi = strong[0] / strong_lo

apply_nature_style()
fig, axes = plt.subplots(1, 2, figsize=(6.9, 2.55), constrained_layout=True)

# Weak scaling
ax = axes[0]
ax.fill_between(workers, weak_tp_lo, weak_tp_hi, color=PALETTE["blue"],
                alpha=0.12, linewidth=0)
ax.plot(workers, weak_throughput, marker="o", ms=3.2, lw=1.25,
        color=PALETTE["blue"], label="measured")
ax.plot(workers, weak_throughput[0] * workers, ls=(0, (4, 2)), lw=0.95,
        color=PALETTE["grey"], label="linear reference")
ax.axvline(9, color=PALETTE["orange"], ls=(0, (2, 2)), lw=0.8, zorder=0)
ax.annotate(f"{weak_throughput[8]:.0f} M samples/s\nat 9 workers",
            xy=(9, weak_throughput[8]), xytext=(4.6, 390),
            fontsize=6.2, color=PALETTE["grey"],
            arrowprops=dict(arrowstyle="-", lw=0.5, color=PALETTE["grey"],
                            shrinkA=1, shrinkB=3))
ax.set_xlabel("Quantum workers")
ax.set_ylabel("Aggregate throughput (M samples/s)")
ax.set_xticks(range(1, 12))
ax.set_xlim(0.7, 11.3)
ax.set_ylim(0, 520)
ax.set_title("GHZ-8 weak scaling (1M samples/worker)", loc="left",
             fontsize=8, fontweight="bold", pad=4)
ax.legend(loc="upper left", fontsize=6.2)
panel_label(ax, "a")

# Strong scaling
ax = axes[1]
ax.fill_between(workers, strong_sp_lo, strong_sp_hi, color=PALETTE["teal"],
                alpha=0.12, linewidth=0)
ax.plot(workers, strong_speedup, marker="s", ms=3.0, lw=1.25,
        color=PALETTE["teal"], label="measured")
ax.plot(workers, workers, ls=(0, (4, 2)), lw=0.95,
        color=PALETTE["grey"], label="ideal")
ax.axvline(9, color=PALETTE["orange"], ls=(0, (2, 2)), lw=0.8, zorder=0)
ax.annotate(f"{strong_speedup[8]:.2f}x at 9 workers",
            xy=(9, strong_speedup[8]), xytext=(3.6, 7.3),
            fontsize=6.2, color=PALETTE["grey"],
            arrowprops=dict(arrowstyle="-", lw=0.5, color=PALETTE["grey"],
                            shrinkA=1, shrinkB=3))
ax.set_xlabel("Quantum workers")
ax.set_ylabel("Speedup vs one worker")
ax.set_xticks(range(1, 12))
ax.set_xlim(0.7, 11.3)
ax.set_ylim(0, 11.5)
ax.set_title("GHZ-8 strong scaling (13.86M samples)", loc="left",
             fontsize=8, fontweight="bold", pad=4)
ax.legend(loc="upper left", fontsize=6.2)
panel_label(ax, "b")

out = Path(__file__).resolve().parent / "fig_standard_scaling"
fig.savefig(out.with_suffix(".pdf"), bbox_inches="tight")
fig.savefig(out.with_suffix(".png"), dpi=300, bbox_inches="tight")
plt.close(fig)
print(out.with_suffix(".pdf"))
