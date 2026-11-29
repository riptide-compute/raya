#!/usr/bin/env python3
"""Draws docs/images/raya-vs-c-speedup.png from the medians in docs/benchmarks.md.

Usage: python3 benchmarks/raya_vs_c/speedup_chart.py [output.png]
Needs matplotlib. Every number here is a ratio from docs/benchmarks.md (other / Raya);
change both together.
"""
import os
import sys

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib.ticker import FixedLocator, NullFormatter

BLUE = "#007AFF"
LIGHT = "#66AEFF"
INK = "#000000"
GREY = "#333333"
FAINT = "#888888"

# (label, primary ratio, primary text, secondary ratio or None, secondary text)
ROWS = [
    ("exact int8 matrix multiply, 2048³", 84.5, "84× vs C loops", 84.2, "84.2× vs C++ loops"),
    ("exact int8 matrix multiply, 1024³", 67.9, "68× vs C loops", 66.7, "66.7× vs C++ loops"),
    ("float64 multiply, one core, 1024³", 2.52, "2.5× vs Accelerate, one core each", None, ""),
    ("binary-trees", 1.54, "1.54× vs C", 1.97, "1.97× vs C++"),
    ("exact geometry", 1.66, "1.66× vs C", 1.68, "1.68× vs C++"),
    ("float32 multiply, 1024³", 1.38, "1.38× vs Accelerate", None, ""),
    ("spectral-norm", 1.25, "1.25× vs C", 1.25, "1.25× vs C++"),
    ("hash map vs C++", None, "", 1.32, "1.32× vs C++"),
]


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = sys.argv[1] if len(sys.argv) > 1 else os.path.join(
        here, "..", "..", "docs", "images", "raya-vs-c-speedup.png")
    plt.rcParams["font.family"] = "Helvetica Neue"

    fig, ax = plt.subplots(figsize=(11.2, 6.045), dpi=200)
    h = 0.38
    for i, (label, p, ptext, s, stext) in enumerate(ROWS):
        y = len(ROWS) - 1 - i
        if p is not None:
            ax.barh(y + h / 2, p - 0.95, height=h, left=0.95, color=BLUE)
            ax.text(p * 1.07, y + h / 2, ptext, va="center", ha="left",
                    fontsize=13, fontweight="bold", color=BLUE)
        if s is not None:
            ax.barh(y - h / 2, s - 0.95, height=h, left=0.95, color=LIGHT)
            ax.text(s * 1.07, y - h / 2, stext, va="center", ha="left",
                    fontsize=13, color="#4A90E2")

    ax.set_xscale("log")
    ax.set_xlim(0.95, 420)
    ax.set_ylim(-0.7, len(ROWS) - 0.3)
    ax.axvline(1.0, color=GREY, linewidth=1.2)
    ax.set_yticks(range(len(ROWS)))
    ax.set_yticklabels([r[0] for r in reversed(ROWS)], fontsize=15, color=GREY)
    ax.xaxis.set_major_locator(FixedLocator([1, 10, 100]))
    ax.set_xticklabels(["1×", "10×", "100×"], fontsize=15, color=GREY)
    ax.xaxis.set_minor_formatter(NullFormatter())
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
    for side in ("left", "bottom"):
        ax.spines[side].set_color("#BBBBBB")
    ax.tick_params(axis="y", length=4, color="#BBBBBB")
    ax.set_xlabel("times faster than C / C++ (log scale; 1× = same speed)",
                  fontsize=15, color=GREY, labelpad=12)
    ax.set_title("Raya vs C and C++: how many times faster", fontsize=21,
                 fontweight="bold", color=INK, pad=16)
    fig.text(0.5, 0.025,
             "Apple M5 Pro · clang 21 -O3 · median of 15 runs · "
             "Accelerate = Apple's BLAS · details in docs/benchmarks.md",
             ha="center", fontsize=10.5, color=FAINT)
    fig.subplots_adjust(left=0.285, right=0.98, top=0.89, bottom=0.2)
    fig.savefig(out, dpi=200, facecolor="white")
    print(out)


if __name__ == "__main__":
    main()
