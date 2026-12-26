
include(CTest)
include(Catch)

set(TEST_DATA_FOLDER "${CMAKE_CURRENT_SOURCE_DIR}/test/data/")

# Object library for sanitizer suppressions, linked into all test executables.
# Uses an OBJECT library to ensure the weak symbol is not discarded by the linker.
add_library(nautilus-sanitizer-suppressions OBJECT
    ${CMAKE_CURRENT_SOURCE_DIR}/common/SanitizerSuppressions.cpp
)

add_subdirectory(benchmark)
add_subdirectory(common)
add_subdirectory(execution-tests)
if (ENABLE_TRACING)
    add_subdirectory(c-api-tests)
    add_subdirectory(ir-pass-tests)
    add_subdirectory(tracing-tests)
endif ()
add_subdirectory(val-tests)
add_subdirectory(api-compat)
add_subdirectory(nir-tests)
add_subdirectory(extension-tests)
add_subdirectory(pass-tests)
add_subdirectory(compile-fail)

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
if (ENABLE_TBC_BACKEND)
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

if(ENABLE_LLVM_IR_TEST)
    add_subdirectory(llvm-ir-test)
endif()


# An installed Nautilus can be found, linked and run by another project. Not with a sanitizer, whose flags the project
# would need too, and not in an interpreter-only build, where a division by zero is that of the host.
if (ENABLE_COMPILER AND ENABLE_TRACING AND CMAKE_BUILD_TYPE AND NOT (ENABLE_ADDRESS_SANITIZER OR
        ENABLE_THREAD_SANITIZER OR ENABLE_UB_SANITIZER OR ENABLE_LEAK_SANITIZER))
    add_test(NAME package-consumer
            COMMAND ${CMAKE_COMMAND} -DBUILD=${CMAKE_BINARY_DIR} -DWORK=${CMAKE_CURRENT_BINARY_DIR}/package-test
            -DGENERATOR=${CMAKE_GENERATOR} -DC=${CMAKE_C_COMPILER} -DCXX=${CMAKE_CXX_COMPILER} -DTYPE=${CMAKE_BUILD_TYPE}
            -DVERSION=${PROJECT_VERSION} -DMLIR=${MLIR_DIR}
            -P ${CMAKE_CURRENT_SOURCE_DIR}/package/check_package.cmake)
    set_tests_properties(package-consumer PROPERTIES TIMEOUT 600)
endif ()
