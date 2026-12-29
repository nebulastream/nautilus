cmake_minimum_required(VERSION 3.25)
include(CMakeDependentOption)

project(nautilus VERSION 0.4.0)

option(ENABLE_LOGGING "Enable logging support" ON)
option(ENABLE_STACKTRACE "Enable stacktrace support" ON)
cmake_dependent_option(ENABLE_SIGNAL_HANDLERS "Install handlers that print a stack trace for SIGSEGV, SIGABRT and other fatal signals; they replace those of the application" OFF "ENABLE_STACKTRACE" OFF)
option(ENABLE_TESTS "Enable tests" ON)
option(ENABLE_BENCHMARKS "Enables tracing and backend benchmarks" OFF)
option(ENABLE_COMPILER "Enables tracing and backend compilers" ON)
option(USE_EXTERNAL_FMT "Use a externally provided version of fmt" OFF)
option(USE_EXTERNAL_SPDLOG "Use a externally provided version of spdlog" OFF)
option(USE_EXTERNAL_MLIR "Use a externally provided version of MLIR" OFF)
option(USE_CCACHE_IF_AVAILABLE "Use ccache to speed up rebuilds" ON)
cmake_dependent_option(ENABLE_TRACING "Enable the tracing" ON "ENABLE_COMPILER" OFF)
# WebAssembly cannot generate native code: of the backends it has the interpreter of tbc (docs/c-api.md)
cmake_dependent_option(ENABLE_MLIR_BACKEND "Enable the MLIR compiler backend" ON "ENABLE_TRACING;NOT EMSCRIPTEN" OFF)
cmake_dependent_option(NAUTILUS_DOWNLOAD_MLIR "Download pre-built MLIR binaries" ON "ENABLE_MLIR_BACKEND;NOT USE_EXTERNAL_MLIR" OFF)
cmake_dependent_option(ENABLE_C_BACKEND "Enable the C compiler backend" ON "ENABLE_TRACING;NOT EMSCRIPTEN" OFF)
if (DEFINED ENABLE_BC_BACKEND)
    message(DEPRECATION "ENABLE_BC_BACKEND is ignored: the bc backend was removed in 0.4; use the tbc backend (ENABLE_TBC_BACKEND).")
endif ()
cmake_dependent_option(ENABLE_TBC_BACKEND "Enable the threaded bytecode interpreter backend" ON "ENABLE_TRACING" OFF)
# Deprecated alias, kept so existing configures and CI scripts keep working.
if (DEFINED ENABLE_BC_LIBFFI AND NOT DEFINED ENABLE_FFI_CLOSURES)
    message(DEPRECATION "ENABLE_BC_LIBFFI is deprecated; use ENABLE_FFI_CLOSURES (it now governs the tbc backend).")
    set(ENABLE_FFI_CLOSURES ${ENABLE_BC_LIBFFI} CACHE BOOL "" FORCE)
endif ()
cmake_dependent_option(ENABLE_FFI_CLOSURES "Use libffi static-trampoline closures for the interpreting backend (tbc) instead of dyncall callbacks (iOS-safe: no runtime-generated executable memory)" OFF "ENABLE_TBC_BACKEND" OFF)
cmake_dependent_option(ENABLE_TBC_JIT "Enable the copy-and-patch JIT execution mode of the tbc backend (tbc.mode=jit)" ON "ENABLE_TBC_BACKEND;NOT EMSCRIPTEN" OFF)
# asmjit lowers x86-64 and AArch64 only, and is the tier-0 default where it exists (D3); everywhere else tbc is the default
if (CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|aarch64|arm64|ARM64)$")
    set(NAUTILUS_ASMJIT_ARCH ON)
else ()
    set(NAUTILUS_ASMJIT_ARCH OFF)
