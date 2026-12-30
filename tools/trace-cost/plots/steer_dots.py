# /// script
# dependencies = ["matplotlib"]
# ///
"""Dot plot: trace time per benchmark function and configuration (mean of the run medians)."""
import collections
import json
import sys

import matplotlib.pyplot as plt

runs, out = sys.argv[1:-1], sys.argv[-1]
times = collections.defaultdict(lambda: collections.defaultdict(list))
for path in runs:
    for line in open(path):
        r = json.loads(line)
        times[r["function"]][r["config"]].append(r["medianMs"] * 1000)
configs = [("pause", "pause (default)", "#257de0", "o"), ("always-none", "follow, unsteered", "#f47230", "s"),
           ("always-cycles", "follow, steered by cycles", "#00b894", "D"),
           ("always-operations", "follow, steered by operations", "#f2a600", "^"),
           ("checks", "checks on (follow, unsteered)", "#ee7fac", "v")]
functions = sorted(times, key=lambda f: sum(times[f]["pause"]))
fig, ax = plt.subplots(figsize=(9, 7), dpi=200)
for i, f in enumerate(functions):
    values = [sum(times[f][c]) / len(times[f][c]) for c, *_ in configs]
    ax.plot([min(values), max(values)], [i, i], color="#c8c8c8", lw=2, zorder=1)
for k, (c, label, color, marker) in enumerate(configs):
    xs = [sum(times[f][c]) / len(times[f][c]) for f in functions]
    ax.scatter(xs, [i + (k - 2) * 0.09 for i in range(len(functions))], s=42, color=color, marker=marker, label=label,
               edgecolors="white", linewidths=1, zorder=3)
ax.set_xscale("log")
ax.set_yticks(range(len(functions)), functions)
ax.set_xlabel("trace time per function (µs, log scale; mean of two run medians, 41 repetitions each)")
ax.grid(axis="x", which="both", color="#ececec", lw=0.8)
ax.set_axisbelow(True)
for side in ("top", "right"):
    ax.spines[side].set_visible(False)
ax.legend(loc="lower right", frameon=False, fontsize=9)
ax.set_title("Follow after a merge: trace time of the Nautilus trace-cost functions", loc="left", fontsize=12)
fig.tight_layout()
fig.savefig(out)
