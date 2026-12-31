# The Rust API (docs/rust-api.md). Cargo builds it; CMake builds the library that it calls and runs the tests.
if (NOT ENABLE_C_API_SHARED_LIBRARY)
    message(FATAL_ERROR "ENABLE_RUST_PLUGIN needs ENABLE_C_API_SHARED_LIBRARY")
endif ()
find_program(NAUTILUS_CARGO cargo REQUIRED)

# The features that the library can serve.
set(NAUTILUS_RUST_FEATURES macros)
foreach (plugin std builtin simd specialization gpu profiling cache aot)
    if (plugin IN_LIST NAUTILUS_C_API_PLUGIN_NAMES)
        list(APPEND NAUTILUS_RUST_FEATURES ${plugin})
    endif ()
endforeach ()
list(LENGTH NAUTILUS_RUST_FEATURES count)
if (count EQUAL 9)
    # with all of them, the examples of the guide are tests as well
    list(APPEND NAUTILUS_RUST_FEATURES plugins)
endif ()
list(JOIN NAUTILUS_RUST_FEATURES "," NAUTILUS_RUST_FEATURES)

if (ENABLE_TESTS)
    add_test(NAME nautilus-rust-tests
            COMMAND ${CMAKE_COMMAND} -E env
            NAUTILUS_C_LIBRARY_DIR=$<TARGET_FILE_DIR:nautilus-c>
            ${NAUTILUS_CARGO} test --locked --workspace --features ${NAUTILUS_RUST_FEATURES}
            --manifest-path ${CMAKE_CURRENT_SOURCE_DIR}/Cargo.toml
            --target-dir ${CMAKE_CURRENT_BINARY_DIR}/target)
endif ()