endif ()
cmake_dependent_option(ENABLE_ASMJIT_BACKEND "Enable the asmjit backend (x86-64 and AArch64 hosts)" ON "ENABLE_TRACING;NAUTILUS_ASMJIT_ARCH" OFF)
cmake_dependent_option(ENABLE_SHORT_CIRCUIT_BOOL "Trace val<bool> && / || with C++ short-circuit semantics (drops the operator overloads so the built-in operators route through val<bool>::operator bool())" OFF "ENABLE_TRACING" OFF)
cmake_dependent_option(ENABLE_C_API_SHARED_LIBRARY "Build libnautilus-c, a shared library that exports only the C API (nautilus/c/*.h), for bindings such as Rust or Python" OFF "ENABLE_TRACING" OFF)
set(NAUTILUS_C_API_PLUGINS "" CACHE STRING "The plugins that libnautilus-c contains, separated by semicolons, or 'all' for every enabled one")
cmake_dependent_option(ENABLE_C_API_RUST_TEST "Test libnautilus-c with bindings that bindgen makes for Rust; needs cargo, libclang and, the first time, crates.io" OFF "ENABLE_C_API_SHARED_LIBRARY" OFF)
if (ENABLE_C_API_SHARED_LIBRARY)
    # everything linked into the shared library must be position independent, the bundled third-party libraries included
    set(CMAKE_POSITION_INDEPENDENT_CODE ON)
endif ()


option(ENABLE_TEST_COVERAGE "Enable the collection of test coverage." OFF)
option(ENABLE_ADDRESS_SANITIZER "Enable address sanitizer." OFF)
option(ENABLE_THREAD_SANITIZER "Enable thread sanitizer." OFF)
option(ENABLE_UB_SANITIZER "Enable undefined behavior sanitizer." OFF)
option(ENABLE_LEAK_SANITIZER "Enable leak sanitizer." OFF)
option(ENABLE_LLVM_IR_TEST "Enable LLVM IR comparison tests (requires llvm-diff-19 or later)" OFF)
cmake_dependent_option(ENABLE_FUZZING "Build the libFuzzer differential fuzz harness (Clang only)" OFF "ENABLE_TRACING" OFF)
cmake_dependent_option(ENABLE_FUZZER_REPLAY "Build the libFuzzer-free differential replay/smoke driver (any compiler)" OFF "ENABLE_TRACING" OFF)
option(ENABLE_SIMD_PLUGIN "Enable the SIMD vector plugin" ON)
option(ENABLE_STD_PLUGIN "Enable the standard library wrapper plugin" ON)
option(ENABLE_SPECIALIZATION_PLUGIN "Enable the code specialization hint plugin (profile + assume)" ON)
option(ENABLE_INLINING_PLUGIN "Enable the LLVM function inlining plugin" ON)
option(ENABLE_GPU_PLUGIN "Enable the GPU plugin (kernels on CUDA and Metal devices)" OFF)
option(ENABLE_BUILTIN_PLUGIN "Enable the compiler builtins plugin (memory prefetch, 128-bit integers)" ON)
cmake_dependent_option(ENABLE_CACHE_PLUGIN "Enable the cache plugin (reuse of compiled modules in memory and on disk)" OFF "ENABLE_COMPILER;ENABLE_TRACING" OFF)
option(ENABLE_LINT_PLUGIN "Enable the clang-tidy checks for code that Nautilus traces wrongly (needs libclang-<version>-dev)" OFF)
option(ENABLE_PROFILING_PLUGIN "Enable the in-process hardware performance monitoring plugin (perf counters + sampling)" ON)
option(ENABLE_RUST_PLUGIN "Test the Rust API on libnautilus-c; needs cargo, ENABLE_C_API_SHARED_LIBRARY and, the first time, crates.io" OFF)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED True)

set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

set(CMAKE_CXX_WARNINGS "-Wall -Wextra -pedantic-errors -Werror=extra-semi -Werror=extra -Werror=all -Werror=delete-non-virtual-dtor -Werror=deprecated -Werror=array-bounds -Werror=ignored-qualifiers -Werror=sign-compare")


