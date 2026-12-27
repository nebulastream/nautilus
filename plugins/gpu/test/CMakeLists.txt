# GPU execution tests (interpreter + compiler backends)
nautilus_add_test(nautilus-gpu-execution-tests INLINE C_API LIBRARIES nautilus-gpu nautilus-std
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/common
        SOURCES GPUExecutionTest.cpp GPULaunchTest.cpp)
# Only enable Metal GPU execution tests on Apple (requires Metal device + toolchain at runtime)
if (ENABLE_METAL_BACKEND AND APPLE)
    target_compile_definitions(nautilus-gpu-execution-tests PRIVATE ENABLE_METAL_EXECUTION)
endif ()

# The generated CUDA and Metal sources, compiled by the host's Clang (its address spaces stand in for those of MSL) and
# run on the emulator. The compiled kernels call back into the executable.
if (ENABLE_TRACING AND ENABLE_CUDA_BACKEND AND ENABLE_METAL_BACKEND AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    nautilus_add_test(nautilus-gpu-source-tests LIBRARIES nautilus-gpu nautilus-std
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR}/../src
            DEFINITIONS NAUTILUS_GPU_TEST_CXX="${CMAKE_CXX_COMPILER}"
            NAUTILUS_GPU_TEST_SHIM="${CMAKE_CURRENT_SOURCE_DIR}/shim"
            SOURCES GPUSourceTest.cpp GPUEmitterTest.cpp)
    set_target_properties(nautilus-gpu-source-tests PROPERTIES ENABLE_EXPORTS ON)
endif ()

# The GPU mode of the differential fuzzer (fuzz/GpuHarness.hpp): the libFuzzer target needs ENABLE_FUZZING, the replay
# driver belongs to every build with the plugin, so that each CI leg runs the smoke corpus on the devices it has. A
# program takes seconds where the generated sources go through the host's compiler, hence the small corpus.
if (ENABLE_TRACING)
    set(gpuFuzzTargets nautilus-gpu-fuzz-replay)
    add_executable(nautilus-gpu-fuzz-replay fuzz/GpuReplayMain.cpp)
    if (ENABLE_FUZZING)
        add_executable(nautilus-gpu-fuzz fuzz/GpuFuzzMain.cpp)
        target_compile_options(nautilus-gpu-fuzz PRIVATE -fsanitize=fuzzer)
        target_link_options(nautilus-gpu-fuzz PRIVATE -fsanitize=fuzzer)
        list(APPEND gpuFuzzTargets nautilus-gpu-fuzz)
    endif ()
    foreach (target ${gpuFuzzTargets})
        target_link_libraries(${target} PRIVATE nautilus-gpu)
        if (ENABLE_LOGGING)
            target_link_libraries(${target} PRIVATE spdlog::spdlog)
        endif ()
        set_target_properties(${target} PROPERTIES ENABLE_EXPORTS ON)
        target_include_directories(${target} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_SOURCE_DIR}/../src
                ${PROJECT_SOURCE_DIR}/nautilus/src)
        if (TARGET nautilus-gpu-source-tests)
            target_compile_definitions(${target} PRIVATE
                    NAUTILUS_GPU_TEST_CXX="${CMAKE_CXX_COMPILER}"
                    NAUTILUS_GPU_TEST_SHIM="${CMAKE_CURRENT_SOURCE_DIR}/shim")
        endif ()
    endforeach ()
    add_test(NAME gpu-fuzz-smoke COMMAND nautilus-gpu-fuzz-replay)
    add_test(NAME gpu-fuzz-smoke-edge-arith COMMAND nautilus-gpu-fuzz-replay)
    set_tests_properties(gpu-fuzz-smoke PROPERTIES ENVIRONMENT "NAUTILUS_FUZZ_ITERATIONS=80")
    set_tests_properties(gpu-fuzz-smoke-edge-arith PROPERTIES
            ENVIRONMENT "NAUTILUS_FUZZ_ITERATIONS=40;NAUTILUS_FUZZ_EDGE_ARITH=1")
    set_tests_properties(gpu-fuzz-smoke gpu-fuzz-smoke-edge-arith PROPERTIES LABELS fuzz TIMEOUT 1200)
endif ()

# The benchmarks of the hardware validation, with a dry run on the host as a test.
if (ENABLE_TRACING)
    add_subdirectory(${PROJECT_SOURCE_DIR}/tools/gpu-validate gpu-validate)
endif ()

# The dumps depend on the source locations and the evaluation order of Clang.
if (ENABLE_TRACING AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    nautilus_add_test(nautilus-gpu-tracing-tests INLINE LIBRARIES nautilus-gpu nautilus-std
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR}/../src
            SOURCES GPUTracingTest.cpp)
    nautilus_add_test(nautilus-gpu-codegen-tests INLINE LIBRARIES nautilus-gpu nautilus-std
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/common ${CMAKE_CURRENT_SOURCE_DIR}/../src
            SOURCES GPUCodegenTest.cpp)
endif ()
