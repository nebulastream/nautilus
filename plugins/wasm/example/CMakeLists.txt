# The example of docs/wasm.md: a query as a WebAssembly module, and the pages that call it. The target puts all of it,
# with the JavaScript library, into this directory of the build, from where Node.js or a web server can serve it.
add_executable(nautilus-wasm-query query.cpp)
target_link_libraries(nautilus-wasm-query PRIVATE nautilus-wasm)

set(WASM_LIBRARY_FILES package.json index.js index.d.ts intrinsics.js memory.js)
list(TRANSFORM WASM_LIBRARY_FILES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/../js/)
set(WASM_EXAMPLE_FILES index.html query.mjs sales.js)
list(TRANSFORM WASM_EXAMPLE_FILES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/)

add_custom_command(OUTPUT ${CMAKE_CURRENT_BINARY_DIR}/query.wasm
        COMMAND nautilus-wasm-query query.wasm
        COMMAND ${CMAKE_COMMAND} -E make_directory nautilus-wasm
        COMMAND ${CMAKE_COMMAND} -E copy ${WASM_LIBRARY_FILES} nautilus-wasm
        COMMAND ${CMAKE_COMMAND} -E copy ${WASM_EXAMPLE_FILES} .
        DEPENDS nautilus-wasm-query ${WASM_LIBRARY_FILES} ${WASM_EXAMPLE_FILES}
        WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}
        COMMENT "Writing the WebAssembly example"
        VERBATIM)
add_custom_target(nautilus-wasm-example ALL DEPENDS ${CMAKE_CURRENT_BINARY_DIR}/query.wasm)

if (ENABLE_TESTS)
    find_program(NAUTILUS_WASM_NODE_EXECUTABLE NAMES node nodejs
            DOC "Node.js, which runs the tests of the WebAssembly plugin")
    if (NAUTILUS_WASM_NODE_EXECUTABLE)
        add_test(NAME wasm-example COMMAND ${NAUTILUS_WASM_NODE_EXECUTABLE} ${CMAKE_CURRENT_BINARY_DIR}/query.mjs)
    endif ()
endif ()
