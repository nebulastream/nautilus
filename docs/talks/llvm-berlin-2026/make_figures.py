#!/usr/bin/env python3
"""Figures for the LLVM Meetup Berlin talk, built from the CI benchmark data.

Usage:
    git fetch origin pages --depth=1
    git show FETCH_HEAD:dev/bench/data.js > data.js
    python3 make_figures.py data.js out/

0.4 variants (suffix _v04) from same-machine runs of main and nautilus-0.4:
    python3 make_figures.py --local data/local-0.4-vs-main.json out/

Every number comes from the latest run in data.js (GitHub Actions, ubuntu-24.04,
Clang 21, Release; see .github/workflows/benchmark.yml). The tiering figure is a
model computed from those measurements and says so on the figure.
"""
import json
import math
import statistics
import sys
from pathlib import Path

import matplotlib

matplotlib.use("Agg")
import matplotlib.pyplot as plt
from matplotlib import font_manager
from matplotlib.colors import LinearSegmentedColormap, LogNorm

# ---------------------------------------------------------------- style
for f in font_manager.findSystemFonts():
	if "Inter" in f:
		font_manager.fontManager.addfont(f)
plt.rcParams.update({
    "font.family": "Inter",
    "font.size": 13,
    "axes.edgecolor": "#BDBDBD",
    "axes.labelcolor": "#4A4A4A",
    "xtick.color": "#4A4A4A",
    "ytick.color": "#4A4A4A",
    "axes.spines.top": False,
    "axes.spines.right": False,
    "figure.facecolor": "#FAFAFA",
    "axes.facecolor": "#FAFAFA",
    "savefig.facecolor": "#FAFAFA",
})
TEXT = "#191919"
MUTED = "#666666"
GRID = "#E3E3E3"

# One color per backend, the same on every figure (validated categorical order).
BACKENDS = [
    # key in data, label, color
    ("mlir", "MLIR → LLVM", "#257de0"),
    ("asmjit", "AsmJit", "#f47230"),
    ("tbc_jit", "tbc copy-and-patch", "#00b894"),
    ("tbc_interp", "tbc interpreter", "#f2a600"),
    ("bc", "bc interpreter", "#ee7fac"),
    ("cpp", "C++ (clang)", "#008a17"),
]
COLOR = {k: c for k, _, c in BACKENDS}
LABEL = {k: l for k, l, _ in BACKENDS}

UNIT = {"ns": 1e-9, "us": 1e-6, "ms": 1e-3, "s": 1.0}


def load(path):
	s = Path(path).read_text()
	d = json.loads(s[s.index("{"):].rstrip().rstrip(";"))
	run = d["entries"]["Tracing Benchmark"][-1]
	vals = {b["name"]: b["value"] * UNIT[b["unit"]] for b in run["benches"]}
	return run, vals


def comp_key(backend):
	# The compile benchmark builds tbc in its default (interpreter) mode; the
	# copy-and-patch mode reuses the same bytecode, so the same cost is used.
	return {"tbc_jit": "tbc", "tbc_interp": "tbc"}.get(backend, backend)


def fmt_time(sec):
	if sec >= 1e-3:
		return f"{sec * 1e3:.3g} ms"
	if sec >= 1e-6:
		return f"{sec * 1e6:.3g} µs"
	return f"{sec * 1e9:.3g} ns"


def time_axis(ax, which="x"):
	ticks = [1e-6, 1e-5, 1e-4, 1e-3, 1e-2, 1e-1]
	labels = ["1 µs", "10 µs", "100 µs", "1 ms", "10 ms", "100 ms"]
	(ax.set_xticks if which == "x" else ax.set_yticks)(ticks)
	(ax.set_xticklabels if which == "x" else ax.set_yticklabels)(labels)


KERNELS = ["add", "ifThenElse", "deeplyNestedIfElse", "loop", "ifInsideLoop", "loopDirectCall",
           "pointerLoop", "staticLoop", "fibonacci", "gcd", "nestedIf10", "nestedIf100", "chainedIf10",
           "chainedIf100", "chainedIf10Region", "chainedIf100Region"]


