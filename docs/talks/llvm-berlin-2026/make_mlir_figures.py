#!/usr/bin/env python3
"""MLIR-backend figure for the LLVM Meetup Berlin talk.

Usage:
    python3 make_mlir_figures.py data/mlir-backend.json img/

The numbers come from data/mlir-backend.json: the conditionalSum kernel
(data/mlir-demo/MlirDemo.cpp) compiled 30 times per process on main @ 6b2bb6d,
read from Nautilus's own compilation statistics. See that file for the method.
"""
import json
import sys
from pathlib import Path

import matplotlib.pyplot as plt

import make_figures as mf  # shared style (fonts, colors, background)

PHASES = [
    # key, label, color, text color inside the bar
    ("tracing_and_ir", "Tracing + Nautilus IR", "#13806F", "white"),
    ("mlir_generation", "MLIR generation", "#257de0", "white"),
    ("mlir_passes", "MLIR passes + lowering to llvm dialect", "#9cc4f2", mf.TEXT),
    ("setup_other", "Context setup, other", "#DADADA", mf.TEXT),
    ("llvm_ir_and_optimizer", "LLVM IR + optimizer", "#5B5B5B", "white"),
    ("machine_code", "Machine code", "#A3A3A3", mf.TEXT),
]


def fig_mlir_breakdown(d, out):
	rows = [("o3", "-O3 (default)"), ("o0", "-O0")]
	fig, ax = plt.subplots(figsize=(9, 4.1))
	ys = [1, 0]
	for (key, label), y in zip(rows, ys):
		b = d["breakdown_ms"][key]
		total = sum(b.values())
		x = 0.0
		for phase, plabel, color, tcolor in PHASES:
			w = b[phase]
			ax.barh(y, w, left=x, height=0.52, color=color, edgecolor="#FAFAFA", linewidth=1.5)
			if w / 16.0 > 0.11:
				ax.text(x + w / 2, y, f"{w:.1f} ms", ha="center", va="center", color=tcolor, fontsize=12.5,
				        fontweight="bold" if phase in ("llvm_ir_and_optimizer", "machine_code") else "normal")
			x += w
		ax.text(total + 0.25, y, f"{total:.1f} ms", va="center", ha="left", fontsize=14, fontweight="bold",
		        color=mf.TEXT)
		mlir = b["mlir_generation"] + b["mlir_passes"]
		llvm = b["llvm_ir_and_optimizer"] + b["machine_code"]
		ax.text(0, y + 0.37, f"{label}:  MLIR {mlir / total:.0%},  LLVM {llvm / total:.0%}", ha="left",
		        va="bottom", fontsize=13, color=mf.MUTED)
	ax.set_yticks([])
	ax.spines["left"].set_visible(False)
	ax.set_xlim(0, 18)
	ax.set_ylim(-0.55, 1.75)
	ax.set_xlabel("Compile time of one kernel (conditionalSum), ms")
	ax.grid(axis="x", color=mf.GRID, linewidth=0.8)
	ax.set_axisbelow(True)
	handles = [plt.Rectangle((0, 0), 1, 1, color=c) for _, _, c, _ in PHASES]
	ax.legend(handles, [l for _, l, _, _ in PHASES], ncol=3, frameon=False, loc="upper center",
	          bbox_to_anchor=(0.5, -0.2), fontsize=11.5, handlelength=1.1, columnspacing=1.4)
	fig.tight_layout()
	fig.savefig(Path(out) / "fig_mlir_breakdown.png", dpi=200)
	plt.close(fig)


def main():
	d = json.loads(Path(sys.argv[1]).read_text())
	Path(sys.argv[2]).mkdir(parents=True, exist_ok=True)
	fig_mlir_breakdown(d, sys.argv[2])


if __name__ == "__main__":
	main()
