# Differential AST fuzzer: generates random well-defined integer programs,
# realizes them as traced Nautilus kernels, and asserts every backend (plus the
# interpreter) agrees with an independent native C++ oracle.
#
# Three executables share the same harness (Harness.hpp) / AST layout
# (Ast.hpp, ByteReader.hpp):
#   * nautilus-fuzz         - coverage-guided libFuzzer binary (Clang only),
#                             built when ENABLE_FUZZING=ON.
#   * nautilus-fuzz-replay  - plain main(), no libFuzzer runtime required, built
#                             when ENABLE_FUZZING or ENABLE_FUZZER_REPLAY is ON.
#                             Runs a deterministic built-in corpus or replays
#                             saved crash inputs from argv.
#   * nautilus-fuzz-seedgen - regenerates corpus/ (see SeedGen.cpp), no
#                             libFuzzer runtime required, built when
#                             ENABLE_FUZZING or ENABLE_FUZZER_REPLAY is ON.
#
# All three are opt-in and kept out of the default ctest run.
#
# Build & run:
#   cmake -DENABLE_FUZZING=ON -DCMAKE_CXX_COMPILER=clang++-21 ..
#   cmake --build . --target nautilus-fuzz
#   ./nautilus/test/fuzz/nautilus-fuzz -dict=../nautilus/test/fuzz/dictionary \
#       -max_total_time=120 ../nautilus/test/fuzz/corpus
#
#   cmake -DENABLE_FUZZER_REPLAY=ON ..
#   cmake --build . --target nautilus-fuzz-replay
#   ./nautilus/test/fuzz/nautilus-fuzz-replay            # built-in smoke corpus
#   ./nautilus/test/fuzz/nautilus-fuzz-replay crash-1234 # replay a finding
#
#   cmake --build . --target nautilus-fuzz-seedgen
#   ./nautilus/test/fuzz/nautilus-fuzz-seedgen ../nautilus/test/fuzz/corpus
#   ./nautilus/test/fuzz/nautilus-fuzz-seedgen --check ../nautilus/test/fuzz/corpus
#
# Long, parallel sessions with crash triage (what the weekly CI sweep runs):
#   ../nautilus/test/fuzz/run-fuzz.sh --fuzzer ./nautilus/test/fuzz/nautilus-fuzz \
#       --work /tmp/fuzz-work --time 3600

function(_nautilus_fuzz_common target)
	target_link_libraries(${target} PRIVATE nautilus)
	if (ENABLE_SIMD_PLUGIN)
		target_link_libraries(${target} PRIVATE nautilus-simd-registered) # the configurations with `simd.vectorize`
	endif ()
	if (ENABLE_LOGGING)
		target_link_libraries(${target} PRIVATE spdlog::spdlog)
	endif ()
	if (ENABLE_CACHE_PLUGIN)
		# the cache mode (NAUTILUS_FUZZ_CACHE=1); the build id lets the entries name the thunks of the kernels
		target_link_libraries(${target} PRIVATE nautilus-cache)
		target_compile_definitions(${target} PRIVATE NAUTILUS_FUZZ_WITH_CACHE)
		if (NOT APPLE)
			target_link_options(${target} PRIVATE -Wl,--build-id)
		endif ()
	endif ()
	if (ENABLE_AOT_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
		target_link_libraries(${target} PRIVATE nautilus-aot)
		# the ahead-of-time mode (NAUTILUS_FUZZ_AOT=1)
		target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../common)
		target_compile_definitions(${target} PRIVATE NAUTILUS_FUZZ_WITH_AOT
				NAUTILUS_TEST_C_COMPILER="${CMAKE_C_COMPILER}")
	endif ()
	# the library functions of the extended grammar (EvalLibrary.hpp); without a plugin they are calls of the oracle
	if (ENABLE_STD_PLUGIN)
		target_link_libraries(${target} PRIVATE nautilus-std)
		target_compile_definitions(${target} PRIVATE NAUTILUS_FUZZ_HAS_STD)
	endif ()
	if (ENABLE_BUILTIN_PLUGIN)
		target_link_libraries(${target} PRIVATE nautilus-builtin)
		target_compile_definitions(${target} PRIVATE NAUTILUS_FUZZ_HAS_BUILTIN)
	endif ()
	# Kind::LoadAs and StoreAs read and write the elements as another type; the interpreter does that in this code
	target_compile_options(${target} PRIVATE -fno-strict-aliasing)
	# the extension mode (EvalExtensions.hpp) uses the types of these plugins
	if (ENABLE_SIMD_PLUGIN AND ENABLE_BUILTIN_PLUGIN)
		target_link_libraries(${target} PRIVATE nautilus-simd nautilus-builtin)
		target_compile_definitions(${target} PRIVATE NAUTILUS_FUZZ_HAS_EXTENSIONS)
	endif ()