# ---------------------------------------------------------------- F1 compile latency
def fig_compile(v, out, suffix=""):
	order = [b for b in ["bc", "tbc_interp", "asmjit", "mlir", "cpp"] if f"comp_{comp_key(b)}_add" in v]
	labels = {"bc": "bc", "tbc_interp": "tbc", "asmjit": "AsmJit", "mlir": "MLIR → LLVM", "cpp": "C++ (clang)"}
	fig, ax = plt.subplots(figsize=(9.0, 3.9))
	for i, b in enumerate(order):
		xs = sorted(v[f"comp_{comp_key(b)}_{k}"] for k in KERNELS)
		med = statistics.median(xs)
		ax.scatter(xs, [i] * len(xs), s=60, color=COLOR[b], alpha=0.55, edgecolors="#FAFAFA", linewidths=1.5,
		           zorder=3)
		ax.plot([med, med], [i - 0.28, i + 0.28], color=TEXT, lw=2.2, zorder=4)
		ax.text(max(xs) * 1.35, i, f"median {fmt_time(med)}", va="center", fontsize=12.5, color=TEXT)
	ax.set_yticks(range(len(order)))
	ax.set_yticklabels([labels[b] for b in order], fontsize=13.5, color=TEXT)
	ax.set_xscale("log")
	ax.set_xlim(2e-6, 0.4)
	time_axis(ax)
	ax.grid(axis="x", color=GRID, lw=1)
	ax.set_axisbelow(True)
	ax.spines["left"].set_visible(False)
	ax.tick_params(axis="y", length=0)
	ax.set_xlabel("Backend compile time per kernel (log scale)  ·  one dot per kernel, 16 kernels", fontsize=12,
	              color=MUTED)
	ax.invert_yaxis()
	fig.tight_layout()
	fig.savefig(out / f"fig_compile_latency{suffix}.png", dpi=220)
	plt.close(fig)


# ---------------------------------------------------------------- F2 execution heatmap
EXEC_KERNELS = [("sum", "array sum\n(10 MiB)"), ("fibonacci", "fibonacci\nloop"), ("perfComposite", "composite\nkernel"),
                ("internalCall", "internal\ncalls"), ("externalCall", "external\ncalls")]


def fig_exec(v, out, suffix=""):
	order = [b for b in ["mlir", "asmjit", "tbc_jit", "tbc_interp", "bc", "cpp"] if f"exec_{b}_sum" in v]
	rows = []
	for b in order:
		rows.append([v[f"exec_{b}_{k}"] / v[f"exec_mlir_{k}"] for k, _ in EXEC_KERNELS])
	cmap = LinearSegmentedColormap.from_list("div", ["#1757ac", "#84b9f3", "#EFEFEF", "#f4a0a0", "#c0262b"])
	norm = LogNorm(vmin=1 / 60, vmax=60)
	fig, ax = plt.subplots(figsize=(9.0, 4.0))
	ax.imshow(rows, cmap=cmap, norm=norm, aspect="auto")
	for i, r in enumerate(rows):
		for j, x in enumerate(r):
			txt = f"{x:.2f}×" if x < 10 else f"{x:.0f}×"
			dark = x > 12 or x < 1 / 12
			ax.text(j, i, txt, ha="center", va="center", fontsize=13.5, color="#FFFFFF" if dark else TEXT,
			        fontweight="bold" if order[i] == "asmjit" else "normal")
	ax.set_xticks(range(len(EXEC_KERNELS)))
	ax.set_xticklabels([l for _, l in EXEC_KERNELS], fontsize=12, color=TEXT)
	ax.xaxis.tick_top()
	ax.set_yticks(range(len(order)))
	ax.set_yticklabels([LABEL[b] for b in order], fontsize=13, color=TEXT)
	ax.tick_params(length=0)
	for s in ax.spines.values():
		s.set_visible(False)
	ax.set_xticks([x - 0.5 for x in range(1, len(EXEC_KERNELS))], minor=True)
	ax.set_yticks([y - 0.5 for y in range(1, len(order))], minor=True)
	ax.grid(which="minor", color="#FAFAFA", lw=3)
	ax.tick_params(which="minor", length=0)
	fig.text(0.99, 0.015, "Execution time relative to MLIR  (blue = faster than MLIR, red = slower)", ha="right",
	         fontsize=11.5, color=MUTED)
	fig.tight_layout(rect=(0, 0.04, 1, 1))
	fig.savefig(out / f"fig_exec_relative{suffix}.png", dpi=220)
	plt.close(fig)


