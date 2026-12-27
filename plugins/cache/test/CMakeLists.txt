nautilus_add_test(nautilus-cache-tests C_API BUILD_ID LIBRARIES nautilus-cache
        INCLUDES ${CMAKE_CURRENT_SOURCE_DIR}/../src
        SOURCES CacheTest.cpp StorageTest.cpp WriterTest.cpp)

# native code is stored on Linux x86-64 only: elsewhere the binary would have no test, which ctest reports as a failure
if (TARGET nautilus-inlining AND ENABLE_MLIR_BACKEND AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
        AND NOT CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64|ARM64")
    # plugins that make the code depend on a native function itself; a binary of its own for the same reason as below
    nautilus_add_test(nautilus-cache-plugin-tests INLINE BUILD_ID LIBRARIES nautilus-cache nautilus-inlining
            SOURCES PluginCacheTest.cpp)
    # the test registers a handler of the MLIR backend, which is written against MLIR
    find_package(MLIR REQUIRED CONFIG)
    target_include_directories(nautilus-cache-plugin-tests SYSTEM PRIVATE ${MLIR_INCLUDE_DIRS} ${LLVM_INCLUDE_DIRS})
endif ()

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

# The application is rebuilt with other traced functions, but the caller's key stays the same: once in the executable,
# which has no build id, so that its content identifies it, and once in a shared library that the executable loads.
foreach (factor 2 3)
    add_executable(nautilus-cache-application-${factor} RebuiltApplication.cpp)
    target_compile_definitions(nautilus-cache-application-${factor} PRIVATE FACTOR=${factor})
    target_link_libraries(nautilus-cache-application-${factor} PRIVATE nautilus-cache nautilus-sanitizer-suppressions
            ${CMAKE_DL_LIBS})
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        target_link_options(nautilus-cache-application-${factor} PRIVATE -Wl,--build-id=none)
        set_target_properties(nautilus-cache-application-${factor} PROPERTIES ENABLE_EXPORTS ON)

        # uses the Nautilus in the executable, so it has the compile options of the library but does not link it
        add_library(nautilus-cache-traced-${factor} MODULE TracedLibrary.cpp)
        target_compile_definitions(nautilus-cache-traced-${factor} PRIVATE FACTOR=${factor}
                $<TARGET_PROPERTY:nautilus,INTERFACE_COMPILE_DEFINITIONS>)
        target_include_directories(nautilus-cache-traced-${factor} PRIVATE
                $<TARGET_PROPERTY:nautilus,INTERFACE_INCLUDE_DIRECTORIES>)
        target_link_options(nautilus-cache-traced-${factor} PRIVATE -Wl,--build-id)
        list(APPEND TRACED_LIBRARIES -DLIBRARY${factor}=$<TARGET_FILE:nautilus-cache-traced-${factor}>)
    endif ()
endforeach ()
add_test(NAME cache-rebuilt-application
        COMMAND ${CMAKE_COMMAND} -DAPPLICATION2=$<TARGET_FILE:nautilus-cache-application-2>
        -DAPPLICATION3=$<TARGET_FILE:nautilus-cache-application-3> ${TRACED_LIBRARIES}
        -DDIRECTORY=${CMAKE_CURRENT_BINARY_DIR}/cache-rebuilt
        -P ${CMAKE_CURRENT_SOURCE_DIR}/RebuiltApplication.cmake)
