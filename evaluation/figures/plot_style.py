"""Shared Nature-style publication helpers for the SPE figures.

Figure scripts call :func:`apply_nature_style` so that all quantitative
figures share typography, stroke weights, and an accessible palette.  Each
script remains independently runnable.
"""
from __future__ import annotations

import matplotlib as mpl
from matplotlib.ticker import FuncFormatter, LogLocator, NullFormatter

# Okabe--Ito-derived palette with neutral greys.  Colours are chosen to remain
# distinguishable in the common forms of colour-vision deficiency.
PALETTE = {
    "blue": "#0072B2",
    "teal": "#009E73",
    "violet": "#CC79A7",
    "red": "#D55E00",
    "orange": "#E69F00",
    "grey": "#666666",
    "light_grey": "#D9D9D9",
}


def apply_nature_style() -> None:
    """Apply a restrained, vector-friendly publication style."""
    mpl.rcParams.update({
        "font.family": "sans-serif",
        "font.sans-serif": ["Arial", "Helvetica", "DejaVu Sans"],
        "svg.fonttype": "none",
        "pdf.fonttype": 42,
        "ps.fonttype": 42,
        "font.size": 7,
        "axes.labelsize": 8,
        "axes.titlesize": 8,
        "xtick.labelsize": 7,
        "ytick.labelsize": 7,
        "legend.fontsize": 6.5,
        "axes.spines.right": False,
        "axes.spines.top": False,
        "axes.linewidth": 0.7,
        "xtick.direction": "out",
        "ytick.direction": "out",
        "xtick.major.width": 0.6,
        "ytick.major.width": 0.6,
        "xtick.major.size": 2.8,
        "ytick.major.size": 2.8,
        "legend.frameon": False,
        "legend.handlelength": 1.6,
        "legend.handletextpad": 0.45,
        "lines.linewidth": 1.1,
        "lines.markersize": 3.0,
    })


def panel_label(ax, label: str) -> None:
    """Place a bold lowercase panel label just outside the top-left corner."""
    ax.text(
        -0.17, 1.03, label,
        transform=ax.transAxes,
        fontsize=8,
        fontweight="bold",
        ha="left",
        va="bottom",
        clip_on=False,
    )


def byte_label(value: float, _position=None) -> str:
    value = float(value)
    if value >= 1024 * 1024:
        return f"{value / (1024 * 1024):g} MiB"
    if value >= 1024:
        return f"{value / 1024:g} KiB"
    return f"{int(value)} B"


def configure_log_payload(ax) -> None:
    ax.set_xscale("log")
    ax.xaxis.set_major_formatter(FuncFormatter(byte_label))
    ax.xaxis.set_minor_locator(LogLocator(base=10, subs=(2, 5)))
    ax.xaxis.set_minor_formatter(NullFormatter())
