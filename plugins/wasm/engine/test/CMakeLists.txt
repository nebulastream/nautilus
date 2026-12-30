# The tests of the core that run in WebAssembly (nautilus/test/CMakeLists.txt) read reference files and .nir programs
# of the machine, and report by the exit code of main().
foreach (target nautilus-c-api-tests nautilus-nir-run)
    target_link_libraries(${target} PRIVATE nautilus-wasm-backend)
    target_link_options(${target} PRIVATE -sNODERAWFS=1 -sEXIT_RUNTIME=1)
endforeach ()

# A program has a 64-bit memory, or a 32-bit one as the package. The tests of the C API run in a 32-bit memory, the .nir
# programs in both.
set(NAUTILUS_MEMORY32 -sMEMORY64=2 -Wno-deprecated)
target_link_options(nautilus-c-api-tests PRIVATE ${NAUTILUS_MEMORY32})
add_executable(nautilus-nir-run-memory32 ${nautilus_SOURCE_DIR}/tools/nir-run/main.cpp)
target_link_libraries(nautilus-nir-run-memory32 PRIVATE nautilus nautilus-wasm-backend)
target_link_options(nautilus-nir-run-memory32 PRIVATE -sNODERAWFS=1 -sEXIT_RUNTIME=1 ${NAUTILUS_MEMORY32})
file(GLOB NAUTILUS_NIR_RUN_FILES CONFIGURE_DEPENDS ${nautilus_SOURCE_DIR}/nautilus/test/data/nir-run/*.nir)
foreach (file ${NAUTILUS_NIR_RUN_FILES})
    get_filename_component(name ${file} NAME_WE)
    add_test(NAME nir-run-wasm-memory32-${name} COMMAND nautilus-nir-run-memory32 --backend=wasm ${file})
endforeach ()

add_executable(nautilus-engine-tests TracingTest.cpp WasmBackendTest.cpp)
target_include_directories(nautilus-engine-tests PRIVATE ${nautilus_SOURCE_DIR}/nautilus/src)
target_link_libraries(nautilus-engine-tests PRIVATE nautilus nautilus-wasm-backend Catch2::Catch2WithMain)
target_link_options(nautilus-engine-tests PRIVATE -sNODERAWFS=1 -sEXIT_RUNTIME=1)
include(Catch)
catch_discover_tests(nautilus-engine-tests)

# the package, as a JavaScript program uses it
add_test(NAME nautilus-engine-js-tests
        COMMAND ${CMAKE_COMMAND} -E env NAUTILUS_ENGINE_PACKAGE=$<TARGET_FILE_DIR:nautilus-engine>
        ${CMAKE_CROSSCOMPILING_EMULATOR} --expose-gc --test ${CMAKE_CURRENT_SOURCE_DIR}/api.test.mjs)
