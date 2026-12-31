# nautilus-engine: a package for JavaScript, whose API (js/) uses the C API of a WebAssembly module
# (docs/wasm-engine.md).
include(GNUInstallDirs)

# what every program with Nautilus needs: its exceptions, and more than the 64 KB of stack that are the default
target_compile_options(nautilus INTERFACE -fwasm-exceptions)
target_link_options(nautilus INTERFACE -fwasm-exceptions -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB)

# The backend `wasm`, which registers itself: an object library, so that the linker does not leave it out.
add_library(nautilus-wasm-backend OBJECT src/WasmBackend.cpp)
target_include_directories(nautilus-wasm-backend PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/../src ${nautilus_SOURCE_DIR}/nautilus/src)
target_link_libraries(nautilus-wasm-backend PUBLIC nautilus-wasm)
if (ENABLE_SIMD_PLUGIN)
    # the backend registers the vector operations, for the vectorizer
    target_link_libraries(nautilus-wasm-backend PUBLIC nautilus-simd-nir)
    target_compile_definitions(nautilus-wasm-backend PRIVATE NAUTILUS_WASM_VECTORS)
endif ()
# the compiled functions share the stack, and go into the function table
target_link_options(nautilus-wasm-backend INTERFACE -Wl,--export=__stack_pointer -sALLOW_TABLE_GROWTH=1)

# The module exports the functions of the C API that the JavaScript library calls, and so contains only what those need.
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS js/index.mjs)
file(READ js/index.mjs NAUTILUS_ENGINE_JS)
string(REGEX MATCHALL "_nautilus_[a-z0-9_]+" NAUTILUS_ENGINE_EXPORTS "${NAUTILUS_ENGINE_JS}")
list(REMOVE_DUPLICATES NAUTILUS_ENGINE_EXPORTS)
list(JOIN NAUTILUS_ENGINE_EXPORTS "," NAUTILUS_ENGINE_EXPORTS)

set(NAUTILUS_ENGINE_PACKAGE ${CMAKE_CURRENT_BINARY_DIR}/package)
add_executable(nautilus-engine $<TARGET_OBJECTS:nautilus-wasm-backend>)
target_link_libraries(nautilus-engine PRIVATE nautilus-c-api nautilus-wasm $<$<BOOL:${ENABLE_SIMD_PLUGIN}>:nautilus-simd-nir>)
target_link_options(nautilus-engine PRIVATE $<TARGET_PROPERTY:nautilus-wasm-backend,INTERFACE_LINK_OPTIONS>)
set_target_properties(nautilus-engine PROPERTIES
        SUFFIX ".mjs"
        LINKER_LANGUAGE CXX
        RUNTIME_OUTPUT_DIRECTORY ${NAUTILUS_ENGINE_PACKAGE})
target_link_options(nautilus-engine PRIVATE
        # 64-bit pointers in a 32-bit memory: engines check every access to a 64-bit memory in the code, and one to a
        # 32-bit memory with the pages behind it. (Emscripten says that it may drop the mode. Without the option the
        # memory is a 64-bit one, and everything works too, slower.)
        -sMEMORY64=2 -Wno-deprecated
        # nothing reads or writes files: dumps go to the console
        -sFILESYSTEM=0
        --no-entry -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createNautilus
        # to pass strings and structs, and to give JavaScript functions to nautilus_build_call_native()
        -sEXPORTED_FUNCTIONS=_malloc,_free,${NAUTILUS_ENGINE_EXPORTS}
        -sEXPORTED_RUNTIME_METHODS=addFunction,removeFunction,getWasmTableEntry,stackSave,stackAlloc,stackRestore,HEAPU8,HEAP32,HEAPU32,HEAP64,HEAPU64,HEAPF32,HEAPF64)

set(NAUTILUS_ENGINE_PACKAGE_FILES "")
foreach (file index.mjs index.d.mts package.json)
    add_custom_command(OUTPUT ${NAUTILUS_ENGINE_PACKAGE}/${file}
            COMMAND ${CMAKE_COMMAND} -E copy ${CMAKE_CURRENT_SOURCE_DIR}/js/${file} ${NAUTILUS_ENGINE_PACKAGE}/${file}
            DEPENDS js/${file}
            VERBATIM)
    list(APPEND NAUTILUS_ENGINE_PACKAGE_FILES ${NAUTILUS_ENGINE_PACKAGE}/${file})
endforeach ()
add_custom_target(nautilus-engine-package ALL DEPENDS ${NAUTILUS_ENGINE_PACKAGE_FILES})
add_dependencies(nautilus-engine nautilus-engine-package)

if (ENABLE_TESTS)
    add_subdirectory(test)
endif ()

install(FILES ${NAUTILUS_ENGINE_PACKAGE_FILES} ${NAUTILUS_ENGINE_PACKAGE}/nautilus-engine.mjs
        ${NAUTILUS_ENGINE_PACKAGE}/nautilus-engine.wasm
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/nautilus-engine)
