# The tests of the core that run in WebAssembly (nautilus/test/CMakeLists.txt) read reference files and .nir programs
# of the machine, and report by the exit code of main().
foreach (target nautilus-c-api-tests nautilus-nir-run)
    target_link_options(${target} PRIVATE -sNODERAWFS=1 -sEXIT_RUNTIME=1)
endforeach ()

add_executable(nautilus-wasm-tests TracingTest.cpp)
target_link_libraries(nautilus-wasm-tests PRIVATE nautilus Catch2::Catch2WithMain)
target_link_options(nautilus-wasm-tests PRIVATE -sNODERAWFS=1 -sEXIT_RUNTIME=1)
include(Catch)
catch_discover_tests(nautilus-wasm-tests)

# the package, as a JavaScript program uses it
add_test(NAME nautilus-wasm-js-tests
        COMMAND ${CMAKE_COMMAND} -E env NAUTILUS_WASM_PACKAGE=$<TARGET_FILE_DIR:nautilus-wasm>
        ${CMAKE_CROSSCOMPILING_EMULATOR} --expose-gc --test ${CMAKE_CURRENT_SOURCE_DIR}/api.test.mjs)
