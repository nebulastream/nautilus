
include(CTest)
include(Catch)

# Object library for sanitizer suppressions, linked into all test executables.
# Uses an OBJECT library to ensure the weak symbol is not discarded by the linker.
add_library(nautilus-sanitizer-suppressions OBJECT
    ${CMAKE_CURRENT_SOURCE_DIR}/common/SanitizerSuppressions.cpp
)

# What the tests share (nautilus/test/README.md): PROGRAM_TEST, reference files, temporary directories, main().
add_library(nautilus-test-harness STATIC common/Golden.cpp common/LlvmIr.cpp common/ProgramTest.cpp)
target_include_directories(nautilus-test-harness PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/common
        ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_link_libraries(nautilus-test-harness PUBLIC nautilus Catch2::Catch2WithMain)
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-test-harness PUBLIC spdlog::spdlog)
endif ()
if (ENABLE_LLVM_IR_TEST)
    target_compile_definitions(nautilus-test-harness PUBLIC ENABLE_LLVM_IR_TEST)
endif ()

# Like nautilus-sanitizer-suppressions, linked to the test executables directly: nothing refers to a listener or needs
# the suppressions (the sanitizers have weak ones), so the linker would not take them from the library of the harness.
add_library(nautilus-test-temporary-directory OBJECT common/ProcessTemporaryDirectory.cpp)
target_link_libraries(nautilus-test-temporary-directory PRIVATE Catch2::Catch2)

# GCC 14 with AddressSanitizer reports a spurious -Wmaybe-uninitialized inside std::regex, an error in our builds.
if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    set_source_files_properties(common/LlvmIr.cpp common/ProgramTest.cpp PROPERTIES
            COMPILE_OPTIONS "-Wno-maybe-uninitialized")
endif ()

# nautilus_add_test(<target> SOURCES <file>... [LIBRARIES <library>...] [DEFINITIONS <definition>...]
#                   [INCLUDES <directory>...] [TEST_PREFIX <prefix>] [TEST_SPEC <spec>...] [INLINE] [C_API])
# A test executable on the harness, with every test case of it as a test of ctest. The plugins use it too: the
# reference files of their programs are in data/ next to the CMakeLists.txt.
#   INLINE    compiles it with the pass of the inlining plugin
#   C_API     adds CApiTest.cpp and CApiHeader.c, which proves that the header of the plugin is C11
# Every test has a build id: an image names the native functions of a program by it, and a native payload is used by
# the build that made it only, which is recognised by it (07 §2.2, §3). The stages `image` and `artifact` of a
# PROGRAM_TEST need both.
function(nautilus_add_test target)
    cmake_parse_arguments(PARSE_ARGV 1 TEST "INLINE;C_API" "TEST_PREFIX"
            "SOURCES;LIBRARIES;DEFINITIONS;INCLUDES;TEST_SPEC")
    add_executable(${target} ${TEST_SOURCES})
    target_link_libraries(${target} PRIVATE nautilus-test-harness nautilus-test-temporary-directory
            nautilus-sanitizer-suppressions ${TEST_LIBRARIES})
    target_compile_definitions(${target} PRIVATE ${TEST_DEFINITIONS})
    target_include_directories(${target} BEFORE PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${TEST_INCLUDES})
    if (NOT CMAKE_CURRENT_SOURCE_DIR MATCHES "^${nautilus_SOURCE_DIR}/nautilus/")
        target_compile_definitions(${target} PRIVATE NAUTILUS_PROGRAM_DATA="${CMAKE_CURRENT_SOURCE_DIR}/data")
    endif ()
    if (TEST_INLINE)
        nautilus_inline(${target})
    endif ()
    if (TEST_C_API AND ENABLE_TRACING)
        target_sources(${target} PRIVATE CApiHeader.c CApiTest.cpp)
        set_source_files_properties(CApiHeader.c PROPERTIES
                LANGUAGE C
                COMPILE_OPTIONS "-std=c11;-Wall;-Wextra;-Wpedantic;-Werror")
        target_include_directories(${target} PRIVATE ${nautilus_SOURCE_DIR}/nautilus/test/c-api-tests)
    endif ()
    if (NOT APPLE)
        target_link_options(${target} PRIVATE -Wl,--build-id)
    endif ()
    include(Catch) # here, as it sets a variable that a plugin directory would not see
    catch_discover_tests(${target} TEST_PREFIX "${TEST_TEST_PREFIX}" TEST_SPEC ${TEST_TEST_SPEC}
            EXTRA_ARGS --allow-running-no-tests)
endfunction()

if (EMSCRIPTEN)
    # The other tests trace C++ functions, which is not possible in WebAssembly (docs/wasm-engine.md). The .nir programs
    # below cover the backend.
    add_subdirectory(c-api-tests)
