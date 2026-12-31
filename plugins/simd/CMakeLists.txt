# The vector types and operations, the loop vectorizer and the legalizer on NIR: what needs no backend and no engine, so
# that the NIR tools and tests link this part alone.
add_library(nautilus-simd-nir STATIC
        src/vector/VectorOps.cpp
        src/vector/VectorTarget.cpp
        src/vector/Vectorize.cpp
        src/vector/LegalizeVectors.cpp)
if (NOT EMSCRIPTEN)
    # vectors for the interpreter of `tbc`, with a native function for each operation: Nautilus as WebAssembly has none
    target_sources(nautilus-simd-nir PRIVATE src/vector/VectorFunctions.cpp src/vector/VectorsInMemory.cpp)
    target_compile_definitions(nautilus-simd-nir PRIVATE NAUTILUS_VECTORS_IN_MEMORY)
endif ()
target_include_directories(nautilus-simd-nir PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>)
nautilus_plugin_runtime(simd src/rt/Fma.cpp)
target_link_libraries(nautilus-simd-nir PUBLIC nautilus-nir nautilus-simd-rt)
set_target_properties(nautilus-simd-nir PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(nautilus-simd)

set(SIMD_SOURCES
        src/vector.cpp
        src/SimdPluginInit.cpp
)

if (ENABLE_MLIR_BACKEND)
    list(APPEND SIMD_SOURCES src/backends/MLIRVectorLowering.cpp)
endif ()

if (ENABLE_ASMJIT_BACKEND)
    list(APPEND SIMD_SOURCES src/backends/AsmJitVectorLowering.cpp)
    if (CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|i[3-6]86")
        list(APPEND SIMD_SOURCES src/backends/X64VectorLowering.cpp)
    else ()
        list(APPEND SIMD_SOURCES src/backends/A64VectorLowering.cpp)
    endif ()
endif ()

target_sources(nautilus-simd PRIVATE ${SIMD_SOURCES})

# the C API of the plugin, nautilus/c/simd.h, for libnautilus-c (NAUTILUS_C_API_PLUGINS), and the operations by name
# that nautilus_build_extension() takes
if (TARGET nautilus-c-api)
    nautilus_plugin_c_api(nautilus-simd src/SimdCApi.cpp src/NamedOperations.cpp)
endif ()

target_include_directories(nautilus-simd PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/>)

target_include_directories(nautilus-simd PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>)

target_link_libraries(nautilus-simd PUBLIC nautilus nautilus-simd-nir)

if (ENABLE_MLIR_BACKEND OR ENABLE_ASMJIT_BACKEND OR ENABLE_TBC_BACKEND)
    # The lowerings of the backends and the plugin's registration need access to nautilus's internal headers.
    target_include_directories(nautilus-simd PRIVATE
            $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/src>)
endif ()

if (ENABLE_MLIR_BACKEND)
    find_package(MLIR REQUIRED CONFIG)
    # The lowerings need access to MLIR/LLVM headers and libraries.
    target_include_directories(nautilus-simd SYSTEM PRIVATE
            $<BUILD_INTERFACE:${MLIR_INCLUDE_DIRS}>)
    target_link_libraries(nautilus-simd PRIVATE
            MLIRIR
            MLIRArithDialect
            MLIRLLVMDialect
    )
endif ()

if (ENABLE_ASMJIT_BACKEND)
    # The lowerings write AsmJit Compiler code.
    target_link_libraries(nautilus-simd PRIVATE asmjit)
endif ()

# For targets that want the plugin without including one of its headers: the loop vectorizer in a tool, for example.
# Linking the static library alone would drop the plugin's registration.
add_library(nautilus-simd-registered INTERFACE)
target_sources(nautilus-simd-registered INTERFACE ${CMAKE_CURRENT_SOURCE_DIR}/src/SimdPluginAnchor.cpp)
target_link_libraries(nautilus-simd-registered INTERFACE nautilus-simd)

# (as WebAssembly, plugins/wasm/engine/test runs those that need no tracing of C++ functions)
if (ENABLE_TESTS AND NOT EMSCRIPTEN)
    add_subdirectory(test)
endif ()

# Install rules: register nautilus-simd in the same export set used by the
# core nautilus library so that `find_package(nautilus)` exposes this plugin
# as `nautilus::nautilus-simd`.
include(GNUInstallDirs)
add_library(${PROJECT_NAME}::nautilus-simd ALIAS nautilus-simd)

install(
        TARGETS nautilus-simd nautilus-simd-nir
        EXPORT ${PROJECT_NAME}-config
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/include/nautilus/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nautilus)
