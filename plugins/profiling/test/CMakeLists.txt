include(CTest)
include(Catch)

set(PROFILING_TEST_SOURCES
        CounterTest.cpp
        MeasurementTest.cpp
        SampleReportTest.cpp
)

# The sampler needs a JIT backend to have something to symbolize: `mlir` and
# `asmjit` publish the symbols of their code (D14); without either nothing does
# and the test would have nothing to assert. Its pure-formatting half
# (SampleReportTest) builds either way.
if (NAUTILUS_PROFILING_SUPPORTED AND (ENABLE_MLIR_BACKEND OR ENABLE_ASMJIT_BACKEND))
    list(APPEND PROFILING_TEST_SOURCES SamplerTest.cpp)
endif ()

add_executable(nautilus-profiling-tests ${PROFILING_TEST_SOURCES})

target_link_libraries(nautilus-profiling-tests PUBLIC nautilus-profiling Catch2::Catch2WithMain nautilus-sanitizer-suppressions)
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-profiling-tests PRIVATE spdlog::spdlog)
endif ()

target_include_directories(nautilus-profiling-tests PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/test/common>)

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
if (ENABLE_TRACING)
    # the C API of the plugin
    target_sources(nautilus-profiling-tests PRIVATE CApiHeader.c CApiTest.cpp)
    set_source_files_properties(CApiHeader.c PROPERTIES
            LANGUAGE C
            COMPILE_OPTIONS "-std=c11;-Wall;-Wextra;-Wpedantic;-Werror")
    target_include_directories(nautilus-profiling-tests PRIVATE ${PROJECT_SOURCE_DIR}/nautilus/test/c-api-tests)
endif ()

catch_discover_tests(nautilus-profiling-tests
        TEST_PREFIX "profiling:"
        EXTRA_ARGS --allow-running-no-tests
        PROPERTIES LABELS "profiling")
