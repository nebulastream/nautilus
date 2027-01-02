nautilus_add_test(nautilus-tracing-unit-tests SOURCES
        AliveVariableHashTest.cpp
        ArenaTest.cpp
        ChunkPoolTest.cpp
        ConstantConditionTest.cpp
        FlatTraceTest.cpp
        ForEachTraceTest.cpp
        ForTraceTest.cpp
        NirTracerFrontendTest.cpp
        NirTracerPointersTest.cpp
        NirTracerTest.cpp
        PathExplorerTest.cpp
        StaticForTraceTest.cpp
        TagRecorderTest.cpp
        TracingReportTest.cpp
        EXPLICIT
        AliveVariableHashTest.cpp
        ArenaTest.cpp
        ChunkPoolTest.cpp
        ConstantConditionTest.cpp
        FlatTraceTest.cpp
        ForTraceTest.cpp
        NirTracerFrontendTest.cpp
        TagRecorderTest.cpp
)
# "Operations have source locations" looks for lines of its own file.
set_source_files_properties(TracingReportTest.cpp PROPERTIES COMPILE_OPTIONS -g1)

# These tests compare the tags of one call in the source, which an optimizer may duplicate.
set_source_files_properties(TagRecorderTest.cpp PROPERTIES COMPILE_OPTIONS -O0)

# The allocation counter of the direct NIR tracer. Its own executable, because it replaces the global operator new,
# which the address and thread sanitizers define themselves: it is not built under them.
if (ENABLE_IMPLICIT_TRACING AND NOT ENABLE_ADDRESS_SANITIZER AND NOT ENABLE_THREAD_SANITIZER)
    nautilus_add_test(nautilus-nir-tracer-allocation-tests SOURCES NirTracerAllocationTest.cpp AllocationCounter.cpp)
endif ()