# ---------------------------------------------------------------- F3 pareto
N_SUM = 1024 * 1024 * 10 // 4  # elements in the array-sum benchmark


def frontend(v):
	return v["completing_trace_pointerLoop"] + v["ir_pointerLoop"]


def fig_pareto(v, out, suffix=""):
	fig, ax = plt.subplots(figsize=(9.0, 4.1))
	offsets = {"mlir": (10, 6), "asmjit": (10, -16), "tbc_jit": (10, -4), "tbc_interp": (10, -4), "bc": (10, -4),
	           "cpp": (-12, 10)}
	ha = {"cpp": "right"}
	for b, label, c in BACKENDS:
		if f"exec_{b}_sum" not in v:
			continue
		x = frontend(v) + v[f"comp_{comp_key(b)}_pointerLoop"]
		y = v[f"exec_{b}_sum"] / N_SUM * 1e9
		ax.scatter([x], [y], s=150, color=c, edgecolors="#FAFAFA", linewidths=2, zorder=3)
		ax.annotate(f"{label}", (x, y), textcoords="offset points", xytext=offsets[b], fontsize=13, color=TEXT,
		            ha=ha.get(b, "left"), va="center")
	ax.set_xscale("log")
	ax.set_yscale("log")
	ax.set_xlim(5e-6, 0.06)
	ax.set_ylim(0.3, 40)
	time_axis(ax)
	ax.set_yticks([0.5, 1, 2, 5, 10, 20])
	ax.set_yticklabels(["0.5", "1", "2", "5", "10", "20"])
	ax.grid(color=GRID, lw=1)
	ax.set_axisbelow(True)
	ax.set_xlabel("Time to compile (trace + IR + backend), log scale", fontsize=12, color=MUTED)
	ax.set_ylabel("ns per element, array sum", fontsize=12, color=MUTED)
	ax.text(6e-6, 0.36, "better ↙", fontsize=12, color=MUTED)
	fig.tight_layout()
	fig.savefig(out / f"fig_pareto{suffix}.png", dpi=220)
	plt.close(fig)


# ---------------------------------------------------------------- F4 break-even
def spread(ys, gap):
	"""Push label positions (log space) apart so no two are closer than gap decades."""
	items = sorted(ys.items(), key=lambda kv: kv[1])
	out, last = {}, None
	for k, y in items:
		ly = math.log10(y)
		if last is not None and ly - last < gap:
			ly = last + gap
		out[k] = 10 ** ly
		last = ly
	return out


def fig_breakeven(v, out, suffix="", slow="bc"):
	import numpy as np
	n = np.logspace(2, 9, 400)
	fig, ax = plt.subplots(figsize=(9.0, 4.1))
	end = {}
	for b in [slow, "tbc_jit", "asmjit", "mlir"]:
		c0 = frontend(v) + v[f"comp_{comp_key(b)}_pointerLoop"]
		r = v[f"exec_{b}_sum"] / N_SUM
		ax.plot(n, c0 + n * r, color=COLOR[b], lw=2.4, zorder=3)
		end[b] = (c0, r)
	for b, y in spread({b: c0 + 1e9 * r for b, (c0, r) in end.items()}, 0.42).items():
		ax.text(1.2e9, y, LABEL[b], va="center", fontsize=12.5, color=TEXT)

	def cross(a, b):
		(ca, ra), (cb, rb) = end[a], end[b]
		return (cb - ca) / (ra - rb)

	for a, b, txt_xy in [("tbc_jit", "asmjit", (1.3e2, 0.12)), ("asmjit", "mlir", (1.3e2, 4.0))]:
		x = cross(a, b)
		y = end[a][0] + x * end[a][1]
		ax.scatter([x], [y], s=60, color=TEXT, zorder=4)
		cnt = f"{x / 1e6:.0f} M" if x > 1e6 else f"{x / 1e3:.1f} k"
		ax.annotate(f"{LABEL[b]} pays off after ≈{cnt} elements", (x, y), xytext=txt_xy, fontsize=12.5,
		            color=TEXT, arrowprops=dict(arrowstyle="-", color=MUTED, lw=1, shrinkA=2, shrinkB=4))
	ax.set_xscale("log")
	ax.set_yscale("log")
	ax.set_xlim(1e2, 1e9)
	ax.set_ylim(5e-6, 30)
	ax.set_xticks([1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8, 1e9])
	ax.set_xticklabels(["100", "1 k", "10 k", "100 k", "1 M", "10 M", "100 M", "1 B"])
	ax.set_yticks([1e-5, 1e-4, 1e-3, 1e-2, 1e-1, 1, 10])
	ax.set_yticklabels(["10 µs", "100 µs", "1 ms", "10 ms", "100 ms", "1 s", "10 s"])
	ax.grid(color=GRID, lw=1)
	ax.set_axisbelow(True)
	ax.set_xlabel("Elements processed by one compiled query (array sum)", fontsize=12, color=MUTED)
	ax.set_ylabel("compile + execute", fontsize=12, color=MUTED)
	fig.tight_layout(rect=(0, 0, 0.83, 1))
	fig.savefig(out / f"fig_breakeven{suffix}.png", dpi=220)
	plt.close(fig)
	return {f"{a}->{b}": cross(a, b) for a, b in [("asmjit", "mlir"), ("tbc_jit", "asmjit"), (slow, "mlir")]}


