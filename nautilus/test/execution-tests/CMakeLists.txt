set(NAUTILUS_EXECUTION_TEST_SOURCES
        ArithmeticEdgeCaseTest.cpp
        ArithmeticSemanticsTest.cpp
        backends/asmjit/AsmJitLoweringModeTest.cpp
        backends/asmjit/PostRAPeepholeTest.cpp
        backends/tbc/TBCDispatchModeTest.cpp
        backends/tbc/TBCJitModeTest.cpp
        backends/tbc/TBCJitWhiteBoxTest.cpp
        backends/tbc/TBCMemoryOffsetTest.cpp
        BoolOperatorExecutionTest.cpp
        CallArgumentExecutionTest.cpp
        CallBaseClassExecutionTest.cpp
        CallConversionExecutionTest.cpp
        CalleeConformanceTest.cpp
        CastEdgeCaseTest.cpp
        CompatTest.cpp
        CompoundAssignmentExecutionTest.cpp
        CompilationStatisticsTest.cpp
        DeclaredEffectsTest.cpp
        ConditionExecutionTest.cpp
        ConcurrentCompilationTest.cpp
        DumpHelperTest.cpp
        ExplicitControlFlowTest.cpp
        ExtensionTypeTest.cpp
        ElementAssignmentExecutionTest.cpp
        ElementReferenceExecutionTest.cpp
        ElementReferenceWideExecutionTest.cpp
        ElementUsageExecutionTest.cpp
        EnumCallExecutionTest.cpp
        EnumConversionExecutionTest.cpp
        EnumExecutionTest.cpp
        EnumMemoryExecutionTest.cpp
        EnumUnscopedExecutionTest.cpp
        FunctionPtrEdgeCaseTest.cpp
        IncrementExecutionTest.cpp
        LiteralOperandExecutionTest.cpp
        NoThrowInferenceIntegrationTest.cpp
        OptionalPassesTest.cpp
        MemoryIntrinsicSizeTest.cpp
        MixedTypesExecutionTest.cpp
        ModuleExplainTest.cpp
        ModuleImageTest.cpp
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
        PointerLoadStoreExecutionTest.cpp
        PointerOperatorExecutionTest.cpp
        RegionTest.cpp
        RemovedOptionsTest.cpp
        SelectEdgeCaseTest.cpp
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

nautilus_add_test(nautilus-execution-tests SOURCES ${NAUTILUS_EXECUTION_TEST_SOURCES})
# images and artifacts of released versions, which every later build loads (D12, M5.9)
set_source_files_properties(CompatTest.cpp PROPERTIES COMPILE_DEFINITIONS
        NAUTILUS_COMPAT_DIR="${CMAKE_CURRENT_SOURCE_DIR}/../nir-tests/compat")

# native payloads are used by the build that made them only, which is recognised by its build id (07 §2.2)
if (NOT APPLE)
    target_link_options(nautilus-execution-tests PRIVATE -Wl,--build-id)
endif ()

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
