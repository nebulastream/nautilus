# Every test program reads files of the machine and reports by the exit code of main(). It has a 64-bit memory, or a
# 32-bit one as the package.
set(NAUTILUS_TEST_LINK_OPTIONS -sNODERAWFS=1 -sEXIT_RUNTIME=1)
set(NAUTILUS_MEMORY32 -sMEMORY64=2 -Wno-deprecated)

# the tests of the C API, without the two that need threads and a traced C++ function
set(C_API_TESTS ${nautilus_SOURCE_DIR}/plugins/c-api/test)
nautilus_add_test(nautilus-c-api-tests LIBRARIES nautilus-c-api nautilus-wasm-backend INCLUDES ${C_API_TESTS}
        TEST_SPEC "~\"*on several threads\"~\"*that the C++ API saved*\""
        SOURCES ${C_API_TESTS}/CApiPrograms.c ${C_API_TESTS}/CIrPrograms.c ${C_API_TESTS}/BuilderCApiTest.cpp
        ${C_API_TESTS}/EngineCApiTest.cpp ${C_API_TESTS}/ImageCApiTest.cpp ${C_API_TESTS}/IrCApiTest.cpp
        ${C_API_TESTS}/NativeCApiTest.cpp)
target_link_options(nautilus-c-api-tests PRIVATE ${NAUTILUS_TEST_LINK_OPTIONS} ${NAUTILUS_MEMORY32})

# the .nir programs of the core and of the plugins
add_subdirectory(${nautilus_SOURCE_DIR}/tools/nir-run ${CMAKE_CURRENT_BINARY_DIR}/nir-run)
target_link_libraries(nautilus-nir-run PRIVATE nautilus-wasm-backend)
target_link_options(nautilus-nir-run PRIVATE ${NAUTILUS_TEST_LINK_OPTIONS})
add_executable(nautilus-nir-run-memory32 ${nautilus_SOURCE_DIR}/tools/nir-run/main.cpp)
target_link_libraries(nautilus-nir-run-memory32 PRIVATE nautilus nautilus-wasm-backend)
target_link_options(nautilus-nir-run-memory32 PRIVATE ${NAUTILUS_TEST_LINK_OPTIONS} ${NAUTILUS_MEMORY32})
set(NAUTILUS_OPTIONAL_PASSES --option=ir.inline=true --option=ir.enableLICM=true
        --option=ir.enableStrengthReduction=true)
if (ENABLE_SIMD_PLUGIN)
    list(APPEND NAUTILUS_OPTIONAL_PASSES --option=simd.vectorize=true)
endif ()
function(nautilus_wasm_nir_tests directory prefix)
    file(GLOB files CONFIGURE_DEPENDS ${directory}/*.nir)
    foreach (file ${files})
        get_filename_component(name ${file} NAME_WE)
        add_test(NAME nir-run-wasm-${prefix}${name} COMMAND nautilus-nir-run --backend=wasm ${file})
        add_test(NAME nir-run-wasm-memory32-${prefix}${name} COMMAND nautilus-nir-run-memory32 --backend=wasm ${file})
        add_test(NAME nir-run-wasm-optional-${prefix}${name}
                COMMAND nautilus-nir-run --backend=wasm ${NAUTILUS_OPTIONAL_PASSES} ${file})
    endforeach ()
endfunction()
nautilus_wasm_nir_tests(${nautilus_SOURCE_DIR}/nautilus/test/data/nir-run "")
nautilus_wasm_nir_tests(${CMAKE_CURRENT_SOURCE_DIR}/../../test/data/nir-run "")

if (ENABLE_SIMD_PLUGIN)
    nautilus_wasm_nir_tests(${nautilus_SOURCE_DIR}/plugins/simd/test/data/nir-run simd-)

    # every vector operation, and what the vectorizer makes of loops, against the evaluator
    foreach (memory 32 64)
        set(target nautilus-simd-wasm-tests-memory${memory})
        nautilus_add_test(${target} LIBRARIES nautilus-simd nautilus-wasm-backend
                TEST_PREFIX "memory${memory}: "
                INCLUDES ${nautilus_SOURCE_DIR}/plugins/simd/test ${nautilus_SOURCE_DIR}/plugins/simd/src
                SOURCES ${nautilus_SOURCE_DIR}/plugins/simd/test/VectorOpsBackendTest.cpp
                ${nautilus_SOURCE_DIR}/plugins/simd/test/VectorizeBackendTest.cpp)
        target_link_options(${target} PRIVATE ${NAUTILUS_TEST_LINK_OPTIONS})
    endforeach ()
    target_link_options(nautilus-simd-wasm-tests-memory32 PRIVATE ${NAUTILUS_MEMORY32})
endif ()

add_executable(nautilus-engine-tests TracingTest.cpp WasmBackendTest.cpp)
target_include_directories(nautilus-engine-tests PRIVATE ${nautilus_SOURCE_DIR}/nautilus/src)
target_link_libraries(nautilus-engine-tests PRIVATE nautilus nautilus-wasm-backend Catch2::Catch2WithMain)
target_link_options(nautilus-engine-tests PRIVATE ${NAUTILUS_TEST_LINK_OPTIONS})
include(Catch)
catch_discover_tests(nautilus-engine-tests)

# the package, as a JavaScript program uses it
add_test(NAME nautilus-engine-js-tests
        COMMAND ${CMAKE_COMMAND} -E env NAUTILUS_ENGINE_PACKAGE=$<TARGET_FILE_DIR:nautilus-engine>
        ${CMAKE_CROSSCOMPILING_EMULATOR} --expose-gc --test ${CMAKE_CURRENT_SOURCE_DIR}/api.test.mjs)