# Check if compiler can determine illegal nautilus types at compile time.
# (c.f. TypeResolver::to_type)
include(CheckCXXSourceCompiles)
check_cxx_source_compiles("
#include <typeinfo>
#include <type_traits>

template <typename T>
concept is_compatible = std::is_same_v<T, int> || std::is_same_v<T, bool>;

template <typename T>
struct TypeResolver {};

template <is_compatible T>
struct TypeResolver<T> {
	static constexpr int to_type() {
		using type = std::remove_cvref_t<T>;
		if constexpr (std::is_same_v<type, bool>) {
			return 0;
		} else {
			static_assert(false);
		}
	}
};

int main() {
	TypeResolver<bool>::to_type();
}
  " COMPILER_IS_SMART_WITH_CONSTEXPR)
if (COMPILER_IS_SMART_WITH_CONSTEXPR)
  add_compile_definitions(COMPILER_IS_SMART_WITH_CONSTEXPR)
else()
  message(WARNING "Compiler does not support compile-time checking of nautilus supported types. Checking at runtime.")
endif()

if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    set(CMAKE_CXX_WARNINGS "${CMAKE_CXX_WARNINGS} -Wpedantic-macros -Werror=integer-overflow -Werror=return-type -Werror=return-stack-address  -Werror=writable-strings")
    # clang-22 flags Catch2's __COUNTER__ (used in the TEST_CASE macro) as a C2y
    # extension; silence it under -Werror on clang 22+.
    if (CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL 22)
        set(CMAKE_CXX_WARNINGS "${CMAKE_CXX_WARNINGS} -Wno-c2y-extensions")
    endif ()
else ()
    set(CMAKE_CXX_WARNINGS "${CMAKE_CXX_WARNINGS} -Woverflow -Werror=return-type -Werror=return-local-addr  -Werror=write-strings -Wno-error=stringop-overflow")
endif ()
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} ${CMAKE_CXX_WARNINGS} -fno-omit-frame-pointer")

if (EMSCRIPTEN)
    if (NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "Nautilus needs 64-bit WebAssembly: use the preset `wasm`, or add -m64 to CMAKE_C_FLAGS and CMAKE_CXX_FLAGS")
    endif ()
    add_compile_options(-fwasm-exceptions)
    add_link_options(-fwasm-exceptions)
endif ()

if (ENABLE_TEST_COVERAGE)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fcoverage-mapping -fprofile-instr-generate")
endif ()

if (ENABLE_ADDRESS_SANITIZER)
    add_link_options(-fsanitize=address)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=address")
elseif (ENABLE_THREAD_SANITIZER)
    add_link_options(-fsanitize=thread)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=thread")
elseif (ENABLE_UB_SANITIZER)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=undefined -fno-sanitize-recover=all")
    if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        # Nautilus hands out pointers to JIT-compiled code and to closure thunks, which carry no type information in
        # front of them; -fsanitize=function reads it when such a pointer is called through a typed function pointer.
        set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fno-sanitize=function")
    endif ()
elseif (ENABLE_LEAK_SANITIZER)
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=leak")
endif ()

if (ENABLE_FUZZING)
    if (NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        message(FATAL_ERROR "ENABLE_FUZZING requires Clang (libFuzzer is not available on this compiler).")
    endif ()
    # Instrument the whole build with SanitizerCoverage so libFuzzer gets
    # coverage feedback through the Nautilus library, not just the harness TU.
    # The fuzz executable itself links the libFuzzer runtime via -fsanitize=fuzzer
    # (see nautilus/test/fuzz/CMakeLists.txt).
    set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fsanitize=fuzzer-no-link")
endif ()

set(CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG} -g")
if (ENABLE_ADDRESS_SANITIZER OR ENABLE_THREAD_SANITIZER OR ENABLE_UB_SANITIZER OR ENABLE_LEAK_SANITIZER)
    # Optimizing instrumented code takes much longer, and these builds are for finding errors, not for speed.
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -O1")
else ()
    set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} -O3")
