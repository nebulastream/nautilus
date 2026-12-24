# nautilus-gpu-benchmark: the benchmarks of gpu-validate.py, against the hand-written kernels beside this file
# (docs/plans/nautilus-0.4/17-gpu.md §4.8, §5.3). Part of a build with the GPU plugin, so that the dry run is tested on
# every platform.
add_executable(nautilus-gpu-benchmark main.cpp DirectDispatch.cpp)
set_target_properties(nautilus-gpu-benchmark PROPERTIES ENABLE_EXPORTS ON)
target_link_libraries(nautilus-gpu-benchmark PRIVATE nautilus-gpu)
target_include_directories(nautilus-gpu-benchmark PRIVATE
        ${PROJECT_SOURCE_DIR}/plugins/gpu/src
        ${PROJECT_SOURCE_DIR}/plugins/gpu/test
        ${PROJECT_SOURCE_DIR}/nautilus/src)
target_compile_definitions(nautilus-gpu-benchmark PRIVATE GPU_VALIDATE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
if (APPLE AND ENABLE_METAL_BACKEND)
    target_sources(nautilus-gpu-benchmark PRIVATE DirectDispatchMetal.mm)
    set_source_files_properties(DirectDispatchMetal.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(nautilus-gpu-benchmark PRIVATE "-framework Foundation" "-framework Metal")
endif ()

# as nautilus-gpu-source-tests: without a GPU, the sources are compiled by the host's Clang
set(dryRunDevices cpu emulator)
if (ENABLE_CUDA_BACKEND AND ENABLE_METAL_BACKEND AND CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    target_compile_definitions(nautilus-gpu-benchmark PRIVATE
            NAUTILUS_GPU_TEST_CXX="${CMAKE_CXX_COMPILER}"
            NAUTILUS_GPU_TEST_SHIM="${PROJECT_SOURCE_DIR}/plugins/gpu/test/shim")
    list(APPEND dryRunDevices cuda metal)
endif ()

if (ENABLE_TESTS)
    find_package(Python3 COMPONENTS Interpreter)
    if (Python3_FOUND)
        foreach (device ${dryRunDevices})
            add_test(NAME gpu-validate-dry-run-${device}
                    COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gpu-validate.py --dry-run
                    --device ${device} --build-dir ${PROJECT_BINARY_DIR} --only benchmark
                    --output ${CMAKE_CURRENT_BINARY_DIR}/dry-run-${device})
        endforeach ()
        add_test(NAME gpu-validate-report
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/test_report.py)
    endif ()
endif ()
