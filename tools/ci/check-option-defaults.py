#!/usr/bin/env python3
"""Checks that the options the code reads are those of the registry, with the registered defaults.

The code reads an option with `getOptionOrDefault("name", default)`, and the default is written at every place that
reads it. `nautilus/src/nautilus/common/OptionRegistry.cpp` (and with it `docs/options.md`) has the default once more.
This script compares the two: an option that is read and not registered, or read with another default than the
registered one, is an error. An option whose registered default is empty has none ("decided by the backend").
Deprecated aliases and the hooks of the tests that are listed below are not checked, nor is a default that is computed.

usage: check-option-defaults.py [repository root]
"""
import pathlib
import re
import sys

root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else pathlib.Path(__file__).resolve().parents[2])

# options that are read with a default that differs from the registry on purpose: "file:option" -> why
ALLOWED = {
    "nautilus/src/nautilus/compiler/TieredCompiler.cpp:engine.tiered.promotion": "the empty text says that the option is not set, which the deprecated alias needs to know",
}

# hooks of the tests: read by the code, and on purpose in neither the registry nor docs/options.md
INTERNAL = {
    "ir.verifyAfterEachPass": "verifies the module after every pass; the tests set it",
    "mlir.targetCpu": "pins the CPU of the LLVM pipeline, so that the LLVM IR reference files do not depend on the machine",
}

registry = {}
text = (root / "nautilus/src/nautilus/common/OptionRegistry.cpp").read_text()
for name, kind, default in re.findall(r'\{"([\w.]+)",\s*OptionType::(\w+),\s*"([^"]*)"', text):
    registry[name] = (kind, default)
aliases = set(re.findall(r'\{"([\w.]+)",\s*"[\w.]+",\s*\w+\}', text))
if len(registry) < 50:
    sys.exit("check-option-defaults: the registry was not read; did its format change?")

read = re.compile(r'getOptionOrDefault(?:<[^>]*>)?\(\s*"([\w.]+)",\s*("(?:[^"\\]|\\.)*"|[\w:.+-]+)\s*\)')
problems = []
count = 0
for directory in ("nautilus/src", "nautilus/include", "plugins"):
    for path in sorted((root / directory).rglob("*")):
        if path.suffix not in (".cpp", ".hpp") or "/test/" in path.as_posix():
            continue
        source = path.read_text(errors="replace")
        for match in read.finditer(source):
            name, literal = match.groups()
            count += 1
            where = f"{path.relative_to(root)}:{source.count(chr(10), 0, match.start()) + 1}"
            if name in INTERNAL or name in aliases:
                continue
            if name not in registry:
                problems.append(f"{where}: {name} is read and not registered")
                continue
            kind, default = registry[name]
            value = literal.strip('"') if literal.startswith('"') else literal.removesuffix("u").removesuffix("U")
            if default == "":
                continue  # no registered default
            if not literal.startswith('"') and not re.fullmatch(r"true|false|-?\d+", value):
                continue  # the default is computed
            if value != default and f"{path.relative_to(root)}:{name}" not in ALLOWED:
                problems.append(f"{where}: {name} is read with the default {literal}, the registry has \"{default}\"")

for problem in problems:
    print(problem)
print(f"check-option-defaults: {count} reads of {len(registry)} registered options, {len(problems)} problems")
sys.exit(1 if problems else 0)
