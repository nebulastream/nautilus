include(CTest)
include(Catch)
set(NAUTILUS_EXECUTION_TEST_SOURCES
        ExecutionTest.cpp
        ArithmeticSemanticsTest.cpp
        backends/asmjit/AsmJitLoweringModeTest.cpp
        backends/asmjit/PostRAPeepholeTest.cpp
        backends/tbc/TBCDispatchModeTest.cpp
        backends/tbc/TBCJitModeTest.cpp
        backends/tbc/TBCJitWhiteBoxTest.cpp
        backends/tbc/TBCMemoryOffsetTest.cpp
        BoolExecutionTest.cpp
        CalleeConformanceTest.cpp
        CastExecutionTest.cpp
        NarrowCallArgumentTest.cpp
        CompilationStatisticsTest.cpp
        DeclaredEffectsTest.cpp
        DivisionFoldingExecutionTest.cpp
        ConcurrentCompilationTest.cpp
        ConcurrentExecutionTest.cpp
        DumpHelperTest.cpp
        ExplicitControlFlowTest.cpp
        FunctionPtrExecutionTest.cpp
		InvokeExceptionExecutionTest.cpp
        LiteralOperandExecutionTest.cpp
        ManyLiveValuesExecutionTest.cpp
        NoThrowInferenceIntegrationTest.cpp
        OptionalPassesTest.cpp
        MemoryIntrinsicExecutionTest.cpp
        ModuleExplainTest.cpp
        ModuleImageTest.cpp
        ModuleLifecycleTest.cpp
        ModuleLinkingTest.cpp
        ModuleRegistryTest.cpp
        ModuleTest.cpp
        PassPipelineTest.cpp
        TieredCompilationTest.cpp
        TracingDiagnosticsTest.cpp
        TracingFrontendTest.cpp
        PromotionServiceTest.cpp
        ArenaMemoryTest.cpp
        PointerExecutionTest.cpp
        RegionTest.cpp
        SelectExecutionTest.cpp
        ShiftExecutionTest.cpp
)

if (ENABLE_TBC_BACKEND)
    list(APPEND NAUTILUS_EXECUTION_TEST_SOURCES
            backends/tbc/CompilationStatisticsTest.cpp
            backends/tbc/TBCNirLoweringShapeTest.cpp)
endif ()

if (ENABLE_C_BACKEND)
    list(APPEND NAUTILUS_EXECUTION_TEST_SOURCES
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
            DebugInfoExecutionTest.cpp
            PerfJitDumpExecutionTest.cpp)
endif ()

# NOT listed: BitIntrinsicExecutionTest.cpp. It is written against a bit
# intrinsic API (popcount / countl_zero / byteswap / rotl / rotr on val<T>) and
# a BitIntrinsicFunctions.hpp that Nautilus does not have -- unlike
# val_memcpy.hpp, no val_bit.hpp was ever added. Building it needs that feature
# first, not a source-list entry.

add_executable(nautilus-execution-tests ${NAUTILUS_EXECUTION_TEST_SOURCES})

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

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)

catch_discover_tests(nautilus-execution-tests EXTRA_ARGS --allow-running-no-tests)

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
