include(CTest)

add_executable(nautilus-cache-tests
        CacheTest.cpp
        StorageTest.cpp)
target_link_libraries(nautilus-cache-tests PRIVATE nautilus-cache Catch2::Catch2WithMain nautilus-sanitizer-suppressions)
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-cache-tests PRIVATE spdlog::spdlog)
endif ()
target_include_directories(nautilus-cache-tests PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../src>
        $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/src>
        $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/test/common>)
if (ENABLE_TRACING)
    # the C API of the plugin
    target_sources(nautilus-cache-tests PRIVATE CApiHeader.c CApiTest.cpp)
    set_source_files_properties(CApiHeader.c PROPERTIES
            LANGUAGE C
            COMPILE_OPTIONS "-std=c11;-Wall;-Wextra;-Wpedantic;-Werror")
    target_include_directories(nautilus-cache-tests PRIVATE ${PROJECT_SOURCE_DIR}/nautilus/test/c-api-tests)
endif ()
# native payloads are used by the build that made them only, which is recognised by its build id (07 §2.2)
if (NOT APPLE)
    target_link_options(nautilus-cache-tests PRIVATE -Wl,--build-id)
endif ()

if (TARGET nautilus-gpu)
    # static initializers register the operations and the pass of a plugin: only this file may link the GPU plugin, so
    # that the other tests run without it
    add_executable(nautilus-cache-gpu-tests GpuCacheTest.cpp)
    target_link_libraries(nautilus-cache-gpu-tests PRIVATE nautilus-cache nautilus-gpu Catch2::Catch2WithMain
            nautilus-sanitizer-suppressions)
    if (ENABLE_LOGGING)
        target_link_libraries(nautilus-cache-gpu-tests PRIVATE spdlog::spdlog)
    endif ()
    if (NOT APPLE)
        target_link_options(nautilus-cache-gpu-tests PRIVATE -Wl,--build-id)
    endif ()
endif ()

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(Catch)
if (TARGET nautilus-cache-gpu-tests)
    catch_discover_tests(nautilus-cache-gpu-tests EXTRA_ARGS --allow-running-no-tests)
endif ()
catch_discover_tests(nautilus-cache-tests EXTRA_ARGS --allow-running-no-tests)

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
