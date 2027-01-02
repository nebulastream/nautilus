# nautilus-wasm: WebAssembly modules from compiled modules (docs/wasm.md).
include(GNUInstallDirs)

add_library(nautilus-wasm)
target_sources(nautilus-wasm PRIVATE
        src/IfConversion.cpp
        src/LoopFunctions.cpp
        src/VectorWriter.cpp
        src/WasmLowering.cpp
        src/wasm.cpp)

target_include_directories(nautilus-wasm PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/>)
# the plugin reads the NIR of a compiled module, with the code that writes its image
target_include_directories(nautilus-wasm PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/src>)

target_link_libraries(nautilus-wasm PUBLIC nautilus)

if (ENABLE_SIMD_PLUGIN)
    # the vector operations are instructions on `v128`
    target_link_libraries(nautilus-wasm PRIVATE nautilus-simd-nir)
    target_compile_definitions(nautilus-wasm PRIVATE NAUTILUS_WASM_VECTORS)
endif ()

add_library(${PROJECT_NAME}::nautilus-wasm ALIAS nautilus-wasm)

if (EMSCRIPTEN)
    # plugins/wasm/engine uses the lowering in the program itself; the tool, its tests and the example are for a machine
    return()
endif ()

# nautilus-nir-wasm: NIR text or an image to a WebAssembly binary
add_executable(nautilus-nir-wasm tools/nir-wasm.cpp)
target_include_directories(nautilus-nir-wasm PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
        ${nautilus_SOURCE_DIR}/nautilus/src)
target_link_libraries(nautilus-nir-wasm PRIVATE nautilus-wasm)
if (ENABLE_SIMD_PLUGIN)
    # vector operations in the text or the image
    target_link_libraries(nautilus-nir-wasm PRIVATE nautilus-simd-registered)
endif ()

if (ENABLE_TESTS)
    add_subdirectory(test)
endif ()
if (ENABLE_IMPLICIT_TRACING)
    add_subdirectory(example)
endif ()

install(TARGETS nautilus-wasm
        EXPORT ${PROJECT_NAME}-config
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/include/nautilus/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nautilus)
# the JavaScript library, which needs no build
install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/js
        DESTINATION ${CMAKE_INSTALL_DATADIR}/nautilus/wasm)
