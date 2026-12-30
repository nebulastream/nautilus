add_source_files(nautilus FlatTrace.cpp NirTracer.cpp NirTracerCalls.cpp NirTracerDiagnostics.cpp NirTracerEmission.cpp
        ModuleRecorder.cpp TypeMapping.cpp)
if (NAUTILUS_RECORD_ONLY)
    target_compile_definitions(nautilus PUBLIC NAUTILUS_RECORD_ONLY)
    add_source_files(nautilus NirTracerRecordOnly.cpp)
else ()
    add_source_files(nautilus NirTracerBranches.cpp NirTracerScopes.cpp NirTracerSession.cpp)
endif ()
