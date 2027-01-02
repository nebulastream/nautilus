# Node.js runs the generated modules. It is not a dependency of the build: without it the tests that need it are left
# out, and a version that lacks a feature of WebAssembly 3.0 skips them (status 77).
find_program(NAUTILUS_WASM_NODE_EXECUTABLE NAMES node nodejs DOC "Node.js, which runs the tests of the WebAssembly plugin")

nautilus_add_test(nautilus-wasm-tests LIBRARIES nautilus-wasm
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src ${nautilus_SOURCE_DIR}/nautilus/src
        SOURCES WasmTest.cpp IfConversionTest.cpp LoopFunctionsTest.cpp
        EXPLICIT IfConversionTest.cpp LoopFunctionsTest.cpp)
add_dependencies(nautilus-wasm-tests nautilus-nir-run)
target_compile_definitions(nautilus-wasm-tests PRIVATE
        NAUTILUS_NIR_RUN="$<TARGET_FILE:nautilus-nir-run>"
        NAUTILUS_NIR_RUN_DIRECTORY="${nautilus_SOURCE_DIR}/nautilus/test/data/nir-run"
        NAUTILUS_WASM_NIR_RUN_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}/data/nir-run")
if (ENABLE_TBC_BACKEND)
    nautilus_nir_run_tests(${CMAKE_CURRENT_SOURCE_DIR}/data/nir-run)
endif ()
set(WASM_TEST_TARGETS nautilus-wasm-tests)

# static initializers register the operations of a plugin: only this binary links others, so that the tests above show
# that the plugin works without them
if (TARGET nautilus-std AND TARGET nautilus-simd AND TARGET nautilus-builtin)
    nautilus_add_test(nautilus-wasm-plugin-tests
            LIBRARIES nautilus-wasm nautilus-std nautilus-simd nautilus-builtin
            INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src ${nautilus_SOURCE_DIR}/nautilus/src
            SOURCES WasmPluginsTest.cpp WasmIntrinsicsTest.cpp)
    list(APPEND WASM_TEST_TARGETS nautilus-wasm-plugin-tests)
endif ()

if (NAUTILUS_WASM_NODE_EXECUTABLE)
    foreach (target ${WASM_TEST_TARGETS})
        target_compile_definitions(${target} PRIVATE
                NAUTILUS_WASM_NODE="${NAUTILUS_WASM_NODE_EXECUTABLE}"
                NAUTILUS_WASM_TEST_DIRECTORY="${CMAKE_CURRENT_SOURCE_DIR}")
    endforeach ()

    # the `; run` directives that nautilus-nir-run checks on the native backends, and those of this plugin
    file(GLOB WASM_NIR_TESTS CONFIGURE_DEPENDS
            ${nautilus_SOURCE_DIR}/nautilus/test/data/nir-run/*.nir ${CMAKE_CURRENT_SOURCE_DIR}/data/*.nir
            ${CMAKE_CURRENT_SOURCE_DIR}/data/nir-run/*.nir)
    if (ENABLE_SIMD_PLUGIN)
        file(GLOB WASM_VECTOR_TESTS CONFIGURE_DEPENDS ${nautilus_SOURCE_DIR}/plugins/simd/test/data/nir-run/*.nir)
        list(APPEND WASM_NIR_TESTS ${WASM_VECTOR_TESTS})
    endif ()
    foreach (file ${WASM_NIR_TESTS})
        get_filename_component(name ${file} NAME_WE)
        if (file MATCHES "^${CMAKE_CURRENT_SOURCE_DIR}/")
            set(name plugin-${name})
        elseif (file MATCHES "/plugins/simd/")
            set(name simd-${name})
        endif ()
        foreach (mode "" memory64 import-memory "memory64;import-memory")
            string(REPLACE ";" "-" suffix "${mode}")
            list(TRANSFORM mode PREPEND "--" OUTPUT_VARIABLE flags)
            set(test nir-run-wasm-${name})
            if (suffix)
                set(test nir-run-wasm-${suffix}-${name})
            endif ()
            add_test(NAME ${test}
                    COMMAND ${NAUTILUS_WASM_NODE_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/run-nir.mjs
                    $<TARGET_FILE:nautilus-nir-wasm> ${flags} ${file})
            set_tests_properties(${test} PROPERTIES SKIP_RETURN_CODE 77)
        endforeach ()
    endforeach ()

    add_test(NAME wasm-javascript-library
            COMMAND ${NAUTILUS_WASM_NODE_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/library/library.test.mjs
            $<TARGET_FILE:nautilus-nir-wasm>)
    set_tests_properties(wasm-javascript-library PROPERTIES SKIP_RETURN_CODE 77)
else ()
    message(STATUS "Node.js not found: the tests that run WebAssembly modules are left out")
endif ()
