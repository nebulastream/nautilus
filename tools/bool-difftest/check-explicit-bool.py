#!/usr/bin/env python3
"""Counts the places in a downstream project that convert a val<bool> to a C++ bool implicitly.

usage: check-explicit-bool.py <build dir with compile_commands.json> <nautilus include dir> <output dir> [jobs] [mode]

mode: "baseline" copies the headers without a patch (errors there are not caused by it); "explicit" (default) makes
val<bool>::operator bool explicit; "explicit-cast" also adds a traced CAST from val<bool> to val<arithmetic> and makes
the operator bool of the val<bool*> dereference proxy explicit, so only the remaining conversions to C++ bool fail.

Copies the Nautilus headers from <nautilus include dir>/nautilus, makes val<bool>::operator bool explicit in the copy,
and runs every translation unit of the project with -fsyntax-only and the copy first on the include path. Writes
errors.txt (every error with its location and the include stack) and sites.txt (unique error locations).
"""
import json
import multiprocessing
import os
import re
import shlex
import shutil
import subprocess
import sys


CAST_OPERATOR = """
	/// Traced cast to another arithmetic type (a CAST operation, not a branch)
	template <typename OtherType>
	    requires(std::is_arithmetic_v<OtherType> && !std::is_same_v<OtherType, bool>)
	operator val<OtherType>() const {
		if SHOULD_TRACE () {
#ifdef ENABLE_TRACING
			auto resultRef = tracing::traceUnaryOp(tracing::CAST, tracing::TypeResolver<OtherType>::to_type(), state);
			return val<OtherType>(resultRef);
#endif
		}
		return val<OtherType>(static_cast<OtherType>(value));
	}

	explicit operator bool() const {"""


def patch_file(path, old, new):
    text = open(path).read()
    if text.count(old) != 1:
        sys.exit(f"expected one {old!r} in {path}, found {text.count(old)}")
    open(path, "w").write(text.replace(old, new))


def make_overlay(include_dir, out, mode):
    overlay = os.path.join(out, "overlay")
    shutil.rmtree(overlay, ignore_errors=True)
    shutil.copytree(os.path.join(include_dir, "nautilus"), os.path.join(overlay, "nautilus"))
    if mode == "baseline":
        return overlay
    val_bool = os.path.join(overlay, "nautilus", "val_bool.hpp")
    if mode == "explicit":
        patch_file(val_bool, "\n\toperator bool() const {", "\n\texplicit operator bool() const {")
    elif mode == "explicit-cast":
        patch_file(val_bool, "\n\toperator bool() const {", "\n" + CAST_OPERATOR)
        patch_file(os.path.join(overlay, "nautilus", "val_ptr.hpp"),
                   "\toperator bool() {\n\t\tval<bool> boolValue = *this;\n\t\treturn boolValue;",
                   "\texplicit operator bool() {\n\t\tval<bool> boolValue = *this;\n\t\treturn static_cast<bool>(boolValue);")
    else:
        sys.exit(f"unknown mode {mode}")
    return overlay


def check(job):
    entry, overlay = job
    args = entry["arguments"] if "arguments" in entry else shlex.split(entry["command"])
    out = []
    skip = False
    for a in args:
        if skip:
            skip = False
            continue
        if a == "-o":
            skip = True
            continue
        if a == "-c":
            continue
        out.append(a)
    # both include roots of the installed Nautilus: <include> and <include>/nautilus
    cmd = [out[0], "-I" + overlay, "-I" + os.path.join(overlay, "nautilus"), "-fsyntax-only", "-ferror-limit=0", "-fno-color-diagnostics"] + out[1:]
    r = subprocess.run(cmd, cwd=entry["directory"], capture_output=True, text=True)
    return entry["file"], r.returncode, r.stderr


def main():
    build, include_dir, out = sys.argv[1:4]
    jobs = int(sys.argv[4]) if len(sys.argv) > 4 else 16
    mode = sys.argv[5] if len(sys.argv) > 5 else "explicit"
    os.makedirs(out, exist_ok=True)
    overlay = make_overlay(include_dir, out, mode)
    entries = [e for e in json.load(open(os.path.join(build, "compile_commands.json")))
               if e["file"].endswith((".cpp", ".cc")) and "/vcpkg_installed/" not in e["file"]
               and "_generated_src/" not in e["file"]]
    with multiprocessing.Pool(jobs) as pool:
        results = pool.map(check, [(e, overlay) for e in entries])
    failed = [(f, err) for f, rc, err in results if rc != 0]
    sites = {}
    with open(os.path.join(out, "errors.txt"), "w") as f:
        for file, err in failed:
            f.write(f"==== {file}\n{err}\n")
            for m in re.finditer(r"^(\S+?):(\d+):(\d+): error: (.*)$", err, re.M):
                loc = f"{os.path.normpath(m.group(1))}:{m.group(2)}"
                sites.setdefault(loc, set()).add(m.group(4))
    with open(os.path.join(out, "sites.txt"), "w") as f:
        for loc in sorted(sites):
            for msg in sorted(sites[loc]):
                f.write(f"{loc}: {msg}\n")
    print(f"{len(entries)} translation units, {len(failed)} with errors, {len(sites)} error locations")


if __name__ == "__main__":
    main()
