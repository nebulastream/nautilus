#!/usr/bin/env python3
"""Compares a run without and a run with engine.verifyMerges (NAUTILUS_VERIFY_MERGES).

usage: compare-verify.py <off.jsonl> <on.jsonl>

Per row (case, flags), the status without verification (analyze.classify) and what verification did:
  caught     every backend throws "Invalid trace (engine.verifyMerges)"
  partly     some backends throw, others do not
  silent     no backend throws, the results are as without verification
  changed    no backend throws, but the results differ from the run without verification
Expected: MISMATCH rows are caught, OK and DEVIATION rows are silent.
"""
import collections
import json
import sys

from analyze import MODES, classify

MARK = "Invalid trace (engine.verifyMerges)"


def load(path):
    rows = {}
    for line in open(path):
        try:
            r = json.loads(line)
        except json.JSONDecodeError:
            continue
        rows[(r["case"], r["S1"], r["S2"])] = r
    return rows


def main():
    off, on = load(sys.argv[1]), load(sys.argv[2])
    table = collections.Counter()
    examples = collections.defaultdict(list)
    for key, r in off.items():
        if key not in on:
            continue
        status, _ = classify(r)
        v = on[key]
        thrown = [m for m in MODES[1:] if MARK in v.get(m, "")]
        if len(thrown) == len(MODES) - 1:
            verdict = "caught"
        elif thrown:
            verdict = "partly"
        elif any(v.get(m) != r.get(m) for m in MODES[1:]):
            verdict = "changed"
        else:
            verdict = "silent"
        table[(status, verdict)] += 1
        examples[(status, verdict)].append(key[0])
    statuses = sorted({s for s, _ in table})
    verdicts = ["caught", "partly", "silent", "changed"]
    print(f"{'status without verification':28}" + "".join(f"{v:>9}" for v in verdicts))
    for s in statuses:
        print(f"{s:28}" + "".join(f"{table[(s, v)]:>9}" for v in verdicts))
    print()
    for (s, v), cases in sorted(examples.items()):
        if (s == "MISMATCH" and v == "caught") or (s in ("OK", "DEVIATION") and v == "silent"):
            continue
        print(f"{s} / {v}: {len(cases)} rows, cases: {' '.join(sorted(set(cases)))}")


if __name__ == "__main__":
    main()