# ---------------------------------------------------------------- F5 tiering timeline (model)
def fig_tiering(v, out, suffix="", tier0="bc", rate0="bc", t_promo=None,
                note="Model built from measured CI compile times and array-sum throughput."):
	import numpy as np
	te = 30.0  # ms
	t = np.logspace(-5, math.log10(te * 1e-3), 3000)
	rate = lambda b: N_SUM / v[f"exec_{b}_sum"]
	# single_compile_mlir_* and tiered_* run without mlir.eager_compilation, so ORC
	# generates the machine code on the first call. Add that cost, measured on the
	# same kernel as the end-to-end run with one call minus the compile alone.
	codegen = v["e2e_single_mlir"] - v["single_compile_mlir_addOne"]
	t_bc = v[f"single_compile_{tier0}_sumLoop"]
	t_mlir = v["single_compile_mlir_sumLoop"] + codegen
	if t_promo is None:
		t_promo = v["tiered_twotier_sumLoop"]  # tier-0 + background tier-1
	t_promo += codegen  # plus first-call codegen
	t_asm = frontend(v) + v["comp_asmjit_pointerLoop"]
	lin = lambda t0, b: np.where(t > t0, (t - t0) * rate(b), np.nan)
	tiered = np.where(t > t_bc, (np.minimum(t, t_promo) - t_bc) * rate(rate0), np.nan) + \
	    np.where(t > t_promo, (t - t_promo) * rate("mlir"), 0)
	fig, ax = plt.subplots(figsize=(9.0, 4.1))
	ax.plot(t * 1e3, lin(t_bc, rate0), color=COLOR[rate0], lw=2.4)
	ax.plot(t * 1e3, lin(t_mlir, "mlir"), color=COLOR["mlir"], lw=2.4)
	ax.plot(t * 1e3, lin(t_asm, "asmjit"), color=COLOR["asmjit"], lw=2.4)
	ax.plot(t * 1e3, tiered, color=TEXT, lw=2.6, ls=(0, (4, 2)))
	ax.axvline(t_promo * 1e3, color=MUTED, lw=1, ls=":")
	ax.text(t_promo * 1e3 * 0.93, 2.5e2, f"MLIR code ready\nafter {t_promo * 1e3:.1f} ms", fontsize=11.5, color=MUTED,
	        ha="right", va="bottom")
	ends = {"bc": lin(t_bc, rate0)[-1], "mlir": lin(t_mlir, "mlir")[-1], "asmjit": lin(t_asm, "asmjit")[-1],
	        "tiered": tiered[-1]}
	names = {"bc": f"{tier0} only", "mlir": "MLIR only", "asmjit": "AsmJit only", "tiered": f"tiered {tier0} → MLIR"}
	for k, y in spread(ends, 0.5).items():
		ax.text(te * 1.06, y, names[k], va="center", fontsize=12.5, color=TEXT)
	ax.set_xscale("log")
	ax.set_yscale("log")
	ax.set_xlim(0.01, te)
	ax.set_ylim(1e2, 2e8)
	ax.set_xticks([0.01, 0.1, 1, 10, 30])
	ax.set_xticklabels(["10 µs", "100 µs", "1 ms", "10 ms", "30 ms"])
	ax.set_yticks([1e2, 1e3, 1e4, 1e5, 1e6, 1e7, 1e8])
	ax.set_yticklabels(["100", "1 k", "10 k", "100 k", "1 M", "10 M", "100 M"])
	ax.grid(color=GRID, lw=1)
	ax.set_axisbelow(True)
	ax.set_xlabel("Time since the query was registered (log scale)", fontsize=12, color=MUTED)
	ax.set_ylabel("Elements processed", fontsize=12, color=MUTED)
	fig.text(0.01, 0.01, note + "\nMLIR times include "
	         f"≈{codegen * 1e3:.1f} ms of machine-code generation on the first call.", fontsize=10.5, color=MUTED)
	fig.tight_layout(rect=(0, 0.08, 0.84, 1))
	fig.savefig(out / f"fig_tiering{suffix}.png", dpi=220)
	plt.close(fig)
	ra, rb, rm = rate("asmjit"), rate(rate0), rate("mlir")
	t_cross = ((t_promo - t_bc) * rb - t_promo * rm + t_asm * ra) / (ra - rm)
	return {"t_bc": t_bc, "t_mlir": t_mlir, "t_promo": t_promo, "t_asmjit": t_asm, "mlir_codegen": codegen,
	        "tiered_overtakes_asmjit_s": t_cross, "tiered_overtakes_asmjit_elements": (t_cross - t_asm) * ra}


