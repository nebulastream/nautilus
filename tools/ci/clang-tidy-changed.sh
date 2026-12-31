#!/usr/bin/env bash
# Runs clang-tidy (.clang-tidy) on the lines that differ from a base revision: clang-tidy-changed.sh <build directory>
# [base, default origin/nautilus-0.4]. Only the changed lines of .cpp files and of their parts (X.inc.hpp) count, so the
# code that is there does not have to be clean first. The build directory needs a compile_commands.json; sources that it does not build (the MLIR
# backend without MLIR, the lowering of another architecture) and vendored code are skipped.
set -euo pipefail

build=$1
base=${2:-origin/nautilus-0.4}
cd "$(git rev-parse --show-toplevel)"

tidy=${CLANG_TIDY:-clang-tidy}
if ! command -v "$tidy" >/dev/null; then
	echo "$tidy not found; set CLANG_TIDY" >&2
	exit 2
fi
diff_tool=${CLANG_TIDY_DIFF:-}
if [ -z "$diff_tool" ]; then
	for candidate in clang-tidy-diff clang-tidy-diff.py "clang-tidy-diff-${tidy##*-}.py"; do
		if command -v "$candidate" >/dev/null 2>&1; then
			diff_tool=$candidate
			break
		fi
	done
fi
if [ -z "$diff_tool" ]; then
	echo "clang-tidy-diff not found (package clang-tidy or clang-tools); set CLANG_TIDY_DIFF" >&2
	exit 2
fi

merge_base=$(git merge-base "$base" HEAD)
# Only what the build compiles: for any other file clang-tidy borrows the command of a neighbor, and reports the errors
# of compiling, say, the AArch64 lowering for x86. A test of nautilus_add_aot_library() includes headers that the build
# generates (in `<name>-aot`): it is skipped in a build directory that is only configured.
mapfile -t files < <(git diff --name-only --diff-filter=d "$merge_base" -- '*.cpp' | python3 -c '
import glob, json, os, re, sys
def headers_missing(entry):
    folders = re.findall(r"-(?:I|isystem) ?(\S+-aot)(?=\s|$)", entry["command"])
    return any(not glob.glob(os.path.join(folder, "*.h")) for folder in folders)
built = {os.path.realpath(entry["file"]) for entry in json.load(open(sys.argv[1])) if not headers_missing(entry)}
for line in sys.stdin:
    name = line.strip()
    if "third_party/" not in name and os.path.realpath(name) in built:
        print(name)
' "$build/compile_commands.json")
# A part (`X.inc.hpp`) is compiled as part of the one file that includes it and has no command of its own: its changed
# lines are checked through that file.
status=0
while IFS=$'\t' read -r owner filter; do
	[ -n "$owner" ] || continue
	printf 'clang-tidy on the changed lines of the parts of %s\n' "$owner"
	"$tidy" -p "$build" -quiet -line-filter="$filter" "$owner" || status=1
done < <(git diff -U0 --no-color "$merge_base" -- '*.inc.hpp' | python3 -c '
import json, os, re, sys
built = {os.path.realpath(entry["file"]) for entry in json.load(open(sys.argv[1]))}
ranges, name = {}, None
for line in sys.stdin:
    if line.startswith("+++ "):
        name = line[6:].strip() if line.startswith("+++ b/") else None
    elif line.startswith("@@") and name:
        start, count = re.match(r"@@ -\S+ \+(\d+)(?:,(\d+))?", line).groups()
        if count != "0":
            ranges.setdefault(name, []).append([int(start), int(start) + int(count or 1) - 1])
owners = {}
for part, lines in ranges.items():
    folder = os.path.dirname(part)
    for candidate in sorted(os.listdir(folder)):
        path = os.path.join(folder, candidate)
        if candidate.endswith(".cpp") and os.path.realpath(path) in built:
            if "#include \"" + os.path.basename(part) + "\"" in open(path).read():
                owners.setdefault(path, []).append({"name": os.path.basename(part), "lines": lines})
for owner, parts in owners.items():
    print(owner + "\t" + json.dumps(parts))
' "$build/compile_commands.json")

if [ ${#files[@]} -eq 0 ]; then
	echo "no changed source that $build compiles"
	exit $status
fi
printf 'clang-tidy on the changed lines of %s\n' "${files[*]}"

# With the old names of the files that moved: without them git takes each for a new file, all of whose lines changed.
mapfile -t moved < <(git diff -M --name-status --diff-filter=R "$merge_base" -- '*.cpp' | cut -f2)
git diff -M -U0 --no-color "$merge_base" -- "${files[@]}" "${moved[@]}" \
	| "$diff_tool" -p1 -path "$build" -clang-tidy-binary "$(command -v "$tidy")" -j "$(getconf _NPROCESSORS_ONLN)" -quiet \
	|| status=1
exit $status
