# What a build for WebAssembly changes before the libraries are defined (docs/wasm-engine.md). The top-level
# CMakeLists.txt includes this file if Emscripten is the compiler, before it declares its options.
if (NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
    message(FATAL_ERROR "Nautilus needs 64-bit WebAssembly: use the preset `wasm`, or add -m64 to CMAKE_C_FLAGS and CMAKE_CXX_FLAGS")
endif ()

# The backend `wasm` replaces those of the core: a WebAssembly program cannot run native code, and an interpreter in
# WebAssembly is slow. There are no shared libraries to load either; the module nautilus-engine takes the place of
# libnautilus-c.
foreach (option ENABLE_MLIR_BACKEND ENABLE_C_BACKEND ENABLE_ASMJIT_BACKEND ENABLE_TBC_BACKEND ENABLE_C_API_SHARED_LIBRARY)
    set(${option} OFF CACHE BOOL "Not available in WebAssembly" FORCE)
endforeach ()

# headers that Emscripten lacks, for the core
include_directories(SYSTEM ${CMAKE_CURRENT_LIST_DIR}/../compat)

# what nautilus-engine consists of: the C API, and the lowering that makes the code of the backend `wasm`
foreach (option ENABLE_C_API_PLUGIN ENABLE_WASM_PLUGIN)
    set(${option} ON CACHE BOOL "Needed in WebAssembly" FORCE)
endforeach ()

# all code of a program has to agree on how exceptions are implemented
add_compile_options(-fwasm-exceptions)
add_link_options(-fwasm-exceptions)

# The linker leaves out more if it sees the whole program. (Not with -fvirtual-function-elimination: it removes functions
# that are called.)
if (NOT CMAKE_BUILD_TYPE STREQUAL "Debug")
    add_compile_options(-flto)
    add_link_options(-flto)
endif ()
