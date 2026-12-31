
if (ENABLE_TRACING)
    add_subdirectory(tag)
    add_subdirectory(exceptions)
    add_subdirectory(nir)
    add_source_files(nautilus
            CopyAttribution.cpp
            OperandSkip.cpp
            SourceLocations.cpp
            TracingDiagnostics.cpp
            TracingUtil.cpp
            FunctionNameCache.cpp
            Snapshot.cpp)
endif ()
