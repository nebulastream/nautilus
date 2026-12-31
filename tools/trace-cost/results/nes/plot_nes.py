# /// script
# dependencies = ["matplotlib"]
# ///
"""NES operator systests: tracing time per pipeline for each tracing configuration, two rounds."""
import json
import sys

import matplotlib.pyplot as plt

results, out = sys.argv[1], sys.argv[2]
# Optional: round prefix ("a" for the asmjit rounds) and backend name
prefix = sys.argv[3] if len(sys.argv) > 3 else ""
backend = sys.argv[4] if len(sys.argv) > 4 else "mlir"
configs = [("pause", "pause (default)", "#257de0"), ("follow", "follow, unsteered", "#f47230"),
           ("follow-cycles", "follow, steered by cycles", "#00b894"),
           ("follow-operations", "follow, steered by operations", "#f2a600"),
           ("checks", "checks on", "#ee7fac")]
load = lambda r, n: [json.loads(l)["stats"] for l in open(f"{results}/r{prefix}{r}-{n}.jsonl")]
fig, (left, right) = plt.subplots(1, 2, figsize=(11, 4.6), dpi=200, gridspec_kw={"width_ratios": [1, 1.25]})
compileTimes = []
for i, (name, label, color) in enumerate(configs):
    for r, marker in ((1, "o"), (2, "s")):
        stats = load(r, name)
        mean = sum(s["tracing.ms"] for s in stats) / len(stats)
        compileTimes.append(sum(s["compilation.totalMs"] for s in stats) / len(stats))
        left.scatter(mean, i, color=color, marker=marker, s=60, edgecolors="white", linewidths=1, zorder=3)
        times = sorted(s["tracing.ms"] for s in stats)
        right.plot(times, [k / len(times) for k in range(1, len(times) + 1)], color=color, lw=1.6,
                   ls="-" if r == 1 else "--", label=label if r == 1 else None)
left.set_yticks(range(len(configs)), [c[1] for c in configs])
left.invert_yaxis()
left.set_xlim(0, 2.8)
left.set_xlabel(f"mean tracing time per pipeline (ms)\n● round 1   ■ round 2   (whole compilation: {min(compileTimes):.1f}–{max(compileTimes):.1f} ms)")
left.set_title("Mean over 1020 pipelines", loc="left", fontsize=11)
right.set_xscale("log")
right.set_xlabel("tracing time per pipeline (ms, log scale)")
right.set_ylabel("share of pipelines")
right.set_title("All pipelines (solid: round 1, dashed: round 2)", loc="left", fontsize=11)
right.legend(frameon=False, fontsize=8.5, loc="lower right")
for ax in (left, right):
    ax.grid(axis="x", which="both", color="#ececec", lw=0.8)
    ax.set_axisbelow(True)
    for side in ("top", "right"):
        ax.spines[side].set_visible(False)
fig.suptitle(f"NebulaStream operator systests on Nautilus 0.4, {backend} backend: tracing time per configuration", x=0.01, ha="left", fontsize=12)
fig.tight_layout()
fig.savefig(out)