endif ()

find_program(CCACHE_EXECUTABLE ccache)
if (CCACHE_EXECUTABLE AND ${USE_CCACHE_IF_AVAILABLE})
    message(STATUS "Using ccache: ${CCACHE_EXECUTABLE}")
    set(CMAKE_CXX_COMPILER_LAUNCHER "${CCACHE_EXECUTABLE}")
else()
    message(STATUS "Not using ccache")
endif ()

include(cmake/macros.cmake)

set(THIRD_PARTY_DIR ${CMAKE_CURRENT_SOURCE_DIR}/third_party)

if (ENABLE_MLIR_BACKEND AND NOT USE_EXTERNAL_MLIR)
    include(cmake/ImportMLIR.cmake)
endif ()

set(EXPORT_TARGETS)
if (ENABLE_TESTS OR ENABLE_BENCHMARKS)
    set(CATCH_ENABLE_REPRODUCIBLE_BUILD OFF CACHE INTERNAL "Disable reproducible build for Catch2")
    # Several concurrency tests REQUIRE/CHECK from worker threads, which races on
    # Catch2's run context unless its assertions are made thread-safe.
    set(CATCH_CONFIG_EXPERIMENTAL_THREAD_SAFE_ASSERTIONS ON CACHE INTERNAL "Thread-safe Catch2 assertions")
    add_subdirectory(${THIRD_PARTY_DIR}/Catch2)
    disable_target_warnings(Catch2)
    list(APPEND EXPORT_TARGETS Catch2)
endif ()

if (USE_EXTERNAL_FMT)
    find_package(fmt CONFIG REQUIRED)
else ()
    add_subdirectory(${THIRD_PARTY_DIR}/fmt EXCLUDE_FROM_ALL)
    disable_target_warnings(fmt)
    list(APPEND EXPORT_TARGETS fmt)
endif ()

if (ENABLE_LOGGING)
    if (USE_EXTERNAL_SPDLOG)
        find_package(spdlog CONFIG REQUIRED)
    else ()
        set(SPDLOG_COMPILED_LIB ON)
        set(SPDLOG_BUILD_SHARED OFF)
        set(SPDLOG_FMT_EXTERNAL ON)
        add_subdirectory(${THIRD_PARTY_DIR}/spdlog)
        list(APPEND EXPORT_TARGETS spdlog)
    endif ()
endif ()


if (ENABLE_STACKTRACE)
    # Also requires one of: libbfd (gnu binutils), libdwarf, libdw (elfutils)
    add_subdirectory(${THIRD_PARTY_DIR}/backward-cpp)
    list(APPEND EXPORT_TARGETS backward_interface)
endif ()


if (ENABLE_TBC_BACKEND)
    if (EMSCRIPTEN)
        # dyncall has no WebAssembly port; this implements the functions of it that Nautilus uses
        add_library(dyncall_s STATIC nautilus/src/nautilus/compiler/backends/wasm/DyncallWasm.cpp)
        target_include_directories(dyncall_s PUBLIC
                $<BUILD_INTERFACE:${THIRD_PARTY_DIR}/dyncall/dyncall>
                $<BUILD_INTERFACE:${THIRD_PARTY_DIR}/dyncall/dyncallback>)
        target_link_options(dyncall_s INTERFACE -sALLOW_TABLE_GROWTH=1)
        add_library(dyncallback_s INTERFACE)
        target_link_libraries(dyncallback_s INTERFACE dyncall_s)
    else ()
        add_subdirectory(${THIRD_PARTY_DIR}/dyncall)
    endif ()
    list(APPEND EXPORT_TARGETS dyncall_s)

    if (ENABLE_FFI_CLOSURES)
        # The interpreting backend (tbc) exposes each compiled function as
        # a real C function pointer. By default this uses a dyncall callback, which
        # writes a trampoline into RWX memory at runtime — forbidden on iOS.
        # libffi (>= 3.4) builds closures via static trampolines (a read-only
        # code page + a separate writable data page, no runtime PROT_EXEC), so
        # the closure pointer stays usable where runtime codegen is banned.
        # We locate libffi rather than vendor it: desktop/CI provide it via the
        # system package; an iOS toolchain points at Apple's static-trampoline
        # libffi the same way.
        include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/FindNautilusFFI.cmake)
    endif ()