# ---------------------------------------------------------------- F6 tracing cost vs. kernel size
TRACE_SERIES = [
    # (benchmark prefix, kernel stem, label, color, width)
    ("completing_trace_", "chainedIf", "Tracing: chained ifs", "#13806F", 3.0),
    ("completing_trace_", "nestedIf", "Tracing: nested ifs", "#13806F", 3.0),
    ("completing_trace_", "chainedIf{}Region", "Tracing: chained ifs in region()", "#f47230", 3.0),
    ("comp_asmjit_", "chainedIf", "AsmJit backend: chained ifs", "#9E9E9E", 2.0),
    ("ir_", "chainedIf", "IR building: chained ifs", "#9E9E9E", 2.0),
]


def fig_tracing_scaling(v, out, suffix=""):
	fig, ax = plt.subplots(figsize=(9.0, 4.1))
	ends, rows = [], []
	for pre, stem, label, color, lw in TRACE_SERIES:
		name = (lambda n: pre + (stem.format(n) if "{}" in stem else f"{stem}{n}"))
		y10, y100 = v[name(10)], v[name(100)]
		dash = (0, (4, 2)) if stem == "nestedIf" else "solid"
		ax.plot([10, 100], [y10, y100], color=color, lw=lw, ls=dash, marker="o", ms=7, zorder=3)
		ends.append(y100)
		rows.append((y100, f"{label}  ×{y100 / y10:.0f}", color))
	ys = spread({i: y for i, y in enumerate(ends)}, 0.2)
	for i, (y100, text, color) in enumerate(rows):
		ax.text(125, ys[i], text, va="center", fontsize=12, color=TEXT if color != "#9E9E9E" else MUTED)
	ax.set_xscale("log")
	ax.set_yscale("log")
	ax.set_xlim(7, 1000)
	ax.set_xticks([10, 100])
	ax.set_xticklabels(["10 branches", "100 branches"], fontsize=12.5, color=TEXT)
	ax.minorticks_off()
	ax.set_ylim(2e-6, 3e-3)
	time_axis(ax, "y")
	ax.set_ylim(2e-6, 3e-3)
	ax.spines["bottom"].set_bounds(7, 140)
	ax.set_ylabel("Time per compile (log scale)", fontsize=12, color=MUTED)
	fig.text(0.01, 0.015, "×N = growth from 10 to 100 branches. region() traces each region once and reuses it.",
	         fontsize=10.5, color=MUTED)
	fig.tight_layout(rect=(0, 0.05, 1, 1))
	fig.savefig(out / f"fig_tracing_scaling{suffix}.png", dpi=220)
	plt.close(fig)
	return {r[1]: r[0] for r in rows}


