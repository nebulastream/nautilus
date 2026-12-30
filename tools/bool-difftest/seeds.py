#!/usr/bin/env python3
"""Counts, per case, which exploration seeds of the 0.4 tracer report it (tracing.exploreSeed).

usage: seeds.py <truth jsonl> <earlier jsonl> <run jsonl>...

<truth jsonl> is a run with tracing.checkDivergence=false and tracing.checkOperands=false: a row is wrong there when a
backend gives another result than direct execution. <earlier jsonl> is a run of the tracer before this change (the
cases it does not catch are listed separately). A run file is named <name>.jsonl, e.g. s0.jsonl, s3.jsonl.

A row counts as caught when every backend fails with a NAUT- diagnostic. A case is wrong when any of its rows is wrong in
the truth run, correct when all its rows agree with direct execution there.
"""
import collections
import json
import os
import re
import sys

BACKENDS = ["mlir", "cpp", "tbc", "asmjit"]


def load(path):
    rows = {}
    for line in open(path):
        try:
            r = json.loads(line)
        except json.JSONDecodeError:
            continue
        rows[(r["case"], r["S1"], r["S2"])] = r
    return rows


def caught(r):
    values = [r[m] for m in BACKENDS if m in r]
    return bool(values) and all(re.search(r"NAUT-[A-Z]\d+", v) for v in values)


def wrong(r):
    return any(r.get(m, "") != r["direct"] for m in BACKENDS if m in r)


def main():
    truth = load(sys.argv[1])
    earlier = load(sys.argv[2])
    runs = {os.path.basename(p).removesuffix(".jsonl"): load(p) for p in sys.argv[3:]}
    cases = collections.defaultdict(list)
    for key in truth:
        cases[key[0]].append(key)
    wrongCases = {c for c, keys in cases.items() if any(wrong(truth[k]) for k in keys)}
    correctCases = set(cases) - wrongCases

    def caseCaught(run, case):
        # a wrong case is caught when every wrong row is caught; a correct one is reported when any row is
        keys = cases[case]
        if case in wrongCases:
            return all(caught(run[k]) for k in keys if k in run and wrong(truth[k]))
        return any(caught(run[k]) for k in keys if k in run)

    print(f"cases: {len(cases)}, wrong with the checks off: {len(wrongCases)}, correct: {len(correctCases)}\n")
    print(f"{'run':8}{'wrong caught':>14}{'correct reported':>18}")
    for name, run in runs.items():
        print(f"{name:8}{sum(caseCaught(run, c) for c in wrongCases):>14}{sum(caseCaught(run, c) for c in correctCases):>18}")
    seeded = [n for n in runs if n != "s0"]
    anySeed = {c for c in wrongCases if any(caseCaught(runs[n], c) for n in seeded)}
    withS0 = anySeed | {c for c in wrongCases if "s0" in runs and caseCaught(runs["s0"], c)}
    print(f"\nwrong cases caught by at least one of {len(seeded)} seeds: {len(anySeed)}; with seed 0: {len(withS0)}")
    fp = {c for c in correctCases if any(caseCaught(r, c) for r in runs.values())}
    print(f"correct cases reported by any run: {len(fp)}: {' '.join(sorted(fp))}")

    hand = sorted(c for c in wrongCases if not c.startswith("gen_"))
    missedBefore = [c for c in hand if not all(caught(earlier[k]) for k in cases[c] if k in earlier and wrong(truth[k]))]
    print(f"\nhand-written wrong cases: {len(hand)}, not caught by the earlier tracer: {len(missedBefore)}")
    print(f"{'case':36}{'s0':>4}{'seeds':>7}")
    for c in missedBefore:
        s0 = "s0" in runs and caseCaught(runs["s0"], c)
        hits = sum(caseCaught(runs[n], c) for n in seeded)
        print(f"{c:36}{'x' if s0 else '-':>4}{hits:>4}/{len(seeded)}")
    still = [c for c in wrongCases if c not in withS0]
    print(f"\nwrong, caught by no run ({len(still)}): {' '.join(sorted(still))}")


if __name__ == "__main__":
    main()
