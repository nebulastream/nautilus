#!/bin/bash
# Updates the reference files of the tests: traces, LLVM IR, images and device code (nautilus/test/README.md).
#
# Usage: ./s/update-test-references.sh [build directory, default build/dev]
#
# A file that matches is not touched, and none is created. Only what the build contains is updated: LLVM IR needs
# -DENABLE_LLVM_IR_TEST=ON, and a build with ENABLE_SHORT_CIRCUIT_BOOL writes the .shortcircuit files.

set -euo pipefail

if [ "${1:-}" = "-h" ] || [ "${1:-}" = "--help" ]; then
	sed -n '2,7p' "$0" | sed 's/^# \{0,1\}//'
	exit 0
fi

root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
build="${1:-${root}/build/dev}"
if [ ! -f "${build}/CMakeCache.txt" ]; then
	echo "${build} is not configured, e.g. with: cmake --preset dev" >&2
	exit 1
fi

targets=()
for target in nautilus-program-tests nautilus-tracing-unit-tests nautilus-nir-tests nautilus-std-tests \
	nautilus-builtin-tests nautilus-specialization-tests nautilus-simd-llvm-ir-test nautilus-inlining-llvm-ir-test \
	nautilus-gpu-tracing-tests nautilus-gpu-codegen-tests; do
	if cmake --build "${build}" --target help | grep -qE "(^|[ /])${target}(:|$)"; then
		targets+=("${target}")
	fi
done
cmake --build "${build}" --target "${targets[@]}"

status=0
for target in "${targets[@]}"; do
	binary="$(find "${build}" -name "${target}" -type f -perm -u+x | head -n 1)"
	NAUTILUS_UPDATE_GOLDEN=1 "${binary}" >/dev/null 2>&1 || true
	echo "== ${target}"
	"${binary}" || status=1
done
git -C "${root}" status --short -- '*/test/data/*'
echo "Read every changed file before you commit them."
exit "${status}"
