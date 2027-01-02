add_source_files(nautilus ExplicitTracer.cpp FlatTrace.cpp ModuleRecorder.cpp NirTracer.cpp NirTracerEmission.cpp
        ScopeTracer.cpp ScopeTracerCalls.cpp ScopeTracerOperations.cpp ScopeTracerShortCircuit.cpp TracingSession.cpp
        TypeMapping.cpp)
if (ENABLE_IMPLICIT_TRACING)
    # the tracer of native branches: what runs a function again, follows a recording and merges with it
    add_source_files(nautilus FlatTraceReplay.cpp ImplicitTracer.cpp ImplicitTracerCheck.cpp PathPlan.cpp)
endif ()
