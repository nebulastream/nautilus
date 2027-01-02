nautilus_add_test(nautilus-simd-tests INLINE C_API LIBRARIES nautilus-simd
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src
        SOURCES
        VectorEquivalenceTest.cpp
        VectorExecutionTest.cpp
        VectorOpsBackendTest.cpp
        VectorValueTest.cpp
        VectorizeBackendTest.cpp
        VectorizeEngineTest.cpp
        EXPLICIT
        VectorOpsBackendTest.cpp
        VectorizeBackendTest.cpp
)
if (ENABLE_MLIR_BACKEND AND ENABLE_LLVM_IR_TEST)
    nautilus_add_test(nautilus-simd-llvm-ir-test INLINE LIBRARIES nautilus-simd SOURCES VectorLLVMIRTest.cpp)
endif ()

# prints how much faster the vectorized loops are; not a test
if (ENABLE_TRACING AND ENABLE_IMPLICIT_TRACING)
    add_executable(nautilus-simd-speed VectorSpeed.cpp)
    target_link_libraries(nautilus-simd-speed PRIVATE nautilus-simd)
    target_include_directories(nautilus-simd-speed PRIVATE $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/src>)
endif ()

# the operations and the vectorizer on NIR, against the reference evaluator: no engine and no backend
nautilus_add_test(nautilus-simd-nir-tests LIBRARIES nautilus-simd-nir SOURCES
        VectorOpsTest.cpp
        VectorizeTest.cpp
)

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
