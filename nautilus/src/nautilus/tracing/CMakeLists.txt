
if (ENABLE_TRACING)
    add_subdirectory(tag)
    add_subdirectory(symbolic_execution)
    add_subdirectory(phases)
    add_subdirectory(exceptions)
    add_source_files(nautilus
            Block.cpp
            ConstantBranches.cpp
            CopyAttribution.cpp
            ExecutionTrace.cpp
            TracingUtil.cpp
            TraceContext.cpp
            FunctionNameCache.cpp
            TraceOperation.cpp
            Snapshot.cpp)
endif ()
