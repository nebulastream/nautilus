#!/usr/bin/env bash
# Runs the tests of a build directory in as many parts at the same time as there are cores: run-tests.sh <directory>.
# `ctest -j` would not do, because tests write dumps and generated sources under fixed names into the temporary
# directory and look for them there. Each part has a temporary directory of its own. The parts do share the working
# directory of a test: one that looks for files there needs a ScratchDirectory (nautilus/test/common).
set -uo pipefail

directory=$1
parts=$(getconf _NPROCESSORS_ONLN)
root=$(mktemp -d)
trap 'rm -rf "$root"' EXIT

pids=()
for part in $(seq "$parts"); do
	mkdir "$root/$part"
	TMPDIR="$root/$part" ctest --test-dir "$directory" -I "$part,,$parts" --no-tests=ignore --output-on-failure \
		--timeout 300 >"$root/$part.log" 2>&1 &
	pids+=($!)
done

status=0
for part in $(seq "$parts"); do
	wait "${pids[$((part - 1))]}" || status=1
	echo "::group::part $part of $parts: $(grep 'tests passed' "$root/$part.log" || echo 'no tests')"
	cat "$root/$part.log"
	echo "::endgroup::"
done
# (outside of the groups, which are folded)
grep -hE '\((Failed|Timeout|SEGFAULT|Subprocess aborted|Not Run|ILLEGAL|BUS_ERROR|NUMERICAL|Exit code .*)\)$' "$root"/*.log
exit $status
