#!/usr/bin/env python3
"""loop-diff: the instructions in the loops of the kernels, against those of the 0.3 lowering.

usage: loop-diff.py ASM_KERNELS_BINARY [--baseline FILE] [--tolerance N]

Runs `nautilus-asm-kernels dump` (tools/asm-diff/kernels.cpp), which prints the assembly of every kernel, finds the loops
(a backward jump to a label of the same function) and counts the instructions from the label to the jump; an integer
division counts as DIVISION_COST, since it is worth several cheap instructions to avoid one (a division by a constant
becomes a multiplication and shifts). The lowering must not put more instructions into a loop than the 0.3 lowering
did, whose counts are recorded in `nautilus/test/baselines/0.3/asm-loops.json`; this is what catches a redundant move in
a loop-carried chain, which costs run time that the code size does not show.
"""
import argparse
import json
import re
import subprocess
import sys

DIVISION_COST = 12  # about the latency of a 32-bit idiv; a 64-bit one takes longer still
DIVISION = re.compile(r"^i?div\s")
JUMP = re.compile(r"^(?:short\s+)?j[a-z]+\s+(L\d+)$")
LABEL = re.compile(r"^(L\d+):$")
SKIP = re.compile(r"^(\.|after_asmjit_assembly)")


def loops(text):
    """The instruction count of every loop in one listing."""
    lines = [line.strip() for line in text.splitlines()]
    counts = []
    seen = {}  # label -> number of instructions before it
    n = 0
    for line in lines:
        if not line or SKIP.match(line):
            continue
        m = LABEL.match(line)
        if m:
            seen[m.group(1)] = n
            continue
        n += DIVISION_COST if DIVISION.match(line) else 1
        j = JUMP.match(line)
        if j and j.group(1) in seen:
            counts.append(n - seen[j.group(1)])
    return counts


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("binary")
    parser.add_argument("--baseline", default="nautilus/test/baselines/0.3/asm-loops.json")
    parser.add_argument("--tolerance", type=int, default=0, help="instructions a loop may grow by")
    args = parser.parse_args()
    out = subprocess.run([args.binary, "dump"], capture_output=True, text=True, check=True).stdout
    sections = {}
    key = None
    for line in out.splitlines():
        if line.startswith("== "):
            key = line.split()[1]
            sections[key] = []
        elif key is not None:
            sections[key].append(line)
    with open(args.baseline, encoding="utf-8") as f:
        baseline = json.load(f)
    if not sections:
        print("loop-diff: the binary printed no kernels")
        return 2
    failed = False
    print(f"{'kernel':<22}{'0.3 loops':>16}{'now':>16}")
    for kernel in sorted(sections):
        old = baseline.get(kernel)
        new = loops("\n".join(sections[kernel]))
        if old is None:
            print(f"{kernel:<22}{'-':>16}{str(new):>16}  (not in the baseline)")
            continue
        bad = sum(new) > sum(old) + args.tolerance
        failed = failed or bad
        print(f"{kernel:<22}{str(old):>16}{str(new):>16}{'  REGRESSION' if bad else ''}")
    if failed:
        print("loop-diff: a loop has more instructions than in the 0.3 lowering")
        return 1
    print("loop-diff: no loop has more instructions than in the 0.3 lowering")
    return 0


if __name__ == "__main__":
    sys.exit(main())
