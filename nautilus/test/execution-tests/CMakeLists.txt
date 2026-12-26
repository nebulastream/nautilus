include(CTest)
include(Catch)
set(NAUTILUS_EXECUTION_TEST_SOURCES
        ExecutionTest.cpp
        ArithmeticEdgeCaseTest.cpp
        ArithmeticSemanticsTest.cpp
        backends/asmjit/AsmJitLoweringModeTest.cpp
        backends/asmjit/PostRAPeepholeTest.cpp
        backends/tbc/TBCDispatchModeTest.cpp
        backends/tbc/TBCJitModeTest.cpp
        backends/tbc/TBCJitWhiteBoxTest.cpp
        backends/tbc/TBCMemoryOffsetTest.cpp
        BoolExecutionTest.cpp
        BoolOperatorExecutionTest.cpp
        CallArgumentExecutionTest.cpp
        CallBaseClassExecutionTest.cpp
        CallConversionExecutionTest.cpp
        CalleeConformanceTest.cpp
        CastEdgeCaseTest.cpp
        CastExecutionTest.cpp
        NarrowCallArgumentTest.cpp
        CompatTest.cpp
        CompoundAssignmentExecutionTest.cpp
        CompilationStatisticsTest.cpp
        DeclaredEffectsTest.cpp
        DivisionFoldingExecutionTest.cpp
        ConditionExecutionTest.cpp
        ConcurrentCompilationTest.cpp
        ConcurrentExecutionTest.cpp
        DumpHelperTest.cpp
        ExplicitControlFlowTest.cpp
        ExtensionTypeTest.cpp
        EnumCallExecutionTest.cpp
        EnumConversionExecutionTest.cpp
        ElementAssignmentExecutionTest.cpp
        ElementReferenceExecutionTest.cpp
        ElementReferenceWideExecutionTest.cpp
        ElementUsageExecutionTest.cpp
        EnumExecutionTest.cpp
        FunctionPtrEdgeCaseTest.cpp
        EnumMemoryExecutionTest.cpp
        EnumUnscopedExecutionTest.cpp
        FunctionPtrExecutionTest.cpp
		InvokeExceptionExecutionTest.cpp
        IncrementExecutionTest.cpp
        LiteralOperandExecutionTest.cpp
        ManyLiveValuesExecutionTest.cpp
        NoThrowInferenceIntegrationTest.cpp
        OptionalPassesTest.cpp
        MemoryIntrinsicExecutionTest.cpp
        MemoryIntrinsicSizeTest.cpp
        MixedTypesExecutionTest.cpp
        ModuleExplainTest.cpp
        ModuleImageTest.cpp
        ModuleLifecycleTest.cpp
        ModuleLinkingTest.cpp
        ModuleRegistryTest.cpp
        ModuleTest.cpp
        MLIRCodeQualityTest.cpp
        PassPipelineTest.cpp
        TieredCompilationTest.cpp
        ValAliasingExecutionTest.cpp
        TracingDiagnosticsTest.cpp
        TracingFrontendTest.cpp
        PromotionServiceTest.cpp
        ArenaMemoryTest.cpp
        PointerCastExecutionTest.cpp
        PointerExecutionTest.cpp
        PointerLoadStoreExecutionTest.cpp
        PointerOperatorExecutionTest.cpp
        RegionTest.cpp
        RemovedOptionsTest.cpp
        SelectEdgeCaseTest.cpp
        SelectExecutionTest.cpp
        StackAlignmentTest.cpp
        StructValExecutionTest.cpp
        ShiftExecutionTest.cpp
        StaticValExecutionTest.cpp
)

if (ENABLE_TBC_BACKEND)
    list(APPEND NAUTILUS_EXECUTION_TEST_SOURCES
            backends/tbc/CompilationStatisticsTest.cpp
            backends/tbc/TBCNirLoweringShapeTest.cpp)
endif ()

if (ENABLE_C_BACKEND)
    list(APPEND NAUTILUS_EXECUTION_TEST_SOURCES
            backends/cpp/CPPOptimizationLevelTest.cpp
            backends/cpp/CPPTempFileTest.cpp)
endif ()

if (ENABLE_ASMJIT_BACKEND)
    list(APPEND NAUTILUS_EXECUTION_TEST_SOURCES
            backends/asmjit/ConcurrentExecutionTest.cpp
            backends/asmjit/ProfilingSymbolsTest.cpp)
