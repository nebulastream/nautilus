nautilus_add_test(nautilus-tracing-unit-tests SOURCES
        AliveVariableHashTest.cpp
        ArenaTest.cpp
        ChunkPoolTest.cpp
        FlatTraceTest.cpp
        NirTracerFrontendTest.cpp
        NirTracerPointersTest.cpp
        NirTracerTest.cpp
        TracingReportTest.cpp
        TrieTest.cpp
)
# "Operations have source locations" looks for lines of its own file.
set_source_files_properties(TracingReportTest.cpp PROPERTIES COMPILE_OPTIONS -g1)

# The allocation counter of the direct NIR tracer. Its own executable, because it replaces the global operator new,
# which the address and thread sanitizers define themselves: it is not built under them.
if (NOT ENABLE_ADDRESS_SANITIZER AND NOT ENABLE_THREAD_SANITIZER)
    nautilus_add_test(nautilus-nir-tracer-allocation-tests SOURCES NirTracerAllocationTest.cpp AllocationCounter.cpp)
endif ()
