#!/usr/bin/env bash
# Runs the tests of build directories, one directory after the other: run-tests.sh <directory>... A failure in one does
# not keep the next from running. Each is split into as many parts at the same time as there are cores.
# `ctest -j` would not do, because tests write dumps and generated sources under fixed names into the temporary
# directory and look for them there. Each part has a temporary directory of its own. The parts do share the working
# directory of a test: one that looks for files there needs a ScratchDirectory (nautilus/test/common).
set -uo pipefail

parts=$(getconf _NPROCESSORS_ONLN)
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT

run_directory() { # <directory> <directory for the logs>
	local directory=$1 logs=$2 pids=() status=0 part
	if [ ! -f "$directory/CTestTestfile.cmake" ]; then
		echo "$directory has no tests: it is not part of this build"
		return 1
	fi
	for part in $(seq "$parts"); do
		mkdir -p "$logs/$part"
		TMPDIR="$logs/$part" ctest --test-dir "$directory" -I "$part,,$parts" --no-tests=ignore --output-on-failure \
			--timeout 300 >"$logs/$part.log" 2>&1 &
		pids+=($!)
	done
	for part in $(seq "$parts"); do
		wait "${pids[$((part - 1))]}" || status=1
		echo "::group::$directory, part $part of $parts: $(grep 'tests passed' "$logs/$part.log" || echo 'no tests')"
		cat "$logs/$part.log"
		echo "::endgroup::"
	done
	# for the workflow, which uploads them (nautilus/test/common/LlvmIr.cpp)
	for part in "$logs"/*/nautilus-llvm-ir-mismatches; do
		[ ! -d "$part" ] || cp -r "$part" "${TMPDIR:-/tmp}"
	done
	# (outside of the groups, which are folded)
	grep -hE '\((Failed|Timeout|SEGFAULT|Subprocess aborted|Not Run|ILLEGAL|BUS_ERROR|NUMERICAL|Exit code .*)\)$' "$logs"/*.log
	return $status
}

failed=()
for directory in "$@"; do
	start=$SECONDS
	run_directory "$directory" "$root/${directory//\//_}" || failed+=("$directory")
	echo "$directory: $((SECONDS - start)) s"
done
if [ ${#failed[@]} -gt 0 ]; then
	echo "failed: ${failed[*]}"
	exit 1
fi
