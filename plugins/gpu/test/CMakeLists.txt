enable_testing()
include(CTest)
include(Catch)

set(GPU_TEST_DATA_FOLDER "${CMAKE_CURRENT_SOURCE_DIR}/data/")

# GPU execution tests (interpreter + compiler backends)
add_executable(nautilus-gpu-execution-tests
        GPUExecutionTest.cpp
        GPULaunchTest.cpp
)
nautilus_inline(nautilus-gpu-execution-tests)
target_link_libraries(nautilus-gpu-execution-tests PUBLIC nautilus-gpu nautilus-std Catch2::Catch2WithMain)
target_include_directories(nautilus-gpu-execution-tests PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/common>)
# Only enable Metal GPU execution tests on Apple (requires Metal device + toolchain at runtime)
if (ENABLE_METAL_BACKEND AND APPLE)
    target_compile_definitions(nautilus-gpu-execution-tests PRIVATE ENABLE_METAL_EXECUTION)
endif ()
if (ENABLE_TRACING)
    # the C API of the plugin
    target_sources(nautilus-gpu-execution-tests PRIVATE CApiHeader.c CApiTest.cpp)
    set_source_files_properties(CApiHeader.c PROPERTIES
            LANGUAGE C
            COMPILE_OPTIONS "-std=c11;-Wall;-Wextra;-Wpedantic;-Werror")
    target_include_directories(nautilus-gpu-execution-tests PRIVATE ${PROJECT_SOURCE_DIR}/nautilus/test/c-api-tests)
endif ()

catch_discover_tests(nautilus-gpu-execution-tests EXTRA_ARGS --allow-running-no-tests)

# The generated CUDA and Metal sources, compiled by the host's Clang (its address spaces stand in for those of MSL) and
# run on the emulator. The compiled kernels call back into the executable.
if (ENABLE_TRACING AND ENABLE_CUDA_BACKEND AND ENABLE_METAL_BACKEND AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_executable(nautilus-gpu-source-tests
            GPUSourceTest.cpp
    )
    set_target_properties(nautilus-gpu-source-tests PROPERTIES ENABLE_EXPORTS ON)
    target_link_libraries(nautilus-gpu-source-tests PUBLIC nautilus-gpu nautilus-std Catch2::Catch2WithMain)
    target_include_directories(nautilus-gpu-source-tests PRIVATE
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/common>
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../src>
            $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/nautilus/src>)
    target_compile_definitions(nautilus-gpu-source-tests PRIVATE
            NAUTILUS_GPU_TEST_CXX="${CMAKE_CXX_COMPILER}"
            NAUTILUS_GPU_TEST_SHIM="${CMAKE_CURRENT_SOURCE_DIR}/shim")
    catch_discover_tests(nautilus-gpu-source-tests EXTRA_ARGS --allow-running-no-tests)
endif ()

# The dumps depend on the source locations and the evaluation order of Clang.
if (ENABLE_TRACING AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    add_executable(nautilus-gpu-tracing-tests GPUTracingTest.cpp)
    add_executable(nautilus-gpu-codegen-tests GPUCodegenTest.cpp)
    foreach (name tracing codegen)
        nautilus_inline(nautilus-gpu-${name}-tests)
        target_link_libraries(nautilus-gpu-${name}-tests PUBLIC nautilus-gpu nautilus-std Catch2::Catch2WithMain)
        target_include_directories(nautilus-gpu-${name}-tests PRIVATE
                $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/common>
                $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../src>
                $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/nautilus/test>
                $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/nautilus/src>)
        target_compile_definitions(nautilus-gpu-${name}-tests PRIVATE GPU_TEST_DATA_FOLDER="${GPU_TEST_DATA_FOLDER}")
        catch_discover_tests(nautilus-gpu-${name}-tests EXTRA_ARGS --allow-running-no-tests)
    endforeach ()
endif ()