# ---------------------------------------------------------------- F7 where compile time goes
BREAKDOWN_ROWS = [("asmjit", "fibonacci", "AsmJit · fibonacci"), ("asmjit", "chainedIf100", "AsmJit · 100 chained ifs"),
                  ("asmjit", "chainedIf100Region", "AsmJit · same, in region()"),
                  ("bc", "fibonacci", "bc · fibonacci"), ("bc", "chainedIf100", "bc · 100 chained ifs"),
                  ("mlir", "fibonacci", "MLIR · fibonacci"), ("mlir", "chainedIf100", "MLIR · 100 chained ifs")]
PHASES = [("Tracing", "#13806F"), ("IR building", "#8FDCCB"), ("Backend", "#C9C9C9")]


def fig_compile_breakdown(v, out, suffix="", rows=BREAKDOWN_ROWS):
	fig, ax = plt.subplots(figsize=(9.0, 4.1))
	shares = {}
	for i, (b, k, label) in enumerate(rows):
		parts = [v[f"completing_trace_{k}"], v[f"ir_{k}"], v[f"comp_{b}_{k}"]]
		total = sum(parts)
		left = 0.0
		for (phase, color), p in zip(PHASES, parts):
			w = p / total * 100
			ax.barh(i, w, left=left, color=color, height=0.62, edgecolor="#FAFAFA", linewidth=2)
			if w >= 9:
				ax.text(left + w / 2, i, f"{w:.0f}%", ha="center", va="center", fontsize=11.5,
				        color="#FFFFFF" if phase == "Tracing" else TEXT)
			left += w
		ax.text(102, i, fmt_time(total), va="center", fontsize=12, color=TEXT)
		shares[label] = parts[0] / total + parts[1] / total
	ax.set_yticks(range(len(rows)))
	ax.set_yticklabels([l for _, _, l in rows], fontsize=12.5, color=TEXT)
	ax.invert_yaxis()
	ax.set_xlim(0, 100)
	ax.set_xticks([0, 25, 50, 75, 100])
	ax.set_xticklabels(["0%", "25%", "50%", "75%", "100%"])
	ax.tick_params(axis="y", length=0)
	ax.spines["left"].set_visible(False)
	ax.set_xlabel("Share of compile time  ·  total on the right", fontsize=12, color=MUTED)
	handles = [plt.Rectangle((0, 0), 1, 1, color=c) for _, c in PHASES]
	ax.legend(handles, [p for p, _ in PHASES], loc="lower center", bbox_to_anchor=(0.5, 1.0), ncol=3, frameon=False,
	          fontsize=12)
	fig.tight_layout(rect=(0, 0, 0.93, 1))
	fig.savefig(out / f"fig_compile_breakdown{suffix}.png", dpi=220)
	plt.close(fig)
	return shares


# ---------------------------------------------------------------- F8 AsmJit vs. MLIR over time
def history(path, name):
	s = Path(path).read_text()
	d = json.loads(s[s.index("{"):].rstrip().rstrip(";"))
	pts = []
	for run in d["entries"]["Tracing Benchmark"]:
		for b in run["benches"]:
			if b["name"] == name:
				pts.append((run["commit"]["timestamp"], b["value"] * UNIT[b["unit"]]))
	return pts


def fig_asmjit_history(path, out):
	from datetime import datetime
	fig, ax = plt.subplots(figsize=(9.0, 4.1))
	last = {}
	for b in ["mlir", "asmjit"]:
		pts = history(path, f"exec_{b}_fibonacci")
		xs = [datetime.fromisoformat(t) for t, _ in pts]
		ys = [y * 1e6 for _, y in pts]
		med = [statistics.median(ys[max(0, i - 8):i + 1]) for i in range(len(ys))]
		ax.scatter(xs, ys, s=14, color=COLOR[b], alpha=0.25, linewidths=0, zorder=2)
		ax.plot(xs, med, color=COLOR[b], lw=2.6, zorder=3)
		last[b] = statistics.median(ys[-10:])
		ax.text(xs[-1], med[-1], f"  {LABEL[b]}  {last[b]:.1f} µs", va="center", fontsize=12.5, color=TEXT)
	push = datetime.fromisoformat("2026-10-11T19:00:00+02:00")
	ax.axvline(push, color=MUTED, lw=1, ls=":")
	ax.text(push, 26.5, "  Oct 11: AsmJit lazy narrowing, loop rotation,\n  callee-saved registers across calls", va="top",
	        fontsize=11, color=MUTED)
	ax.set_ylim(0, 28)
	ax.set_ylabel("fibonacci(15000) runtime, µs", fontsize=12, color=MUTED)
	ax.grid(axis="y", color=GRID, lw=1)
	ax.set_axisbelow(True)
	import matplotlib.dates as mdates
	ax.xaxis.set_major_locator(mdates.MonthLocator())
	ax.xaxis.set_major_formatter(mdates.DateFormatter("%b"))
	fig.text(0.01, 0.015, "Each dot is one CI run on main; lines are the median of the last 9 runs.", fontsize=10.5,
	         color=MUTED)
	fig.tight_layout(rect=(0, 0.05, 0.8, 1))
	fig.savefig(out / "fig_asmjit_history.png", dpi=220)
	plt.close(fig)
	return {"fib_last10_median_us": last, "mlir_over_asmjit": last["mlir"] / last["asmjit"]}


