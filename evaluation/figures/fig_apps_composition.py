#!/usr/bin/env python3
"""Application-latency composition under the standard protocol (SPE Figure 5).

Panel a: total round time for GHZ-20, BV-16, and QAOA-12 at one, three, five,
seven, and nine workers.  Worker compute dominates every bar, so controller
and communication are summarized in the caption rather than drawn as
invisible slivers.  Panel b: per-evaluation composition for VQE-10 across the
same worker counts.
"""
from __future__ import annotations
import csv
from pathlib import Path
import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.patches import Patch
from plot_style import PALETTE, apply_nature_style, panel_label

ROOT = Path(__file__).resolve().parents[2]
CSV = ROOT / "results" / "standard_suite" / "fig_apps_composition.csv"

rows = list(csv.DictReader(CSV.open(encoding="utf-8")))
for r in rows:
    for k in ("controller", "communication", "worker", "total", "total_min",
              "total_max"):
        r[k] = float(r[k])
    r["workers"] = int(r["workers"])

WORKERS = (1, 3, 5, 7, 9)


def get(app, w):
    return next(r for r in rows if r["app"] == app and r["workers"] == w)


apply_nature_style()
fig, axes = plt.subplots(1, 2, figsize=(7.2, 2.66), constrained_layout=True,
                         gridspec_kw={"width_ratios": [1.62, 1.0]})

# Panel a: total times for sampling applications across worker counts.
ax = axes[0]
apps = [("ghz", "GHZ-20"), ("bv", "BV-16"), ("qaoa", "QAOA-12")]
x = np.arange(len(apps))
width = 0.17
offsets = (np.arange(len(WORKERS)) - (len(WORKERS) - 1) / 2) * width
greens = ("#D7F0E5", "#A6D9C8", "#4DB6A1", PALETTE["teal"],
          "#006B4F")
for j, w in enumerate(WORKERS):
    recs = [get(a, w) for a, _ in apps]
    vals = [r["total"] for r in recs]
    yerr = np.array([[r["total"] - r["total_min"] for r in recs],
                     [r["total_max"] - r["total"] for r in recs]])
    bars = ax.bar(x + offsets[j], vals, width, color=greens[j],
                  edgecolor="none", yerr=yerr, capsize=1.2,
                  error_kw={"elinewidth": 0.45, "ecolor": "#444444"},
                  label=f"{w} worker" if w == 1 else f"{w} workers")
    for b, r in zip(bars, recs):
        ax.annotate(f"{b.get_height():.0f}",
                    (b.get_x() + b.get_width() / 2, r["total_max"]),
                    xytext=(0, 1.5), textcoords="offset points",
                    ha="center", va="bottom", fontsize=5.1)
ax.set_xticks(x, [label for _, label in apps])
ax.set_ylabel("Round time (ms)")
ax.set_ylim(0, 1000)
ax.set_yticks(range(0, 1001, 200))
ax.set_title("Sampling applications", loc="left", fontsize=8,
             fontweight="bold", pad=4)
ax.legend(loc="lower right", bbox_to_anchor=(1.0, 1.02), ncol=5,
          fontsize=5.1, handlelength=0.7, columnspacing=0.55,
          handletextpad=0.22)
panel_label(ax, "a")

# Panel b: VQE per-evaluation composition across worker counts.
ax = axes[1]
ctrl = [get("vqe", ww)["controller"] / get("vqe", ww)["total"] * 100
        for ww in WORKERS]
comm = [get("vqe", ww)["communication"] / get("vqe", ww)["total"] * 100
        for ww in WORKERS]
work = [get("vqe", ww)["worker"] / get("vqe", ww)["total"] * 100
        for ww in WORKERS]
x = np.arange(len(WORKERS))
colors = {"worker": PALETTE["teal"],
          "communication": PALETTE["blue"],
          "controller": PALETTE["orange"]}
labels = {"worker": "Worker compute", "communication": "Communication",
          "controller": "Controller"}
bottom = np.zeros(len(WORKERS))
for key, vals in (("worker", work), ("communication", comm),
                  ("controller", ctrl)):
    ax.bar(x, vals, 0.58, bottom=bottom, color=colors[key],
           edgecolor="white", lw=0.4, label=labels[key])
    for i, v in enumerate(vals):
        if v >= 4:
            ax.text(i, bottom[i] + v / 2, f"{v:.1f}%", ha="center",
                    va="center", fontsize=6.0,
                    color="white" if key != "controller" else "black")
    bottom += np.array(vals)
for i, ww in enumerate(WORKERS):
    total = get("vqe", ww)["total"]
    ax.text(i, 101, f"{total:.3f}", ha="center", va="bottom",
            fontsize=5.6, color="#333333")
ax.set_xticks(x, [str(w) for w in WORKERS])
ax.set_xlabel("Quantum workers")
ax.set_ylim(0, 128)
ax.set_yticks(range(0, 101, 20))
ax.set_ylabel("Share of per-evaluation time (%)")
ax.set_title("VQE-10", loc="left", fontsize=8, fontweight="bold", pad=4)
handles = [Patch(facecolor=colors[k], edgecolor="none")
           for k in ("worker", "communication", "controller")]
ax.legend(handles, [labels[k] for k in ("worker", "communication", "controller")],
          loc="upper right", bbox_to_anchor=(1.0, 1.0), ncol=3,
          fontsize=5.2, handlelength=0.7, handletextpad=0.25,
          columnspacing=0.8, borderaxespad=0.3)
panel_label(ax, "b")

out = Path(__file__).resolve().parent / "fig_apps_composition"
fig.savefig(out.with_suffix(".pdf"), bbox_inches="tight")
fig.savefig(out.with_suffix(".png"), dpi=300, bbox_inches="tight")
plt.close(fig)
print(out.with_suffix(".pdf"))
