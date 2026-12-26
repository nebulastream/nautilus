#!/bin/bash
# Regenerates the trace references of nautilus-tracing-tests: nautilus/test/data/<category>/nir/<name>.nir
#
# Usage: ./s/regenerate-trace-data.sh [build directory, default build/dev]
#
# References that match are not touched. Those that differ are deleted, written by a second run of the tests and verified
# by a third. A build with ENABLE_SHORT_CIRCUIT_BOOL writes the .shortcircuit.nir files next to the default ones.

set -euo pipefail

case "${1:-}" in
-h | --help)
	sed -n '2,8p' "$0" | sed 's/^# \{0,1\}//'
	exit 0
	;;
esac

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build="${1:-${root}/build/dev}"
log="$(mktemp)"
trap 'rm -f "${log}"' EXIT

if [ ! -f "${build}/CMakeCache.txt" ]; then
	echo "${build} is not configured, e.g. with: cmake --preset dev" >&2
	exit 1
fi
cmake --build "${build}" --target nautilus-tracing-tests
tests="${build}/nautilus/test/execution-tests/nautilus-tracing-tests"

"${tests}" >"${log}" 2>&1 || true
# a mismatch prints "Trace mismatch: (exp vs act) <reference> <actual>"; the actual text is a temporary file
sed -n 's/^Trace mismatch: (exp vs act) \(.*\) \(\/tmp\/actual_trace_[A-Za-z0-9]*\)$/\1\t\2/p' "${log}" | sort -u |
	while IFS=$'\t' read -r reference actual; do
		case "${reference}" in
		*/nautilus/test/data/*.nir) rm -f "${reference}" ;;
		esac
		rm -f "${actual}"
	done
"${tests}" >"${log}" 2>&1 || true
if ! "${tests}" >"${log}" 2>&1; then
	echo "The tests still fail:" >&2
	tail -n 40 "${log}" >&2
	exit 1
fi
git -C "${root}" status --short -- nautilus/test/data
echo "The references are up to date. Read every changed file before you commit them."
