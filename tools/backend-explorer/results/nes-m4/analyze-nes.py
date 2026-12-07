"""Drift-corrected summary of a backend-explorer results file (uses explore.py's own drift_factors)."""
import json
import math
import statistics
import sys
from pathlib import Path
from collections import Counter, defaultdict

sys.path.insert(0, str(Path(__file__).resolve().parents[2]))
import explore  # noqa: E402

EXPECTED = {
    "nesNexmarkQ1Map": 3736029200,
    "nesNexmarkQ2Filter": 2721969960146,
    "nesNexmarkQ8Join": 11389570968,
    "nesYsbFilterGroupSum": 88454073994756754,
    "nesLrbSlidingAvg": 1185985761787835955,
    "nesClusterSlidingSum": 174177207965,
}
NS = [1, 10, 100, 1000, 10000]


def gm(v):
    return math.exp(sum(map(math.log, v)) / len(v))


def main(path, correct=True):
    data = json.load(open(path))
    refs = data.get("references") or []
    configs = data["configs"]
    kernels = list(EXPECTED)
    print(f"{path}: {len(configs)} configs, {len(refs)} reference measurements, commit {data.get("meta",{}).get("commit")}")
    # status / checksum
    bad = []
    for c in configs:
        for k in kernels:
            r = c["results"].get(k)
            if not r:
                bad.append((c["label"], k, "missing"))
            elif r.get("status") != "ok":
                bad.append((c["label"], k, r.get("status"), r.get("error", "")[:100]))
            elif int(r.get("checksum")) != EXPECTED[k]:
                bad.append((c["label"], k, "checksum", r.get("checksum")))
    for r in refs:
        for k in kernels:
            rr = r["results"].get(k, {})
            if rr.get("checksum") is not None and int(rr["checksum"]) != EXPECTED[k]:
                bad.append(("reference@%s" % r["t"], k, "checksum", rr["checksum"]))
    print(f"problems: {len(bad)}")
    for b in bad[:40]:
        print("  ", b)
    if "--checks-only" in sys.argv:
        return

    # drift variation of the reference
    if refs:
        for metric in ("run", "compile"):
            raw = defaultdict(list)
            for r in refs:
                for k in kernels:
                    v = r["results"].get(k, {}).get(metric)
                    if v:
                        raw[k].append(v)
            per_k = {k: max(v) / min(v) - 1 for k, v in raw.items() if v}
            pts = []
            for r in refs:
                f = [explore.drift_factors(refs, k, r["t"])[metric] for k in kernels]
                pts.append(gm(f))
            span = (refs[-1]["t"] - refs[0]["t"]) / 60
            print(f"drift {metric}: smoothed geomean factor {min(pts):.3f}..{max(pts):.3f} "
                  f"(range {max(pts)/min(pts)-1:.1%}) over {span:.0f} min; raw per-kernel max/min-1: "
                  + ", ".join(f"{k[3:]} {v:.0%}" for k, v in per_k.items()))

    # corrected per-config per-kernel values
    rows = []
    for c in configs:
        res = {}
        ok = True
        for k in kernels:
            r = c["results"].get(k)
            if not r or r.get("status") != "ok" or int(r["checksum"]) != EXPECTED[k]:
                ok = False
                break
            f = explore.drift_factors(refs, k, c.get("measuredEpoch")) if (refs and correct) else {"run": 1, "compile": 1}
            res[k] = (r["compileMs"] / f["compile"], r["runNs"] / 1e6 / f["run"])
        if ok:
            rows.append((c["label"], c.get("group", ""), c.get("backend", ""), res))
    print(f"\n{len(rows)} configs fully ok")

    def total(res, k, n):
        return res[k][0] + n * res[k][1]

    print("\nGeomean (compile ms / run ms) of notable configs:")
    for label, g, b, res in sorted(rows, key=lambda x: gm([v[1] for v in x[3].values()]))[:15]:
        print(f"  {label:<60} {gm([v[0] for v in res.values()]):7.1f} / {gm([v[1] for v in res.values()]):7.2f}")
    per_backend = {}
    for label, g, b, res in rows:
        cm, rm = gm([v[0] for v in res.values()]), gm([v[1] for v in res.values()])
        if b not in per_backend or rm < per_backend[b][2]:
            per_backend[b] = (label, cm, rm)
    print("\nFastest-running config per backend:")
    for b, (label, cm, rm) in sorted(per_backend.items(), key=lambda x: x[1][2]):
        print(f"  {b:<8} {label:<55} {cm:7.1f} / {rm:7.2f}")
    defaults = [r for r in rows if r[1] == "backends"]
    print("\n'backends' sweep configs:")
    for label, g, b, res in sorted(defaults, key=lambda x: gm([v[1] for v in x[3].values()])):
        print(f"  {label:<60} {gm([v[0] for v in res.values()]):7.1f} / {gm([v[1] for v in res.values()]):7.2f}")

    print("\nCheapest by geomean over kernels of (compile + N*run):")
    for n in NS:
        ranked = sorted(rows, key=lambda x: gm([total(x[3], k, n) for k in kernels]))
        best = gm([total(ranked[0][3], k, n) for k in kernels])
        top = "; ".join(f"{r[0]} {gm([total(r[3], k, n) for k in kernels]):.1f}"
                        f" (+{gm([total(r[3], k, n) for k in kernels])/best-1:.1%})" for r in ranked[:4])
        print(f"  N={n:<6} {top}")
        # best per backend at this N
        bb = {}
        for r in ranked:
            bb.setdefault(r[2], (r[0], gm([total(r[3], k, n) for k in kernels])))
        print("          per backend: " + ", ".join(f"{b} {v[1]:.1f}" for b, v in bb.items()))

    print("\nCheapest per kernel:")
    for k in kernels:
        parts = []
        for n in NS:
            ranked = sorted(rows, key=lambda x: total(x[3], k, n))
            parts.append(f"N={n}: {ranked[0][0]} ({total(ranked[0][3], k, n):.0f} ms; 2nd {ranked[1][0]} "
                         f"+{total(ranked[1][3], k, n)/total(ranked[0][3], k, n)-1:.1%})")
        print(f"  {k}:\n    " + "\n    ".join(parts))

    # winner crossover over continuous N (geomean)
    print("\nWinner by N (geomean), crossovers:")
    prev = None
    n = 1.0
    while n <= 1e5:
        w = min(rows, key=lambda x: gm([total(x[3], k, n) for k in kernels]))[0]
        if w != prev:
            print(f"  from N~{n:.2f}: {w}")
            prev = w
        n *= 1.05


if __name__ == "__main__":
    main(sys.argv[1], correct="--raw" not in sys.argv)