else ()
    add_subdirectory(benchmark)
    add_subdirectory(common)
    add_subdirectory(program-tests)
    add_subdirectory(execution-tests)
    if (ENABLE_TRACING)
        add_subdirectory(c-api-tests)
        add_subdirectory(tracing-tests)
    endif ()
    add_subdirectory(val-tests)
    add_subdirectory(api-compat)
    add_subdirectory(nir-tests)
    add_subdirectory(extension-tests)
    add_subdirectory(pass-tests)
    add_subdirectory(compile-fail)
endif ()

# .nir run tests (docs/plans/nautilus-0.4/16-implementation-plan.md, M4.0, M4.1): modules with `; run` directives that
# nautilus-nir-run compiles with a NIR backend and calls. The tbc backend runs each file as an interpreter in its default
# dispatch mode and in the portable switch mode, and in copy-and-patch mode where the build has it (a skip, status 77,
# where it does not). The SIMD plugin runs its own files with this function too.
function(nautilus_nir_run_tests directory)
    set(NIR_RUN_VECTORIZE "")
    if (ENABLE_SIMD_PLUGIN)
        set(NIR_RUN_VECTORIZE --option=simd.vectorize=true)
    endif ()
    file(GLOB NIR_RUN_TESTS CONFIGURE_DEPENDS ${directory}/*.nir)
    foreach (file ${NIR_RUN_TESTS})
        get_filename_component(name ${file} NAME_WE)
        if (ENABLE_TBC_BACKEND)
            add_test(NAME nir-run-tbc-${name}
                    COMMAND nautilus-nir-run --backend=tbc --option=tbc.mode=interp ${file})
            add_test(NAME nir-run-tbc-switch-${name}
                    COMMAND nautilus-nir-run --backend=tbc --option=tbc.mode=interp --option=tbc.dispatch=switch ${file})
            # the same files with every optional pass of the NIR pipeline on (M3.8): the directives must still hold
            add_test(NAME nir-run-tbc-optional-${name}
                    COMMAND nautilus-nir-run --backend=tbc --option=tbc.mode=interp --option=ir.inline=true
                    --option=ir.enableLICM=true
                    --option=ir.enableStrengthReduction=true ${NIR_RUN_VECTORIZE} --option=simd.isa=scalar ${file})
            add_test(NAME nir-run-tbc-calls-${name}
                    COMMAND nautilus-nir-run --backend=tbc --option=tbc.mode=interp --option=ir.inline=true
                    --option=ir.enableLICM=true
                    ${NIR_RUN_VECTORIZE} --option=simd.isa=calls ${file})
        endif ()
        if (EMSCRIPTEN)
            # the backend of plugins/wasm/engine
            add_test(NAME nir-run-wasm-${name}
                    COMMAND nautilus-nir-run --backend=wasm ${file})
            add_test(NAME nir-run-wasm-optional-${name}
                    COMMAND nautilus-nir-run --backend=wasm --option=ir.inline=true --option=ir.enableLICM=true
                    --option=ir.enableStrengthReduction=true ${NIR_RUN_VECTORIZE} ${file})
        endif ()
        if (ENABLE_C_BACKEND AND TARGET dyncall_s)
            add_test(NAME nir-run-cpp-${name}
                    COMMAND nautilus-nir-run --backend=cpp ${file})
        endif ()
        if (ENABLE_MLIR_BACKEND AND TARGET dyncall_s)
            add_test(NAME nir-run-mlir-${name}
                    COMMAND nautilus-nir-run --backend=mlir ${file})
            add_test(NAME nir-run-mlir-optional-${name}
                    COMMAND nautilus-nir-run --backend=mlir --option=ir.inline=true --option=ir.enableLICM=true
                    --option=ir.enableStrengthReduction=true ${NIR_RUN_VECTORIZE} ${file})
        endif ()
        if (ENABLE_ASMJIT_BACKEND AND TARGET dyncall_s)
            add_test(NAME nir-run-asmjit-${name}
                    COMMAND nautilus-nir-run --backend=asmjit ${file})
            add_test(NAME nir-run-asmjit-optional-${name}
                    COMMAND nautilus-nir-run --backend=asmjit --option=ir.inline=true --option=ir.enableLICM=true
                    --option=ir.enableStrengthReduction=true ${NIR_RUN_VECTORIZE} ${file})
            # the vectors that `auto` does not use here
            set(NIR_RUN_ISA avx2)
            if (CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
                set(NIR_RUN_ISA neon)
            endif ()
            add_test(NAME nir-run-asmjit-optional-${NIR_RUN_ISA}-${name}
                    COMMAND nautilus-nir-run --backend=asmjit --option=ir.inline=true --option=ir.enableLICM=true
                    --option=ir.enableStrengthReduction=true ${NIR_RUN_VECTORIZE}
                    --option=simd.isa=${NIR_RUN_ISA} ${file})
            if (NOT CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
                # the code for a CPU without BMI2, which the machines that run the tests have
                add_test(NAME nir-run-asmjit-no-bmi2-${name}
                        COMMAND nautilus-nir-run --backend=asmjit --option=asmjit.enableBmi2=false ${file})
            endif ()
        endif ()
        if (ENABLE_TBC_JIT)
            add_test(NAME nir-run-tbc-jit-${name}
                    COMMAND nautilus-nir-run --backend=tbc --option=tbc.mode=jit ${file})
            set_tests_properties(nir-run-tbc-jit-${name} PROPERTIES SKIP_RETURN_CODE 77)
        endif ()
    endforeach ()
endfunction()
if (ENABLE_TBC_BACKEND OR EMSCRIPTEN)
    nautilus_nir_run_tests(${CMAKE_CURRENT_SOURCE_DIR}/data/nir-run)
endif ()

# `tbc.mode=auto` where the system refuses executable memory: the program is interpreted. (The sanitizers' runtimes do
# not work with another library preloaded.)
if (ENABLE_TBC_JIT AND CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NOT (ENABLE_ADDRESS_SANITIZER OR
        ENABLE_THREAD_SANITIZER OR ENABLE_UB_SANITIZER OR ENABLE_LEAK_SANITIZER))
    enable_language(C)
    add_library(nautilus-no-executable-memory MODULE common/NoExecutableMemory.c)
    target_link_libraries(nautilus-no-executable-memory PRIVATE ${CMAKE_DL_LIBS})
    add_test(NAME nir-run-tbc-auto-without-executable-memory
            COMMAND nautilus-nir-run --backend=tbc --option=tbc.mode=auto
            ${CMAKE_CURRENT_SOURCE_DIR}/data/nir-run/loops.nir)
    set_tests_properties(nir-run-tbc-auto-without-executable-memory PROPERTIES
            ENVIRONMENT "LD_PRELOAD=$<TARGET_FILE:nautilus-no-executable-memory>")
endif ()

# The legs of CI that build nautilus-nir-run alone need the library for the tests above and below.
if (TARGET nautilus-no-executable-memory AND TARGET nautilus-nir-run)
    add_dependencies(nautilus-nir-run nautilus-no-executable-memory)
endif ()

# The backends that have nothing but native code where the system refuses executable memory: the compilation fails and
# says so, or the first call does (mlir makes the code then; it called an address that was none).
if (TARGET nautilus-no-executable-memory AND TARGET nautilus-nir-run)
    foreach (backend asmjit mlir)
        string(TOUPPER ${backend} BACKEND)
        if (ENABLE_${BACKEND}_BACKEND)
            add_test(NAME nir-run-${backend}-without-executable-memory
                    COMMAND nautilus-nir-run --backend=${backend} ${CMAKE_CURRENT_SOURCE_DIR}/data/nir-run/loops.nir)
            set_tests_properties(nir-run-${backend}-without-executable-memory PROPERTIES
                    ENVIRONMENT "LD_PRELOAD=$<TARGET_FILE:nautilus-no-executable-memory>"
                    PASS_REGULAR_EXPRESSION "asmjit: the JIT runtime refused the generated code|@consecutive: unexpected exception")
        endif ()
    endforeach ()
endif ()


# An installed Nautilus can be found, linked and run by another project. Not with a sanitizer, whose flags the project
# would need too, and not in an interpreter-only build, where a division by zero is that of the host.
if (ENABLE_COMPILER AND ENABLE_TRACING AND CMAKE_BUILD_TYPE AND NOT (EMSCRIPTEN OR ENABLE_ADDRESS_SANITIZER OR
        ENABLE_THREAD_SANITIZER OR ENABLE_UB_SANITIZER OR ENABLE_LEAK_SANITIZER))
    add_test(NAME package-consumer
            COMMAND ${CMAKE_COMMAND} -DBUILD=${CMAKE_BINARY_DIR} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/package-test
            -DGENERATOR=${CMAKE_GENERATOR} -DC=${CMAKE_C_COMPILER} -DCXX=${CMAKE_CXX_COMPILER} -DTYPE=${CMAKE_BUILD_TYPE}
            -DVERSION=${PROJECT_VERSION} -DMLIR=${MLIR_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/package/check_package.cmake)
    set_tests_properties(package-consumer PROPERTIES TIMEOUT 600)
endif ()
