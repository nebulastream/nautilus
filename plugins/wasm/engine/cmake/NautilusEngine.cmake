# What a build for WebAssembly changes before the libraries are defined (docs/wasm-engine.md). The top-level
# CMakeLists.txt includes this file if Emscripten is the compiler, before it declares its options.
if (NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Nautilus needs 64-bit WebAssembly: use the preset `wasm`, or add -m64 to CMAKE_C_FLAGS and CMAKE_CXX_FLAGS")
endif ()

# A WebAssembly program cannot generate native code: of the backends of the core, the interpreter of tbc remains. There are no
# shared libraries to load either; the module nautilus-engine takes the place of libnautilus-c.
foreach (option ENABLE_MLIR_BACKEND ENABLE_C_BACKEND ENABLE_ASMJIT_BACKEND ENABLE_TBC_JIT ENABLE_C_API_SHARED_LIBRARY)
    set(${option} OFF CACHE BOOL "Not available in WebAssembly" FORCE)
endforeach ()

# its lowering makes the code of the backend `wasm`
set(ENABLE_WASM_PLUGIN ON CACHE BOOL "Needed in WebAssembly" FORCE)

# all code of a program has to agree on how exceptions are implemented
add_compile_options(-fwasm-exceptions)
add_link_options(-fwasm-exceptions)

# Defines dyncall_s and dyncallback_s, which the tbc backend links. dyncall has no WebAssembly port.
function(nautilus_wasm_add_dyncall dyncall_dir)
    add_library(dyncall_s STATIC ${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../src/Dyncall.cpp)
    target_include_directories(dyncall_s PUBLIC
            $<BUILD_INTERFACE:${dyncall_dir}/dyncall>
            $<BUILD_INTERFACE:${dyncall_dir}/dyncallback>)
    target_link_options(dyncall_s INTERFACE -sALLOW_TABLE_GROWTH=1)
    add_library(dyncallback_s INTERFACE)
    target_link_libraries(dyncallback_s INTERFACE dyncall_s)
endfunction()
