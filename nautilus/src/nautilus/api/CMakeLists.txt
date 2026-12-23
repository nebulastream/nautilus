add_source_files(nautilus val_memcpy.cpp)

if (ENABLE_TRACING)
    add_subdirectory(c)
endif ()