# ---------------------------------------------------------------- 0.4 variants (local same-machine runs)
LOCAL_NOTE = "Model built from compile times and array-sum throughput measured on one 4-core machine."


def geomean(xs):
	return math.exp(sum(math.log(x) for x in xs) / len(xs))


def fig_v04_compare(m, v, out):
	"""0.4 / main time ratio per area, both measured on the same machine."""
	def g(prefix, kernels=KERNELS):
		return geomean([v[prefix + k] / m[prefix + k] for k in kernels])

	def one(name):
		return v[name] / m[name]

	exec_k = [k for k, _ in EXEC_KERNELS]
	rows = [
	    ("MLIR compile, engine path", geomean([one("single_compile_mlir_addOne"), one("single_compile_mlir_sumLoop")])),
	    ("MLIR backend compile", g("comp_mlir_")),
	    ("tbc backend compile", g("comp_tbc_")),
	    ("C++ backend compile", g("comp_cpp_")),
	    ("AsmJit backend compile", g("comp_asmjit_")),
	    ("Tracing", g("completing_trace_")),
	    ("IR building", g("ir_")),
	    ("MLIR code: fibonacci loop", one("exec_mlir_fibonacci")),
	    ("MLIR code: internal calls", one("exec_mlir_internalCall")),
	    ("MLIR code: external calls", one("exec_mlir_externalCall")),
	    ("MLIR code: array sum", one("exec_mlir_sum")),
	    ("AsmJit code (5 kernels)", geomean([one(f"exec_asmjit_{k}") for k in exec_k])),
	    ("tbc code (5 kernels)", geomean([one(f"exec_tbc_jit_{k}") for k in exec_k])),
	]
	fig, ax = plt.subplots(figsize=(9.0, 4.1))
	ax.axvspan(1 / 1.25, 1.25, color="#EDEDED", zorder=0)
	ax.axvline(1, color=MUTED, lw=1, zorder=1)
	for i, (label, r) in enumerate(rows):
		faster = r < 1 / 1.25
		c = "#13806F" if faster else "#9E9E9E"
		ax.plot([1, r], [i, i], color=c, lw=2, zorder=2)
		ax.scatter([r], [i], s=70, color=c, edgecolors="#FAFAFA", linewidths=1.5, zorder=3)
		txt = f"{1 / r:.1f}× faster" if faster else f"{r:.2f}×"
		x, ha = (r / 1.12, "right") if faster else (max(r, 1) * 1.1, "left")
		ax.text(x, i, txt, va="center", ha=ha, fontsize=11.5, color=TEXT if faster else MUTED)
	ax.set_xscale("log")
	ax.set_xlim(0.18, 2.2)
	ax.set_xticks([0.25, 0.5, 1, 2])
	ax.set_xticklabels(["4× faster", "2× faster", "same", "2× slower"])
	ax.minorticks_off()
	ax.set_yticks(range(len(rows)))
	ax.set_yticklabels([l for l, _ in rows], fontsize=12, color=TEXT)
	ax.invert_yaxis()
	ax.tick_params(axis="y", length=0)
	ax.spines["left"].set_visible(False)
	ax.set_xlabel("nautilus-0.4 time ÷ main time, same machine  ·  gray band: within run-to-run noise", fontsize=11.5,
	              color=MUTED)
	fig.tight_layout()
	fig.savefig(out / "fig_v04_compare.png", dpi=220)
	plt.close(fig)
	return dict(rows)