endif ()

# asmjit is needed by the asmjit backend and by the tbc copy-and-patch JIT
# (executable-memory management: JitAllocator/VirtMem).
if (ENABLE_ASMJIT_BACKEND OR ENABLE_TBC_JIT)
    set(ASMJIT_STATIC ON)
    set(ASMJIT_BUILD_RELEASE ON)
    set(ASMJIT_NO_FOREIGN ON)
    set(ASMJIT_NO_DEPRECATED ON)
    # asmjit is linked privately into the static nautilus library, so installed
    # consumers still need the archive at link time. Export it through the
    # nautilus export set (like dyncall_s) instead of asmjit's own asmjit-config
    # set, which nautilus-config does not load and which would otherwise leave
    # nautilus::nautilus referencing a missing asmjit::asmjit target.
    set(ASMJIT_NO_INSTALL ON)
    add_subdirectory(${THIRD_PARTY_DIR}/asmjit)
    disable_target_warnings(asmjit)
    # Build-tree only: asmjit headers are not installed, and copying its
    # $<INSTALL_INTERFACE:include> here would export a relative include path.
    set_target_properties(asmjit PROPERTIES
            INTERFACE_SYSTEM_INCLUDE_DIRECTORIES "$<BUILD_INTERFACE:${THIRD_PARTY_DIR}/asmjit/src>")
    list(APPEND EXPORT_TARGETS asmjit)
endif ()

