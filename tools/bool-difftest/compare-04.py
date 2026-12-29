#!/usr/bin/env python3
"""Compares runs on Nautilus 0.4 with the results of the same cases on 0.3.

usage: compare-04.py <0.3 results jsonl,...> <0.4 run jsonl> [--details]

Per case and flags, the 0.3 status (analyze.classify; for the hand-written and host cases from their runs, for the
generated ones from V1/off.jsonl) and what 0.4 does:
  caught      every backend fails with a NAUT- diagnostic (tracing error, e.g. NAUT-T006)
  wrong       a backend gives another result than direct execution, without a diagnostic
  correct     all backends agree with direct execution
  other       crash, hang, or a failure without a NAUT- code
"""
import collections
import json
import re
import sys

from analyze import classify

BACKENDS = ["mlir", "cpp", "tbc", "asmjit"]


def load(paths):
    rows = {}
    for path in paths:
        for line in open(path):
            try:
                r = json.loads(line)
            except json.JSONDecodeError:
                continue
            if r.get("shortCircuit") == "on":
                continue
            rows.setdefault((r["case"], r["S1"], r["S2"]), r)
    return rows


def verdict(r):
    direct = r["direct"]
    values = [r.get(m, "") for m in BACKENDS if m in r]
    codes = {m.group(0) for v in values for m in re.finditer(r"NAUT-[A-Z]\d+", v)}
    if values and all(re.search(r"NAUT-[A-Z]\d+", v) for v in values):
        return "caught", codes
    if all(v == direct for v in values):
        return "correct", codes
    if any(v.startswith(("CRASH", "TIMEOUT", "EXCEPTION")) for v in values):
        return "other", codes
    return "wrong", codes


def main():
    old = load(sys.argv[1].split(","))
    new = load([sys.argv[2]])
    details = "--details" in sys.argv
    table = collections.Counter()
    cases = collections.defaultdict(set)
    codes = collections.Counter()
    for key, r in new.items():
        if key not in old:
            continue
        before, _ = classify(old[key])
        after, found = verdict(r)
        table[(before, after)] += 1
        cases[(before, after)].add(key[0])
        for c in found:
            codes[c] += 1
    afters = ["caught", "wrong", "correct", "other"]
    print(f"{'0.3 status':14}" + "".join(f"{a:>9}" for a in afters))
    for before in sorted({b for b, _ in table}):
        print(f"{before:14}" + "".join(f"{table[(before, a)]:>9}" for a in afters))
    print("\ndiagnostic codes (rows):", dict(codes))
    for (before, after), names in sorted(cases.items()):
        if details or (before in ("MISMATCH", "TRACE-HANG") and after != "caught") or (before == "OK" and after != "correct"):
            print(f"\n{before} -> {after}: {len(names)} cases: {' '.join(sorted(names))}")


if __name__ == "__main__":
    main()
