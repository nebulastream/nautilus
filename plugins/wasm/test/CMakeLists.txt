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

# the module that a JavaScript program loads
add_test(NAME nautilus-wasm-module-test
        COMMAND ${CMAKE_CROSSCOMPILING_EMULATOR} ${CMAKE_CURRENT_SOURCE_DIR}/ModuleTest.mjs $<TARGET_FILE:nautilus-wasm>)