# perf-cpp backs the profiling plugin's in-process counters and sampling.
# perf_event_open(2) is Linux-only, so there is nothing to build elsewhere.
#
# The target is defined here rather than by add_subdirectory() of upstream's
# CMakeLists, which was dropped when the copy was vendored: it installs its own
# headers and package config into the consumer's prefix, and its
# GEN_PROCESSOR_EVENTS option generates a source file *into the source tree* at
# configure time. See third_party/perf-cpp/VENDORING.md for the full rationale
# and the re-sync recipe.
if (ENABLE_PROFILING_PLUGIN AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    find_package(Threads REQUIRED)
    # Globbed rather than listed: the vendored tree only changes on a deliberate
    # re-sync, and a stale hand-maintained list would fail at link time with a
    # missing symbol rather than at configure time. CONFIGURE_DEPENDS re-runs
    # the glob when the directory changes.
    file(GLOB_RECURSE PERF_CPP_SOURCES CONFIGURE_DEPENDS ${THIRD_PARTY_DIR}/perf-cpp/src/*.cpp)
    add_library(perf-cpp STATIC ${PERF_CPP_SOURCES})
    # SYSTEM, and BUILD_INTERFACE only: nautilus builds with -Werror=all
    # -Werror=extra -pedantic-errors, and the plugin's public headers are
    # pimpl'd so no consumer of an installed nautilus ever includes perfcpp.
    target_include_directories(perf-cpp SYSTEM PUBLIC
            $<BUILD_INTERFACE:${THIRD_PARTY_DIR}/perf-cpp/include>)
    # PUBLIC: the sampler's overflow handling runs on a std::thread, so anything
    # linking the static archive needs the thread library too.
    target_link_libraries(perf-cpp PUBLIC Threads::Threads)
    target_compile_features(perf-cpp PUBLIC cxx_std_17)
    disable_target_warnings(perf-cpp)
endif ()

# Define nautilus_inline() globally so callers can use it regardless of
# whether the inlining plugin is actually being built. When the plugin is
# disabled, the function degrades to a warning-only no-op.
include(${CMAKE_CURRENT_SOURCE_DIR}/plugins/inlining/cmake/NautilusInline.cmake)
# Likewise nautilus_lint(): it warns and does nothing when the lint plugin is not built.
include(${CMAKE_CURRENT_SOURCE_DIR}/plugins/lint/cmake/NautilusLint.cmake)

# Enabled at the top level as well, so `ctest --test-dir build/<preset>` (and
# `ctest --preset <preset>`) runs the core and every plugin's tests in one call.
if (ENABLE_TESTS)
    enable_testing()
endif ()
add_subdirectory(nautilus)
if (ENABLE_SIMD_PLUGIN)
    add_subdirectory(plugins/simd)
endif ()
if (ENABLE_STD_PLUGIN)
    add_subdirectory(plugins/std)
endif ()
if (ENABLE_SPECIALIZATION_PLUGIN)
    add_subdirectory(plugins/specialization)
endif ()
if (ENABLE_INLINING_PLUGIN)
    add_subdirectory(plugins/inlining)
endif ()
if (ENABLE_GPU_PLUGIN)
    add_subdirectory(plugins/gpu)
endif ()
if (ENABLE_BUILTIN_PLUGIN)
    add_subdirectory(plugins/builtin)
endif ()
if (ENABLE_PROFILING_PLUGIN)
    add_subdirectory(plugins/profiling)
endif ()
if (ENABLE_LINT_PLUGIN)
    add_subdirectory(plugins/lint)
endif ()
if (ENABLE_CACHE_PLUGIN)
    # after the GPU plugin, whose modules its tests cache too
    add_subdirectory(plugins/cache)
endif ()
if (ENABLE_C_API_SHARED_LIBRARY AND NAUTILUS_C_API_PLUGINS)
    set(NAUTILUS_C_API_PLUGIN_NAMES ${NAUTILUS_C_API_PLUGINS})
    if (NAUTILUS_C_API_PLUGINS STREQUAL "all")
        set(NAUTILUS_C_API_PLUGIN_NAMES simd std specialization inlining gpu builtin profiling cache)
        foreach (plugin IN LISTS NAUTILUS_C_API_PLUGIN_NAMES)
            if (NOT TARGET nautilus-${plugin})
                list(REMOVE_ITEM NAUTILUS_C_API_PLUGIN_NAMES ${plugin})
            endif ()
        endforeach ()
    endif ()
    foreach (plugin IN LISTS NAUTILUS_C_API_PLUGIN_NAMES)
        if (NOT TARGET nautilus-${plugin})
            string(TOUPPER ${plugin} plugin_option)
            message(FATAL_ERROR "NAUTILUS_C_API_PLUGINS names '${plugin}', which is not built (ENABLE_${plugin_option}_PLUGIN)")
        endif ()
        # The objects, not the archive: nothing refers to the static initializers that register a plugin. The archive
        # adds what the plugin links to.
        target_sources(nautilus-c PRIVATE $<TARGET_OBJECTS:nautilus-${plugin}>)
        target_link_libraries(nautilus-c PRIVATE nautilus-${plugin})
    endforeach ()
endif ()
if (ENABLE_RUST_PLUGIN)
    add_subdirectory(plugins/rust)
endif ()
if (ENABLE_TESTS)
    # M6.4: no plugin source switches on a signed type (docs/plans/nautilus-0.4/06-semantics.md §5)
    add_test(NAME plugins-no-signed-types
            COMMAND ${CMAKE_COMMAND} -DPLUGINS_DIR=${CMAKE_CURRENT_SOURCE_DIR}/plugins
            -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckPluginSources.cmake)
    # the defaults that the code reads options with are those of the registry
    find_package(Python3 COMPONENTS Interpreter)
    if (Python3_FOUND)
        add_test(NAME option-defaults
                COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tools/ci/check-option-defaults.py
                ${CMAKE_CURRENT_SOURCE_DIR})
    endif ()
endif ()
if (ENABLE_TESTS AND ENABLE_TRACING)
    add_subdirectory(tools/doc-check)
endif ()
add_make_format()