endfunction()

if (ENABLE_FUZZING)
	add_executable(nautilus-fuzz FuzzMain.cpp)
	_nautilus_fuzz_common(nautilus-fuzz)
	# Link the libFuzzer runtime (provides main + the coverage-driven mutation
	# loop). The rest of the build is instrumented with -fsanitize=fuzzer-no-link,
	# set globally when ENABLE_FUZZING is on.
	target_compile_options(nautilus-fuzz PRIVATE -fsanitize=fuzzer)
	target_link_options(nautilus-fuzz PRIVATE -fsanitize=fuzzer)
endif ()

if (ENABLE_FUZZING OR ENABLE_FUZZER_REPLAY)
	add_executable(nautilus-fuzz-replay ReplayMain.cpp)
	_nautilus_fuzz_common(nautilus-fuzz-replay)

	# Seed-corpus generator (issue #359): a small standalone tool, not linked
	# against libnautilus (it only needs the header-only AST/ByteReader
	# layout), that regenerates corpus/ from Ast.hpp's own Kind/TypeId tables.
	add_executable(nautilus-fuzz-seedgen SeedGen.cpp)

	# The smoke corpus and the committed seeds, for ctest runs of a build that has the replay driver. Not part of a
	# default build: the targets exist only with ENABLE_FUZZER_REPLAY or ENABLE_FUZZING.
	enable_testing()
	add_test(NAME fuzz-replay-smoke COMMAND nautilus-fuzz-replay)
	add_test(NAME fuzz-replay-seeds COMMAND nautilus-fuzz-replay ${CMAKE_CURRENT_SOURCE_DIR}/corpus)
	# inputs of earlier findings (README.md "Regression inputs")
	add_test(NAME fuzz-replay-regressions COMMAND nautilus-fuzz-replay ${CMAKE_CURRENT_SOURCE_DIR}/regressions)
	# The compiler calls of the cpp backend take three quarters of a run. The modes that use this multiply the compiles or
	# check only what happens before a backend, so they leave it out; the weekly sweep has the save/load mode with it.
	set(_fuzz_mode_backends "NAUTILUS_FUZZ_BACKENDS=mlir,tbc,tbc-jit,asmjit,tiered,interpreter")
	# the same smoke corpus with the save/load mode: every kernel is also saved, loaded on a fresh engine and run (M5.5)
	add_test(NAME fuzz-replay-smoke-save-load COMMAND nautilus-fuzz-replay)
	set_tests_properties(fuzz-replay-smoke-save-load PROPERTIES ENVIRONMENT "NAUTILUS_FUZZ_SAVE_LOAD=1;${_fuzz_mode_backends}")
	# the same smoke corpus with the cache mode: every kernel is found again by L0, L1 and L2 and run (M5.7)
	if (ENABLE_CACHE_PLUGIN)
		add_test(NAME fuzz-replay-smoke-cache COMMAND nautilus-fuzz-replay)
		set_tests_properties(fuzz-replay-smoke-cache PROPERTIES
				ENVIRONMENT "NAUTILUS_FUZZ_CACHE=1;NAUTILUS_FUZZ_ITERATIONS=500;${_fuzz_mode_backends}"
				LABELS fuzz TIMEOUT 2400)
	endif ()
	# a part of it with the ahead-of-time mode: every kernel of `mlir` is also linked by the system linker and run
	if (NAUTILUS_AOT_OBJECTS AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
		add_test(NAME fuzz-replay-smoke-aot COMMAND nautilus-fuzz-replay)
		set_tests_properties(fuzz-replay-smoke-aot PROPERTIES
				ENVIRONMENT "NAUTILUS_FUZZ_AOT=1;NAUTILUS_FUZZ_ITERATIONS=100;NAUTILUS_FUZZ_BACKENDS=mlir"
				LABELS fuzz TIMEOUT 2400)
	endif ()
	# the same smoke corpus with the edge-arithmetic mode: unguarded divisors, shift amounts and float to integer casts
	# against an oracle that computes D10/D11 and expects the exception (06-semantics.md §4)
	add_test(NAME fuzz-replay-smoke-edge-arith COMMAND nautilus-fuzz-replay)
	set_tests_properties(fuzz-replay-smoke-edge-arith PROPERTIES ENVIRONMENT NAUTILUS_FUZZ_EDGE_ARITH=1)
	# a finding leaves its pre-SSA NIR image and its call; an input without a finding leaves nothing
	add_test(NAME fuzz-replay-reproducer
			COMMAND ${CMAKE_COMMAND} -DREPLAY=$<TARGET_FILE:nautilus-fuzz-replay>
			-DWORK=${CMAKE_CURRENT_BINARY_DIR}/reproducer-test
			-P ${CMAKE_CURRENT_SOURCE_DIR}/check_reproducer.cmake)
	# the same smoke corpus with the extension mode: the operators run on simd.vec and builtin.i128, on every backend with
	# the handlers, with the fallbacks alone and with the traits ignored (04-extensions.md §5)
	if (ENABLE_SIMD_PLUGIN AND ENABLE_BUILTIN_PLUGIN)
		add_test(NAME fuzz-replay-smoke-extensions COMMAND nautilus-fuzz-replay)
		set_tests_properties(fuzz-replay-smoke-extensions PROPERTIES
				ENVIRONMENT "NAUTILUS_IR_VERIFY=1;NAUTILUS_FUZZ_EXTENSIONS=1;NAUTILUS_FUZZ_ITERATIONS=500"
				LABELS fuzz TIMEOUT 1200)
	endif ()
	# the same smoke corpus with the verifier after every stage of both pipelines
	add_test(NAME fuzz-replay-smoke-verify COMMAND nautilus-fuzz-replay)
	set_tests_properties(fuzz-replay-smoke-verify PROPERTIES ENVIRONMENT "NAUTILUS_IR_VERIFY=1;${_fuzz_mode_backends}")
	set_tests_properties(fuzz-replay-smoke fuzz-replay-seeds fuzz-replay-regressions fuzz-replay-smoke-save-load
			fuzz-replay-smoke-edge-arith fuzz-replay-smoke-verify fuzz-replay-reproducer PROPERTIES LABELS fuzz TIMEOUT 2400)
endif ()

# NIR format fuzzers (M1.6): the binary image loader, the verifier and the text parser. They link only nautilus-nir.
if (ENABLE_FUZZING)
	add_executable(nautilus-nir-fuzz NirImageFuzz.cpp)
	target_link_libraries(nautilus-nir-fuzz PRIVATE nautilus-nir)
	target_compile_options(nautilus-nir-fuzz PRIVATE -fsanitize=fuzzer)
	target_link_options(nautilus-nir-fuzz PRIVATE -fsanitize=fuzzer)
endif ()
if (ENABLE_FUZZING OR ENABLE_FUZZER_REPLAY)
	add_executable(nautilus-nir-fuzz-replay NirReplayMain.cpp)
	target_link_libraries(nautilus-nir-fuzz-replay PRIVATE nautilus-nir)
endif ()