endif ()

if (ENABLE_MLIR_BACKEND)
    list(APPEND NAUTILUS_EXECUTION_TEST_SOURCES
            ABIExtensionAttributeTest.cpp
            ArtifactTest.cpp
            DebugInfoExecutionTest.cpp
            PerfJitDumpExecutionTest.cpp)
endif ()

# NOT listed: BitIntrinsicExecutionTest.cpp. It is written against a bit
# intrinsic API (popcount / countl_zero / byteswap / rotl / rotr on val<T>) and
# a BitIntrinsicFunctions.hpp that Nautilus does not have -- unlike
# val_memcpy.hpp, no val_bit.hpp was ever added. Building it needs that feature
# first, not a source-list entry.

add_executable(nautilus-execution-tests ${NAUTILUS_EXECUTION_TEST_SOURCES})
# issue384_traceFollowDesync loops over a plain int, which traces only if the compiler unrolls the loop (NAUT-T001
# otherwise): Clang needs -O3 for that, and sanitizer builds use -O1.
set_source_files_properties(ExecutionTest.cpp PROPERTIES COMPILE_OPTIONS "$<$<CONFIG:Release>:-O3>")
# images and artifacts of released versions, which every later build loads (D12, M5.9)
set_source_files_properties(CompatTest.cpp PROPERTIES COMPILE_DEFINITIONS
        NAUTILUS_COMPAT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../nir-tests/compat")

target_link_libraries(nautilus-execution-tests PUBLIC nautilus Catch2::Catch2WithMain nautilus-sanitizer-suppressions)
# the recorded 0.3 baselines (M1.10), which the attribute inference of the conversion is compared with
target_compile_definitions(nautilus-execution-tests PRIVATE
        NAUTILUS_BASELINES_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../baselines/0.3")
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-execution-tests PRIVATE spdlog::spdlog)
endif ()
target_include_directories(nautilus-execution-tests PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../common>
        $<INSTALL_INTERFACE:src/nautilus/>)
target_include_directories(nautilus-execution-tests PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../src/>
)

# native payloads are used by the build that made them only, which is recognised by its build id (07 §2.2)
if (NOT APPLE)
    target_link_options(nautilus-execution-tests PRIVATE -Wl,--build-id)
endif ()

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)

catch_discover_tests(nautilus-execution-tests EXTRA_ARGS --allow-running-no-tests)

# Save in one process, load in another (07 §6, M5.1): the helper starts itself as the second process, so the module is
# loaded under a new process token and a new address space layout. It needs a build id to name the thunks and the
# destructors of the portable module (the mode 2 pointers).
if (ENABLE_TRACING AND ENABLE_COMPILER AND UNIX)
    add_executable(nautilus-image-roundtrip ImageRoundTrip.cpp)
    target_link_libraries(nautilus-image-roundtrip PRIVATE nautilus)
    if (ENABLE_LOGGING)
        target_link_libraries(nautilus-image-roundtrip PRIVATE spdlog::spdlog)
    endif ()
    if (NOT APPLE)
        target_link_options(nautilus-image-roundtrip PRIVATE -Wl,--build-id)
    endif ()
    add_test(NAME image-roundtrip-fresh-process
            COMMAND nautilus-image-roundtrip selftest ${CMAKE_CURRENT_BINARY_DIR}/image-roundtrip)
endif ()

if (ENABLE_TRACING)
    if (CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        # using Clang
        add_executable(nautilus-tracing-tests
                TracingTest.cpp
        )

        target_include_directories(nautilus-tracing-tests PRIVATE
                $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../common>
                $<INSTALL_INTERFACE:src/nautilus/>)

        target_include_directories(nautilus-tracing-tests PRIVATE
                $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../../src>
                $<INSTALL_INTERFACE:src/nautilus/>)

        target_link_libraries(nautilus-tracing-tests PUBLIC nautilus Catch2::Catch2WithMain nautilus-sanitizer-suppressions)
        list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
        catch_discover_tests(nautilus-tracing-tests EXTRA_ARGS --allow-running-no-tests)
    else ()
        message(WARNING "Tracing Tests are only available on clang-based compilers!")
    endif ()
endif ()
