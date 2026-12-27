nautilus_add_test(nautilus-cache-tests C_API BUILD_ID LIBRARIES nautilus-cache
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src
        SOURCES CacheTest.cpp StorageTest.cpp)

if (TARGET nautilus-gpu)
    # static initializers register the operations and the pass of a plugin: only this file may link the GPU plugin, so
    # that the other tests run without it
    nautilus_add_test(nautilus-cache-gpu-tests BUILD_ID LIBRARIES nautilus-cache nautilus-gpu
            SOURCES GpuCacheTest.cpp)
endif ()

# two processes, one directory: the second finds before tracing what the first has stored, at other addresses
add_executable(nautilus-cache-processes CacheProcesses.cpp)
target_link_libraries(nautilus-cache-processes PRIVATE nautilus-cache nautilus-sanitizer-suppressions)
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-cache-processes PRIVATE spdlog::spdlog)
endif ()
if (NOT APPLE)
    target_link_options(nautilus-cache-processes PRIVATE -Wl,--build-id)
endif ()
add_test(NAME cache-fresh-processes
        COMMAND nautilus-cache-processes selftest ${CMAKE_CURRENT_BINARY_DIR}/cache-processes)
