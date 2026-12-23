#!/usr/bin/env python3
"""diagnostics-check: every diagnostic code has an entry in docs/diagnostics.md and a test.

The codes are those of `nautilus/src/nautilus/nir/Diagnostics.def` (NIR-V, NIR-L, NIR-P) and every `NAUT-<letter><number>`
that a source file of the library, a plugin or a tool names. For each of them:
  * docs/diagnostics.md has a table row that starts with the code, and for a NIR code the row has the text of the .def;
  * a file below a test directory names it (`DiagCode::V001`, or `NIR-V001` in text or in the name of a corpus file);
  * no row and no code exists twice, and no row names a code that does not exist.
A code that is reserved (its text starts with "not used") needs no test.

Usage: diagnostics-check.py [--root DIR]     exit status 1 when a code is not covered
       diagnostics-check.py --self-test      plants an undocumented code and requires the check to fail
"""
import argparse
import os
import re
import subprocess
import sys
import tempfile

DEF = "nautilus/src/nautilus/nir/Diagnostics.def"
DOC = "docs/diagnostics.md"
SOURCES = ("nautilus/include", "nautilus/src", "plugins", "tools")
TESTS = ("nautilus/test", "plugins", "tools")
# Codes without a test. Nothing may be added here: the entries are gaps that are known, and the check prints them.
KNOWN_GAPS = {"NAUT-G006"}
SKIP = {".git", "build", "third_party", "node_modules"}


def files(root, tops, tests):
    for top in tops:
        for directory, dirs, names in os.walk(os.path.join(root, top)):
            dirs[:] = [d for d in dirs if d not in SKIP]
            relative = "/" + os.path.relpath(directory, root).replace(os.sep, "/") + "/"
            if ("/test/" in relative) == tests:
                for name in names:
                    yield os.path.join(directory, name)


def read(path):
    with open(path, errors="ignore") as handle:
        return handle.read()


def check(root):
    problems = []
    nir = {}
    for text in re.findall(r"^NIR_DIAG\((.*)\)$", read(os.path.join(root, DEF)), re.M):
        ident, code, _, meaning = re.fullmatch(r'(\w+), "([^"]*)", "([^"]*)", "((?:[^"\\]|\\.)*)"', text).groups()
        if code in nir:
            problems.append(f"{DEF}: {code} is defined twice")
        nir[code] = (ident, meaning.replace('\\"', '"'))
    naut = set()
    for path in files(root, SOURCES, tests=False):
        if path.endswith((".cpp", ".hpp", ".h", ".def", ".py")) and os.path.basename(path) != os.path.basename(__file__):
            naut.update(re.findall(r"NAUT-[A-Z]\d{3}", read(path)))

    rows = {}
    for number, line in enumerate(read(os.path.join(root, DOC)).splitlines(), 1):
        match = re.match(r"\| `((?:NIR|NAUT)-[A-Z]\d{3})` \|(.*)", line)
        if match:
            if match[1] in rows:
                problems.append(f"{DOC}:{number}: a second row for {match[1]}")
            rows[match[1]] = match[2].replace("`", "").replace("\\|", "|")
    for code in sorted(set(nir) | naut):
        if code not in rows:
            problems.append(f"{DOC}: no row for {code}")
        elif code in nir and nir[code][1] not in rows[code]:
            problems.append(f"{DOC}: the row of {code} does not have the text of {DEF}: {nir[code][1]}")
    for code in sorted(set(rows) - set(nir) - naut):
        problems.append(f"{DOC}: {code} is not a code of the sources")

    tested = set()
    for path in files(root, TESTS, tests=True):
        text = os.path.basename(path) + "\n" + read(path)
        tested.update(re.findall(r"(?:NIR|NAUT)-[A-Z]\d{3}", text))
        tested.update("NIR-" + ident for ident in re.findall(r"DiagCode::([VLP]\d{3})\b", text))
    for code in sorted(set(nir) | naut):
        if code not in tested and not (code in nir and nir[code][1].startswith("not used")):
            if code in KNOWN_GAPS:
                print(f"warning: no test names {code} (a known gap)")
            else:
                problems.append(f"no test names {code}")
        elif code in KNOWN_GAPS:
            problems.append(f"{code} has a test now: remove it from KNOWN_GAPS")
    return problems


def self_test(root):
    with tempfile.TemporaryDirectory() as copy:
        for path in (DEF, DOC):
            os.makedirs(os.path.join(copy, os.path.dirname(path)), exist_ok=True)
            with open(os.path.join(copy, path), "w") as handle:
                handle.write(read(os.path.join(root, path)))
        with open(os.path.join(copy, DEF), "a") as handle:
            handle.write('NIR_DIAG(V999, "NIR-V999", "-", "planted")\n')
        problems = check(copy)
        expected = {f"{DOC}: no row for NIR-V999", "no test names NIR-V999"}
        if not expected <= set(problems):
            sys.exit("self-test: the planted code was not reported")


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--root")
    parser.add_argument("--self-test", action="store_true")
    args = parser.parse_args()
    root = args.root or subprocess.check_output(["git", "rev-parse", "--show-toplevel"], cwd=os.path.dirname(os.path.abspath(__file__)),
                                                text=True).strip()
    if args.self_test:
        self_test(root)
        return
    problems = check(root)
    for problem in problems:
        print(problem)
    if problems:
        sys.exit(1)
    print("diagnostics-check: every code is documented and tested")


if __name__ == "__main__":
    main()
