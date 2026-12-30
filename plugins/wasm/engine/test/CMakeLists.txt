# The tests of the core that run in WebAssembly (nautilus/test/CMakeLists.txt) read reference files and .nir programs
# of the machine, and report by the exit code of main().
foreach (target nautilus-c-api-tests nautilus-nir-run)
    target_link_libraries(${target} PRIVATE nautilus-wasm-backend)
    target_link_options(${target} PRIVATE -sNODERAWFS=1 -sEXIT_RUNTIME=1)
endforeach ()

add_executable(nautilus-engine-tests TracingTest.cpp WasmBackendTest.cpp)
target_include_directories(nautilus-engine-tests PRIVATE ${nautilus_SOURCE_DIR}/nautilus/src)
target_link_libraries(nautilus-engine-tests PRIVATE nautilus nautilus-wasm-backend Catch2::Catch2WithMain)
target_link_options(nautilus-engine-tests PRIVATE -sNODERAWFS=1 -sEXIT_RUNTIME=1)
include(Catch)
catch_discover_tests(nautilus-engine-tests)

# the package, as a JavaScript program uses it
foreach (backend wasm tbc)
    add_test(NAME nautilus-engine-js-tests-${backend}
            COMMAND ${CMAKE_COMMAND} -E env NAUTILUS_ENGINE_PACKAGE=$<TARGET_FILE_DIR:nautilus-engine>
            NAUTILUS_BACKEND=${backend}
            ${CMAKE_CROSSCOMPILING_EMULATOR} --expose-gc --test ${CMAKE_CURRENT_SOURCE_DIR}/api.test.mjs)
endforeach ()
