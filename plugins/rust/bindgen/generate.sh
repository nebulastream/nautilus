#!/bin/bash
# Writes the bindings of the C API to nautilus-jit-sys/src/bindings.rs, or, with --check, compares them. Needs libclang.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$here/../../.."
bindings="$here/../nautilus-jit-sys/src/bindings.rs"
output="$bindings"
if [ "${1:-}" = "--check" ]; then
	output="$(mktemp)"
	trap 'rm -f "$output"' EXIT
fi
includes=("$root/nautilus/include")
for plugin in simd specialization gpu profiling cache; do
	includes+=("$root/plugins/$plugin/include")
done
# rustfmt looks for its settings in the working directory
cd "$here"
cargo run --quiet --manifest-path "$here/Cargo.toml" -- "$output" "${includes[@]}"
if [ "$output" != "$bindings" ] && ! diff -u "$bindings" "$output"; then
	echo "The bindings are not those of the headers: run plugins/rust/bindgen/generate.sh" >&2
	exit 1
fi
