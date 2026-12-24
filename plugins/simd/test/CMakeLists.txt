include(CTest)
include(Catch)

add_executable(nautilus-simd-tests
        VectorExecutionTest.cpp
        VectorEquivalenceTest.cpp
        VectorValueTest.cpp
        VectorizeBackendTest.cpp
        VectorOpsBackendTest.cpp
        VectorizeEngineTest.cpp
)

nautilus_inline(nautilus-simd-tests)

target_link_libraries(nautilus-simd-tests PUBLIC nautilus-simd Catch2::Catch2WithMain nautilus-sanitizer-suppressions)
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-simd-tests PRIVATE spdlog::spdlog)
endif ()

target_include_directories(nautilus-simd-tests PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
        $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/test/common>
        $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/src>
        $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/plugins/simd/src>)

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
if (ENABLE_TRACING)
    # the C API of the plugin
    target_sources(nautilus-simd-tests PRIVATE CApiHeader.c CApiTest.cpp)
    set_source_files_properties(CApiHeader.c PROPERTIES
            LANGUAGE C
            COMPILE_OPTIONS "-std=c11;-Wall;-Wextra;-Wpedantic;-Werror")
    target_include_directories(nautilus-simd-tests PRIVATE ${PROJECT_SOURCE_DIR}/nautilus/test/c-api-tests)
endif ()

catch_discover_tests(nautilus-simd-tests EXTRA_ARGS --allow-running-no-tests)

# prints how much faster the vectorized loops are; not a test
if (ENABLE_TRACING)
    add_executable(nautilus-simd-speed VectorSpeed.cpp)
    target_link_libraries(nautilus-simd-speed PRIVATE nautilus-simd)
    target_include_directories(nautilus-simd-speed PRIVATE $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/src>)
endif ()

# the operations and the vectorizer on NIR, against the reference evaluator: no engine and no backend
add_executable(nautilus-simd-nir-tests
        VectorizeTest.cpp
        VectorOpsTest.cpp
)
target_link_libraries(nautilus-simd-nir-tests PRIVATE nautilus-simd-nir Catch2::Catch2WithMain)
target_include_directories(nautilus-simd-nir-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
catch_discover_tests(nautilus-simd-nir-tests EXTRA_ARGS --allow-running-no-tests)

# modules with vector operations: their text form, and what they compute on every backend
file(GLOB SIMD_TEXT_TESTS CONFIGURE_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/data/nir-text/*.nir)
foreach (file ${SIMD_TEXT_TESTS})
    get_filename_component(name ${file} NAME_WE)
    add_test(NAME nir-text-${name}
            COMMAND ${CMAKE_COMMAND} -DOPT=$<TARGET_FILE:nautilus-nir-opt> -DINPUT=${file}
            -P ${nautilus_SOURCE_DIR}/nautilus/test/nir-tests/check_roundtrip.cmake)
endforeach ()
if (ENABLE_TBC_BACKEND)
    nautilus_nir_run_tests(${CMAKE_CURRENT_SOURCE_DIR}/data/nir-run)
endif ()

# LLVM IR comparison tests for SIMD vector operations
if (ENABLE_MLIR_BACKEND AND ENABLE_LLVM_IR_TEST)
    add_executable(nautilus-simd-llvm-ir-test
            VectorLLVMIRTest.cpp
    )

    nautilus_inline(nautilus-simd-llvm-ir-test)

    target_link_libraries(nautilus-simd-llvm-ir-test
            PRIVATE
            nautilus-simd
            Catch2::Catch2WithMain
            nautilus-sanitizer-suppressions
    )
    if (ENABLE_LOGGING)
        target_link_libraries(nautilus-simd-llvm-ir-test PRIVATE spdlog::spdlog)
    endif ()

    # Access to LLVMIRTestUtil.hpp from the main test suite
    target_include_directories(nautilus-simd-llvm-ir-test PRIVATE
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
            $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/test/llvm-ir-test>
            $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/plugins/simd/src>
    )

    catch_discover_tests(nautilus-simd-llvm-ir-test
            TEST_PREFIX "simd-llvm-ir:"
            EXTRA_ARGS --allow-running-no-tests
            PROPERTIES LABELS "llvm;ir;simd"
    )
endif ()