def main_local(path, out):
	d = json.loads(Path(path).read_text())
	m, v = d["mean"]["main"], d["mean"]["v04"]
	sfx = "_v04"
	fig_compile(v, out, sfx)
	fig_exec(v, out, sfx)
	fig_pareto(v, out, sfx)
	cross = fig_breakeven(v, out, sfx, slow="tbc_interp")
	# On 0.4 destroying the module cancels the background promotion, so tiered_twotier_* no longer
	# includes the tier-1 compile. Model the promotion as tier-0 followed by the MLIR compile.
	t_promo = v["single_compile_tbc_sumLoop"] + v["single_compile_mlir_sumLoop"]
	tier = fig_tiering(v, out, sfx, tier0="tbc", rate0="tbc_interp", t_promo=t_promo, note=LOCAL_NOTE)
	tracing = fig_tracing_scaling(v, out, sfx)
	rows = [("asmjit", "fibonacci", "AsmJit · fibonacci"), ("asmjit", "chainedIf100", "AsmJit · 100 chained ifs"),
	        ("asmjit", "chainedIf100Region", "AsmJit · same, in region()"),
	        ("tbc", "fibonacci", "tbc · fibonacci"), ("tbc", "chainedIf100", "tbc · 100 chained ifs"),
	        ("mlir", "fibonacci", "MLIR · fibonacci"), ("mlir", "chainedIf100", "MLIR · 100 chained ifs")]
	breakdown = fig_compile_breakdown(v, out, sfx, rows)
	compare = fig_v04_compare(m, v, out)
	summary = {
	    "commits": d["commits"], "crossovers_elements": cross, "tiering": tier,
	    "tracing_at_100_branches_s": tracing, "frontend_share": breakdown, "v04_over_main": compare,
	    "median_compile": {b: statistics.median(v[f"comp_{comp_key(b)}_{k}"] for k in KERNELS)
	                       for b, _, _ in BACKENDS if f"comp_{comp_key(b)}_add" in v},
	    "sum_ns_per_elem": {b: v[f"exec_{b}_sum"] / N_SUM * 1e9 for b, _, _ in BACKENDS if f"exec_{b}_sum" in v},
	    "exec_fibonacci_us": {b: v[f"exec_{b}_fibonacci"] * 1e6 for b in ["mlir", "asmjit"]},
	    "exec_relative_to_mlir": {b: {k: v[f"exec_{b}_{k}"] / v[f"exec_mlir_{k}"] for k, _ in EXEC_KERNELS}
	                              for b in ["asmjit", "tbc_jit", "tbc_interp", "cpp"]},
	}
	(out / "summary_v04.json").write_text(json.dumps(summary, indent=2) + "\n")
	print(json.dumps(summary, indent=2))


def main():
	if sys.argv[1] == "--local":
		out = Path(sys.argv[3])
		out.mkdir(parents=True, exist_ok=True)
		return main_local(sys.argv[2], out)
	run, v = load(sys.argv[1])
	out = Path(sys.argv[2])
	out.mkdir(parents=True, exist_ok=True)
	fig_compile(v, out)
	fig_exec(v, out)
	fig_pareto(v, out)
	cross = fig_breakeven(v, out)
	tier = fig_tiering(v, out)
	tracing = fig_tracing_scaling(v, out)
	breakdown = fig_compile_breakdown(v, out)
	asmjit_history = fig_asmjit_history(sys.argv[1], out)
	summary = {
	    "commit": run["commit"]["id"], "timestamp": run["commit"]["timestamp"],
	    "crossovers_elements": cross, "tiering": tier,
	    "tracing_at_100_branches_s": tracing, "frontend_share": breakdown, "asmjit_history": asmjit_history,
	    "median_compile": {b: statistics.median(v[f"comp_{comp_key(b)}_{k}"] for k in KERNELS) for b, _, _ in BACKENDS},
	    "sum_ns_per_elem": {b: v[f"exec_{b}_sum"] / N_SUM * 1e9 for b, _, _ in BACKENDS},
	}
	(out / "summary.json").write_text(json.dumps(summary, indent=2) + "\n")
	print(json.dumps(summary, indent=2))


if __name__ == "__main__":
	main()
