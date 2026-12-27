#!/bin/sh
# Smoke test for the runner image: the path of the web UI, from the source to the
# manifest. Runs the positive fixtures and every example of the gallery on every
# backend with the hardening flags the server uses, then the opt-in passes and
# the negative fixtures, and checks exit codes and manifests.
#
# Usage: ./run_smoke.sh [image-tag]     (default: nautilus-playground-runner)
#   SMOKE_BACKENDS   the CPU backends of the image (default: "mlir cpp tbc asmjit")
#   SMOKE_JOBS       containers at a time (default: 2)
set -u

SMOKE_DIR="$(cd "$(dirname "$0")" && pwd)"
EXAMPLES_DIR="$SMOKE_DIR/../../server/src/examples"

# run_fixture <source> <backend> <expected exit> <passes: none|all> <stage>...
# One container; prints ok or FAIL and returns 1 for the latter.
run_fixture() {
	fixture="$1"
	backend="$2"
	expected_exit="$3"
	passes="$4"
	shift 4
	name="$(basename "$fixture" .cpp) [$backend, passes: $passes]"
	job="$SMOKE_WORK/$(basename "$fixture" .cpp)-$backend-$passes"
	mkdir -p "$job/in" "$job/out"
	# Linux daemons preserve host ownership on bind mounts; the runner's
	# non-root user must be able to write /out.
	chmod 777 "$job/out"
	cp "$fixture" "$job/in/user_module.cpp"

	enable=0
	[ "$passes" = all ] && enable=1
	docker run --rm \
		--network=none --read-only \
		--tmpfs /work:rw,exec,size=512m,mode=1777 \
		-v "$job/in:/in:ro" -v "$job/out:/out:rw" \
		--memory=2g --memory-swap=2g --cpus=2 --pids-limit=128 \
		--cap-drop=ALL --security-opt=no-new-privileges \
		--ulimit fsize=268435456 --ulimit core=0 --ulimit nofile=256 \
		-e PG_BACKEND="$backend" \
		-e PG_ENABLE_INLINING=$enable -e PG_ENABLE_LICM=$enable \
		-e PG_ENABLE_STRENGTH_REDUCTION=$enable -e PG_ENABLE_VECTORIZATION=$enable \
		"$SMOKE_IMAGE" > /dev/null 2>&1
	actual=$?

	if [ "$actual" -ne "$expected_exit" ]; then
		echo "FAIL $name: exit $actual, expected $expected_exit"
		cat "$job"/out/*_stderr.txt 2> /dev/null | head -n 20
		return 1
	fi

	if [ "$expected_exit" -eq 0 ]; then
		manifest="$job/out/manifest.json"
		case "$backend" in
		mlir) backend_key="after_mlir_generation" ;;
		cpp | cuda | metal) backend_key="after_c_generation" ;;
		tbc) backend_key="after_tbc_generation" ;;
		asmjit) backend_key="after_asmjit_generation" ;;
		esac
		for key in after_nir_tracing after_nir_conversion mermaid "$backend_key" "$@"; do
			if ! grep -q "\"key\":\"$key\"" "$manifest"; then
				echo "FAIL $name: manifest missing stage $key"
				return 1
			fi
		done
		# What the web UI shows besides the stages: the links to the source, the signatures and the report.
		for text in '; user_module.cpp:[0-9]' '"signature":"' '"explanation":"module.name'; do
			if ! grep -q "$text" "$manifest"; then
				echo "FAIL $name: manifest has no $text"
				return 1
			fi
		done
		# A dump that STAGE_TABLE (manifest.hpp) does not know.
		if grep -q '"phase":"other"' "$manifest"; then
			echo "FAIL $name: manifest has a stage without a title"
			return 1
		fi
	fi
	echo "ok   $name"
}

if [ "${1:-}" = "--fixture" ]; then
	shift
	run_fixture "$@"
	exit
fi

SMOKE_IMAGE="${1:-nautilus-playground-runner}"
SMOKE_WORK="$(mktemp -d)"
export SMOKE_IMAGE SMOKE_WORK
SMOKE_BACKENDS="${SMOKE_BACKENDS:-mlir cpp tbc asmjit}"
first_backend="${SMOKE_BACKENDS%% *}"

{
	for backend in $SMOKE_BACKENDS; do
		for fixture in basic loops branch_folding std_plugin exceptions gpu_kernel; do
			echo "$SMOKE_DIR/$fixture.cpp $backend 0 none"
		done
		for example in "$EXAMPLES_DIR"/*.cpp; do
			echo "$example $backend 0 none"
		done
		echo "$EXAMPLES_DIR/11_opt_in_passes.cpp $backend 0 all after_nir_pass_01_inline after_nir_passes"
		# Not on ARM: the vectorizer leaves loops that append alone there.
		case "$backend-$(uname -m)" in
		mlir-x86_64 | asmjit-x86_64)
			echo "$EXAMPLES_DIR/15_loop_vectorizer.cpp $backend 0 all after_nir_pass_01_simd.vectorize after_nir_legalization"
			;;
		esac
	done

	# GPU kernels are generated only (no GPU in the image).
	for backend in cuda metal; do
		for fixture in "$SMOKE_DIR/gpu_kernel.cpp" "$EXAMPLES_DIR/12_gpu_plugin.cpp"; do
			echo "$fixture $backend 0 none after_nir_pass_01_gpu.partition after_gpu_partition after_gpu_generation"
		done
	done

	echo "$SMOKE_DIR/compile_error.cpp $first_backend 10 none"
	echo "$SMOKE_DIR/infinite_trace.cpp $first_backend 12 none"
} > "$SMOKE_WORK/jobs"

xargs -P "${SMOKE_JOBS:-2}" -L 1 "$0" --fixture < "$SMOKE_WORK/jobs"
status=$?

rm -rf "$SMOKE_WORK"
if [ "$status" -ne 0 ]; then
	echo "smoke failure(s), see FAIL above"
	exit 1
fi
echo "all smoke tests passed"
