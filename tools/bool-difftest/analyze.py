#!/usr/bin/env python3
"""Classifies the JSON lines of bool-difftest runs.

usage: analyze.py <results.jsonl>... [--details]

Per case, flag value and configuration:
  TRACE-HANG every backend times out: tracing does not end (direct execution does not trace)
  MISMATCH   a backend differs from direct execution (wrong compiled code, crash, hang or exception only there)
  DEVIATION  direct execution and all backends agree, but differ from plain C++
  OK         all agree with plain C++
A mode that fails in direct execution too (exception, crash, timeout) counts as FAILS.
"""
import collections
import json
import sys

MODES = ["direct", "mlir", "cpp", "bc", "tbc", "asmjit"]


def classify(row):
    direct = row["direct"]
    backends = {m: row[m] for m in MODES[1:] if m in row}
    bad = {m: v for m, v in backends.items() if v != direct}
    if direct.startswith(("EXCEPTION", "CRASH", "TIMEOUT")):
        return "FAILS", bad
    if bad and all(v == "TIMEOUT" for v in backends.values()):
        return "TRACE-HANG", bad  # tracing (shared by all backends) does not end; direct execution does not trace
    if bad:
        return "MISMATCH", bad
    if direct != row["reference"]:
        return "DEVIATION", {}
    return "OK", {}


def short(value):
    return value[:90] + ("..." if len(value) > 90 else "")


def first_diff(a, b):
    xs, ys = a.split(), b.split()
    for i, (x, y) in enumerate(zip(xs, ys)):
        if x != y:
            return i, x, y
    return None


def main():
    files = [a for a in sys.argv[1:] if not a.startswith("--")]
    details = "--details" in sys.argv
    rows = []
    for f in files:
        for line in open(f):
            try:
                rows.append(json.loads(line))
            except json.JSONDecodeError:
                pass  # a line that is still being written
    per_config = collections.Counter()
    per_case = collections.defaultdict(lambda: collections.defaultdict(set))
    examples = {}
    for row in rows:
        config = f"sc={row['shortCircuit']} {row['hostOpt']}"
        status, bad = classify(row)
        per_config[(config, status)] += 1
        label = status if status != "MISMATCH" else "MISMATCH[" + ",".join(sorted(bad)) + "]"
        per_case[row["case"]][label].add(f"{config} S1={row['S1']} S2={row['S2']}")
        if status != "OK":
            examples.setdefault((row["case"], status), (row, bad))
    configs = sorted({c for c, _ in per_config})
    print("rows per configuration and status")
    for c in configs:
        print(f"  {c:16}", "  ".join(f"{s}={per_config[(c, s)]}" for s in ["OK", "DEVIATION", "MISMATCH", "TRACE-HANG", "FAILS"]))
    print()
    print("cases that are not OK everywhere")
    for case, labels in sorted(per_case.items()):
        bad = {l: v for l, v in labels.items() if l != "OK"}
        if not bad:
            continue
        print(f"  {case}")
        for label, where in sorted(bad.items()):
            print(f"      {label:40} {len(where):3} rows  e.g. {sorted(where)[0]}")
    if not details:
        return
    print()
    for (case, status), (row, bad) in sorted(examples.items()):
        print(f"== {case} {status} sc={row['shortCircuit']} {row['hostOpt']} S1={row['S1']} S2={row['S2']}")
        if status == "DEVIATION":
            d = first_diff(row["reference"], row["direct"])
            print(f"   input #{d[0]}: reference {d[1]}  direct {d[2]}")
        for m, v in bad.items():
            d = first_diff(row["direct"], v)
            if d:
                print(f"   {m}: input #{d[0]}: direct {d[1]}  {m} {d[2]}")
            else:
                print(f"   {m}: {short(v)}")
        if status == "FAILS":
            print(f"   direct: {short(row['direct'])}")


if __name__ == "__main__":
    main()
