# The programs are plain C on purpose: they prove that the headers are usable from C.
set(NAUTILUS_C_API_STRICT_C_OPTIONS -std=c11 -Wall -Wextra -Wpedantic -Werror)
set_source_files_properties(CApiPrograms.c CIrPrograms.c SharedLibraryTest.c PROPERTIES
        LANGUAGE C
        COMPILE_OPTIONS "${NAUTILUS_C_API_STRICT_C_OPTIONS}")

nautilus_add_test(nautilus-c-api-tests SOURCES CApiPrograms.c CIrPrograms.c BuilderCApiTest.cpp EngineCApiTest.cpp
        ImageCApiTest.cpp IrCApiTest.cpp NativeCApiTest.cpp)

if (ENABLE_MLIR_BACKEND)
    # a type of a plugin with its lowering
    find_package(MLIR REQUIRED CONFIG)
    target_sources(nautilus-c-api-tests PRIVATE PairLowering.cpp)
    target_include_directories(nautilus-c-api-tests SYSTEM PRIVATE ${MLIR_INCLUDE_DIRS})
endif ()

if (EMSCRIPTEN)
    target_sources(nautilus-c-api-tests PRIVATE WasmTest.cpp)
endif ()

if (ENABLE_C_API_SHARED_LIBRARY AND EMSCRIPTEN)
    # the module that a JavaScript program loads
    add_test(NAME nautilus-c-api-wasm-module-test
            COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR} ${CMAKE_CURRENT_SOURCE_DIR}/WasmModuleTest.mjs $<TARGET_FILE:nautilus-c>)
elseif (ENABLE_C_API_SHARED_LIBRARY)
    add_executable(nautilus-c-api-shared-library-test SharedLibraryTest.c CApiPrograms.c CIrPrograms.c)
    target_include_directories(nautilus-c-api-shared-library-test PRIVATE ${PROJECT_SOURCE_DIR}/nautilus/include)
    target_link_libraries(nautilus-c-api-shared-library-test PRIVATE nautilus-c)
    add_test(NAME nautilus-c-api-shared-library-test COMMAND nautilus-c-api-shared-library-test)

    if (UNIX AND NOT APPLE)
        # the library exports the C API and nothing else
        add_test(NAME nautilus-c-api-shared-library-exports
                COMMAND sh -c "! nm -D --defined-only \"$1\" | awk '{print $3}' | grep -v -e '^nautilus_' -e '^_init$' -e '^_fini$' | grep ."
                _ $<TARGET_FILE:nautilus-c>)
    endif ()

    if (ENABLE_C_API_RUST_TEST)
        find_program(NAUTILUS_CARGO cargo REQUIRED)
        add_test(NAME nautilus-c-api-rust-bindings
                COMMAND ${CMAKE_COMMAND} -E env
                NAUTILUS_INCLUDE_DIR=${PROJECT_SOURCE_DIR}/nautilus/include
                NAUTILUS_C_LIBRARY_DIR=$<TARGET_FILE_DIR:nautilus-c>
                ${NAUTILUS_CARGO} run --locked
                --manifest-path ${CMAKE_CURRENT_SOURCE_DIR}/rust/Cargo.toml
                --target-dir ${CMAKE_CURRENT_BINARY_DIR}/rust)
    endif ()
endif ()
