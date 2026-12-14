#!/usr/bin/env python3
"""Communication overhead of MPI-Q's hybrid layer over raw OpenMPI.

Figure-level claim: MPI-Q adds a visible wrapper overhead for tiny messages
(the selected median ratios span 0.97--2.53x) and converges toward raw
OpenMPI at larger payloads, with remaining differences comparable to the
host's run-to-run variability.  MPI-Q does not implement a transport, so the
comparison is a wrapper-overhead check, not a claim of a faster network path.
The top legend names the operations; the caption states that solid lines are
MPI-Q and dashed lines are raw OpenMPI.

Source data: figures/source_data/latency_compare.csv and
figures/source_data/collectives_compare.csv.
"""
from __future__ import annotations

import csv
import sys
from pathlib import Path

import matplotlib as mpl
import matplotlib.pyplot as plt
import numpy as np
from matplotlib.lines import Line2D
from matplotlib.ticker import FuncFormatter, NullFormatter

from plot_style import PALETTE, apply_nature_style, configure_log_payload, panel_label

apply_nature_style()

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "scripts"))
from audit_panel_alignment import require_matplotlib_panel_alignment

FIG_DIR = Path(__file__).resolve().parent
DATA = FIG_DIR / "source_data"


def read_latency():
    with (DATA / "latency_compare.csv").open(encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    for row in rows:
        row["payload_bytes"] = int(row["payload_bytes"])
        for key in ("median_us", "p99_us", "max_us"):
            row[key] = float(row[key])
    return rows


def read_collectives():
    with (DATA / "collectives_compare.csv").open(encoding="utf-8") as f:
        rows = list(csv.DictReader(f))
    for row in rows:
        row["ranks"] = int(row["ranks"])
        row["payload_bytes"] = int(row["payload_bytes"])
        for key in ("median_us", "p99_us", "max_us"):
            row[key] = float(row[key])
    return rows


def latency_series(rows, impl):
    selected = [r for r in rows if r["implementation"] == impl]
    return (
        np.array([r["payload_bytes"] for r in selected]),
        np.array([r["median_us"] / 1000.0 for r in selected]),
        np.array([r["p99_us"] / 1000.0 for r in selected]),
    )


def collective_series(rows, ranks, op, impl):
    selected = [
        r for r in rows
        if r["ranks"] == ranks and r["operation"] == op
        and r["implementation"] == impl and r["operation"] != "barrier"
    ]
    return (
        np.array([r["payload_bytes"] for r in selected]),
        np.array([r["median_us"] / 1000.0 for r in selected]),
    )


def main():
    latency = read_latency()
    coll = read_collectives()
    # Log guard: all tabulated times are strictly positive.
    for rows in (latency, coll):
        if any(r["median_us"] <= 0 for r in rows):
            raise ValueError("log axes require positive medians")

    fig, axes = plt.subplots(1, 3, figsize=(7.0, 2.6))
    fig.subplots_adjust(left=0.065, right=0.995, bottom=0.24, top=0.76,
                        wspace=0.52)
    ax_a, ax_b, ax_c = axes

    # (a) two-rank Send/Recv round trip.
    send_color = PALETTE["orange"]
    x, med, p99 = latency_series(latency, "MPI-Q")
    ax_a.plot(x, med, color=send_color, marker="o", ms=3.0, lw=1.1,
              label="MPI-Q median")
    ax_a.plot(x, p99, color=send_color, marker="o", ms=2.2, lw=0.8,
              ls=(0, (1, 1.5)), alpha=0.65, label="MPI-Q p99")
    xr, medr, _ = latency_series(latency, "OpenMPI")
    ax_a.plot(xr, medr, color=PALETTE["grey"], marker="s", ms=2.8, lw=1.0,
              ls=(0, (4, 2)), label="OpenMPI median")
    configure_log_payload(ax_a)
    ax_a.set_xlim(6, 1.5e6)
    ax_a.set_ylim(0.0002, 1.0)
    assert min(r["median_us"] for r in latency) > 0
    assert min(r["p99_us"] for r in latency) > 0
    ax_a.set_yscale("log")
    ax_a.set_xticks([8, 1024, 1048576])
    ax_a.set_yticks([0.001, 0.01, 0.1, 1.0])
    ax_a.yaxis.set_major_formatter(FuncFormatter(lambda v, p: f"{v:g}"))
    ax_a.yaxis.set_minor_formatter(NullFormatter())
    ax_a.set_xlabel("Payload size")
    ax_a.set_ylabel("Round-trip time (ms)", labelpad=1.5)
    ax_a.annotate("p99", xy=(x[-1], p99[-1]), xytext=(3, 5),
                  textcoords="offset points", ha="right", va="bottom",
                  fontsize=6.2, color=send_color, alpha=0.9)
    ax_a.text(0.98, 0.04, "2 ranks", transform=ax_a.transAxes,
              ha="right", va="bottom", fontsize=6.5, color=PALETTE["grey"])

    colors = {
        "bcast": PALETTE["blue"],
        "gather": PALETTE["teal"],
        "scatter": PALETTE["red"],
        "allgather": PALETTE["violet"],
    }
    labels = {"bcast": "Bcast", "scatter": "Scatter", "gather": "Gather",
              "allgather": "Allgather"}
    markers = {"bcast": "o", "scatter": "D", "gather": "s", "allgather": "^"}
    for ax, ranks in ((ax_b, 4), (ax_c, 12)):
        for op in ("bcast", "scatter", "gather", "allgather"):
            px, py = collective_series(coll, ranks, op, "MPI-Q")
            ax.plot(px, py, color=colors[op], marker=markers[op],
                    ms=2.8, lw=1.0, ls="-", label=f"{labels[op]} (MPI-Q)")
            px, py = collective_series(coll, ranks, op, "OpenMPI")
            ax.plot(px, py, color=colors[op], marker=markers[op],
                    ms=2.5, lw=0.9, ls=(0, (3, 2)), mfc="white",
                    label=f"{labels[op]} (OpenMPI)")
        configure_log_payload(ax)
        ax.set_xlim(6, 1e5)
        ax.set_ylim(0.0001, 1.0)
        assert min(r["median_us"] for r in coll
                   if r["ranks"] == ranks) > 0
        ax.set_yscale("log")
        ax.set_xticks([8, 1024, 65536])
        ax.set_yticks([0.001, 0.01, 0.1, 1.0])
        ax.yaxis.set_major_formatter(FuncFormatter(lambda v, p: f"{v:g}"))
        ax.yaxis.set_minor_formatter(NullFormatter())
        ax.set_xlabel("Payload size")
        ax.set_ylabel("Collective time (ms)", labelpad=1.5)
        ax.text(0.98, 0.04, f"{ranks} ranks", transform=ax.transAxes,
                ha="right", va="bottom", fontsize=6.5, color=PALETTE["grey"])

    # One shared legend: color/marker names the operation.  The caption
    # states that solid lines are MPI-Q and dashed lines are raw OpenMPI.
    handles = [
        Line2D([0], [0], color=send_color, lw=1.0, marker="o", ms=2.8,
               label="Send/Recv"),
    ] + [
        Line2D([0], [0], color=colors[op], lw=1.0, marker=markers[op],
               ms=2.8, label=labels[op])
        for op in ("bcast", "scatter", "gather", "allgather")
    ]
    fig.legend(handles=handles, loc="upper center", ncol=5,
               bbox_to_anchor=(0.5, 1.02), columnspacing=1.1,
               handlelength=1.8, handletextpad=0.45, fontsize=6.5)

    panel_label(ax_a, "a")
    panel_label(ax_b, "b")
    panel_label(ax_c, "c")
    qa = FIG_DIR / "qa"
    qa.mkdir(parents=True, exist_ok=True)
    require_matplotlib_panel_alignment(
        fig,
        json_out=qa / "fig_communication.alignment.json",
        overlay_svg=qa / "fig_communication.alignment.svg",
        tolerance_pt=1.5,
        gutter_tolerance_pt=1.5,
        require_panel_labels=True,
        strict=True,
    )
    fig.savefig(FIG_DIR / "fig_communication.pdf", bbox_inches="tight")
    fig.savefig(FIG_DIR / "fig_communication.svg", bbox_inches="tight")
    fig.savefig(FIG_DIR / "fig_communication.png", dpi=300,
                bbox_inches="tight")
    fig.savefig(FIG_DIR / "fig_communication.tiff", dpi=600,
                bbox_inches="tight",
                pil_kwargs={"compression": "tiff_lzw"})
    plt.close(fig)


if __name__ == "__main__":
    main()
