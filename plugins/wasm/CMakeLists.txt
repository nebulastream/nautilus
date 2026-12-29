# nautilus-wasm: a package for JavaScript, whose API (js/) uses the C API of a WebAssembly module
# (docs/wasm-plugin.md).
include(GNUInstallDirs)

# what every program with Nautilus needs: its exceptions, and more than the 64 KB of stack that are the default
target_compile_options(nautilus INTERFACE -fwasm-exceptions)
target_link_options(nautilus INTERFACE -fwasm-exceptions -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB)

# The sources of the C API are compiled into the module, not taken from the archive: NAUTILUS_C_API_BUILD exports their
# functions (nautilus/c/common.h).
file(GLOB NAUTILUS_WASM_C_API_SOURCES CONFIGURE_DEPENDS ${nautilus_SOURCE_DIR}/nautilus/src/nautilus/api/c/*.cpp)
set(NAUTILUS_WASM_PACKAGE ${CMAKE_CURRENT_BINARY_DIR}/package)
add_executable(nautilus-wasm ${NAUTILUS_WASM_C_API_SOURCES})
target_compile_definitions(nautilus-wasm PRIVATE NAUTILUS_C_API_BUILD)
target_include_directories(nautilus-wasm PRIVATE ${nautilus_SOURCE_DIR}/nautilus/src)
target_link_libraries(nautilus-wasm PRIVATE nautilus fmt::fmt)
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-wasm PRIVATE spdlog::spdlog)
endif ()
set_target_properties(nautilus-wasm PROPERTIES
        SUFFIX ".mjs"
        RUNTIME_OUTPUT_DIRECTORY ${NAUTILUS_WASM_PACKAGE}
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
target_link_options(nautilus-wasm PRIVATE
        --no-entry -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createNautilus
        # to pass strings and structs, and to give JavaScript functions to nautilus_build_call_native()
        -sEXPORTED_FUNCTIONS=_malloc,_free
        -sEXPORTED_RUNTIME_METHODS=addFunction,removeFunction,stackSave,stackAlloc,stackRestore,HEAPU8,HEAP32,HEAPU32,HEAP64,HEAPU64,HEAPF32,HEAPF64)

set(NAUTILUS_WASM_PACKAGE_FILES "")
foreach (file index.mjs index.d.mts package.json)
    add_custom_command(OUTPUT ${NAUTILUS_WASM_PACKAGE}/${file}
            COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/js/${file} ${NAUTILUS_WASM_PACKAGE}/${file}
            DEPENDS js/${file}
            VERBATIM)
    list(APPEND NAUTILUS_WASM_PACKAGE_FILES ${NAUTILUS_WASM_PACKAGE}/${file})
endforeach ()
add_custom_target(nautilus-wasm-package ALL DEPENDS ${NAUTILUS_WASM_PACKAGE_FILES})
add_dependencies(nautilus-wasm nautilus-wasm-package)

if (ENABLE_TESTS)
    add_subdirectory(test)
endif ()

install(FILES ${NAUTILUS_WASM_PACKAGE_FILES} ${NAUTILUS_WASM_PACKAGE}/nautilus-wasm.mjs
        ${NAUTILUS_WASM_PACKAGE}/nautilus-wasm.wasm
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/nautilus-wasm)
