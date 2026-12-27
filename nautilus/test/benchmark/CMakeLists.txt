if (ENABLE_TRACING AND ENABLE_BENCHMARKS)
    add_executable(nautilus-benchmarks
            TracingBenchmark.cpp
            ExecutionBenchmark.cpp
            TieredCompilationBenchmark.cpp
    )
    target_include_directories(nautilus-benchmarks PRIVATE
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../common>
            $<INSTALL_INTERFACE:src/nautilus/>)
    target_include_directories(nautilus-benchmarks PRIVATE
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../src>
            $<INSTALL_INTERFACE:src/nautilus/>)

    target_link_libraries(nautilus-benchmarks PUBLIC nautilus Catch2::Catch2WithMain nautilus-sanitizer-suppressions)
    if (ENABLE_SIMD_PLUGIN)
        target_link_libraries(nautilus-benchmarks PRIVATE nautilus-simd-registered) # the `_vectorize` benchmarks
        target_compile_definitions(nautilus-benchmarks PRIVATE NAUTILUS_SIMD_PLUGIN)
    endif ()
    if (ENABLE_CACHE_PLUGIN)
        target_sources(nautilus-benchmarks PRIVATE CacheBenchmark.cpp) # the `cache_` benchmarks
        target_link_libraries(nautilus-benchmarks PRIVATE nautilus-cache nautilus-test-temporary-directory)
    endif ()
    list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
    catch_discover_tests(nautilus-benchmarks EXTRA_ARGS --allow-running-no-tests)

    # the tracer alone, for a profiler: nautilus-tracing-corpus [function [reps [mode]]]
    add_executable(nautilus-tracing-corpus TracingCorpus.cpp)
    target_include_directories(nautilus-tracing-corpus PRIVATE
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../common>
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../src>)
    target_link_libraries(nautilus-tracing-corpus PRIVATE nautilus)

    # Per-stage compile cost per operation of small and large kernels:
    # nautilus-compile-bench [repetitions [kernel [backend]]]
    add_executable(nautilus-compile-bench CompileTimeBench.cpp)
    target_link_libraries(nautilus-compile-bench PRIVATE nautilus)

    # The fixed cost of a compile: registerFunction of tiny kernels on one engine, wall time against the stages
    # nautilus-fixed-cost-bench [repetitions [kernel [backend]]]
    add_executable(nautilus-fixed-cost-bench FixedCostBench.cpp)
    target_link_libraries(nautilus-fixed-cost-bench PRIVATE nautilus)

    # How the cost of the passes on NIR grows with their input: nautilus-pass-scaling [case-filter [repetitions]]
    add_executable(nautilus-pass-scaling PassScalingBench.cpp)
    target_include_directories(nautilus-pass-scaling PRIVATE $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../src>)
    target_link_libraries(nautilus-pass-scaling PRIVATE nautilus-nir)
    if (ENABLE_SIMD_PLUGIN)
        target_link_libraries(nautilus-pass-scaling PRIVATE nautilus-simd-nir)
        target_compile_definitions(nautilus-pass-scaling PRIVATE NAUTILUS_SIMD_PLUGIN)
    endif ()
    if (ENABLE_SPECIALIZATION_PLUGIN)
        target_link_libraries(nautilus-pass-scaling PRIVATE nautilus-specialization) # the assumption pass
        target_include_directories(nautilus-pass-scaling PRIVATE
                $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/plugins/specialization/src>)
        target_compile_definitions(nautilus-pass-scaling PRIVATE NAUTILUS_SPECIALIZATION_PLUGIN)
    endif ()

    # The latency corpus (docs/plans/nautilus-0.4/10-observability.md). A plain executable that replaces the global
    # operator new to count allocations; it uses only the public engine API.
    add_executable(nautilus-latency-corpus latency-corpus/LatencyCorpus.cpp)
    target_link_libraries(nautilus-latency-corpus PRIVATE nautilus)
    if (ENABLE_SIMD_PLUGIN)
        target_link_libraries(nautilus-latency-corpus PRIVATE nautilus-simd) # the extension-operation case
    endif ()
    # the op-count gate of M3 (03 §6): NIR instruction counts against the recorded 0.3 operation counts
    add_test(NAME latency-corpus-opcounts
            COMMAND ${CMAKE_COMMAND} -DCORPUS=$<TARGET_FILE:nautilus-latency-corpus> -DBACKEND=tbc
            -DREPORT=${PROJECT_SOURCE_DIR}/tools/latency/opcount-report.py
            -DBASELINE=${CMAKE_CURRENT_SOURCE_DIR}/../baselines/0.3/corpus.jsonl
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/opcounts.jsonl
            -P ${PROJECT_SOURCE_DIR}/tools/latency/opcount-gate.cmake)
    # the same, as a target that prints the table: cmake --build <dir> --target opcounts
    add_custom_target(opcounts
            COMMAND ${CMAKE_COMMAND} -DCORPUS=$<TARGET_FILE:nautilus-latency-corpus> -DBACKEND=tbc
            -DREPORT=${PROJECT_SOURCE_DIR}/tools/latency/opcount-report.py
            -DBASELINE=${CMAKE_CURRENT_SOURCE_DIR}/../baselines/0.3/corpus.jsonl
            -DOUT=${CMAKE_CURRENT_BINARY_DIR}/opcounts.jsonl
            -P ${PROJECT_SOURCE_DIR}/tools/latency/opcount-gate.cmake
            DEPENDS nautilus-latency-corpus USES_TERMINAL)

    # kernels whose loops run long enough for the quality of the generated code to show (tools/asm-diff)
    add_executable(nautilus-asm-kernels ${PROJECT_SOURCE_DIR}/tools/asm-diff/kernels.cpp)
    target_link_libraries(nautilus-asm-kernels PRIVATE nautilus)
endif ()
