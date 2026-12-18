#!/usr/bin/env bash
# Builds the harness for both Nautilus installations (ENABLE_SHORT_CIRCUIT_BOOL off / on) at host -O0 and -O2 and runs
# every case. Results: results/<run id>/<config>.jsonl and summary.txt.
#
# usage: run.sh <run id> <number of generated cases> [seed] [jobs per config] [bool type: cxx | val, see gen.py]
# Needs: <repo>/inst-sc-off and <repo>/inst-sc-on (cmake --install of Nautilus with -DENABLE_SHORT_CIRCUIT_BOOL=OFF/ON)
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
repo=$(cd "$here/../.." && pwd)
run=$1 count=$2 seed=${3:-1} jobs=${4:-8} booltype=${5:-cxx}
mlir=${MLIR_CMAKE_DIR:-/data-ssd/lukas/nes-toolchain/nes-llvm-22-clang22-v2-x64-none-libstdcxx/clang/lib/cmake}
cxx=${CXX:-/usr/bin/clang++-22}
out="$here/results/$run"
mkdir -p "$out"
if [ -n "$(git -C "$repo" status --porcelain -- tools/bool-difftest ':!tools/bool-difftest/results')" ]; then
	echo "commit tools/bool-difftest first" >&2
	exit 1
fi
python3 "$here/gen.py" "$here/gen" "$count" "$seed" 25 "$booltype"
{
	echo "commit $(git -C "$repo" rev-parse HEAD)"
	echo "generated $count cases, seed $seed, bool type $booltype"
	echo "compiler $($cxx --version | head -1)"
	echo "timeout 20 s per mode, inputs a,b in -2..2, out = {0,1,0,1,0,1,0,1}"
} > "$out/config.txt"
for sc in off on; do
	for opt in O0 O2; do
		b="$here/build-$sc-$opt"
		(cmake -S "$here" -B "$b" -G Ninja -DCMAKE_CXX_COMPILER="$cxx" -DCMAKE_BUILD_TYPE= -DHOST_OPT=-$opt \
			-DCMAKE_PREFIX_PATH="$repo/inst-sc-$sc" -DMLIR_DIR="$mlir/mlir" -DLLVM_DIR="$mlir/llvm" \
			-DGENERATED_DIR="$here/gen" && ninja -C "$b" -j 24) > "$out/build-$sc-$opt.log" 2>&1 &
	done
done
wait
for sc in off on; do
	for opt in O0 O2; do
		for ((i = 0; i < jobs; i++)); do
			"$here/build-$sc-$opt/bool-difftest" --shard $i/$jobs --timeout 20 > "$out/sc-$sc-$opt.$i.jsonl" &
		done
	done
done
wait
cat "$out"/sc-*.jsonl > "$out/all.jsonl"
rm "$out"/sc-*.jsonl
python3 "$here/analyze.py" "$out/all.jsonl" > "$out/summary.txt"
python3 "$here/analyze.py" "$out/all.jsonl" --details > "$out/details.txt"
echo "done: $out/summary.txt"
