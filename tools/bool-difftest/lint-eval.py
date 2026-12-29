#!/usr/bin/env python3
"""Compares the findings of nautilus-untraced-state-in-traced-branch with the measured cases of the harness.

usage: lint-eval.py <clang-tidy output> <results jsonl>... [--details]

A case counts as wrong when any row (flags, configuration) of it is a MISMATCH or TRACE-HANG in the results, as
correct when all rows are OK or DEVIATION. A case is reported when the check reports a line inside its body. Only the
hand-written and host-state cases are evaluated (generated cases have no single construct).
"""
import collections
import glob
import json
import os
import re
import sys

from analyze import classify

HERE = os.path.dirname(os.path.abspath(__file__))
FILES = ["Handwritten.hpp", "HostState.hpp", "HostSources.hpp", "HostObjects.hpp", "HostControlFlow.hpp"]


def case_ranges():
    """(file, first line, last line, case name) of every BDT_CASE body, plus the helpers right before it"""
    ranges = []
    for name in FILES:
        path = os.path.join(HERE, name)
        lines = open(path).read().splitlines()
        starts = [(i + 1, m.group(1)) for i, l in enumerate(lines) if (m := re.match(r"BDT_CASE\((\w+)\)", l))]
        previous_end = 0
        for index, (line, case) in enumerate(starts):
            end = line
            depth = 0
            for j in range(line - 1, len(lines)):
                depth += lines[j].count("{") - lines[j].count("}")
                if depth == 0 and "}" in lines[j]:
                    end = j + 1
                    break
            # helpers between the previous case and this one belong to this case
            ranges.append((name, previous_end + 1, end, case))
            previous_end = end
    return ranges


def main():
    tidy, results = sys.argv[1], [a for a in sys.argv[2:] if not a.startswith("--")]
    details = "--details" in sys.argv
    truth = collections.defaultdict(set)
    for path in results:
        for line in open(path):
            try:
                r = json.loads(line)
            except json.JSONDecodeError:
                continue
            truth[r["case"]].add(classify(r)[0])
    ranges = case_ranges()
    reported = collections.defaultdict(list)
    for line in open(tidy):
        m = re.match(r"(\S+?):(\d+):\d+: (?:warning|error): (.*) \[nautilus-untraced-state-in-traced-branch", line)
        if not m:
            continue
        file, at = os.path.basename(m.group(1)), int(m.group(2))
        for name, first, last, case in ranges:
            if name == file and first <= at <= last:
                reported[case].append((at, m.group(3)[:100]))
    table = collections.Counter()
    rows = []
    for _, _, _, case in ranges:
        if case not in truth:
            continue
        wrong = bool(truth[case] & {"MISMATCH", "TRACE-HANG"})
        hit = case in reported
        table[(wrong, hit)] += 1
        rows.append((case, wrong, hit))
    print(f"cases evaluated: {len(rows)}")
    print(f"  wrong and reported      {table[(True, True)]:4}")
    print(f"  wrong, NOT reported     {table[(True, False)]:4}")
    print(f"  correct, reported       {table[(False, True)]:4}")
    print(f"  correct, not reported   {table[(False, False)]:4}")
    print("\nwrong, not reported: " + " ".join(c for c, w, h in rows if w and not h))
    print("\ncorrect, reported: " + " ".join(c for c, w, h in rows if not w and h))
    if details:
        for c, w, h in rows:
            if h:
                for at, msg in reported[c]:
                    print(f"  {c}:{at}: {msg}")


if __name__ == "__main__":
    main()
