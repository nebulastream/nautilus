
add_library(nautilus)

if (ENABLE_TESTS)
    # set path to test dir
    set(TEST_DATA_FOLDER "${CMAKE_CURRENT_SOURCE_DIR}/test/data/")
endif ()
# create config file with all compile time options
# The libffi closure path is selected by the ENABLE_FFI_CLOSURES option but exposed to
# source as NAUTILUS_FFI_CLOSURES; mirror the value so #cmakedefine emits the define.
set(NAUTILUS_FFI_CLOSURES ${ENABLE_FFI_CLOSURES})
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/include/nautilus/common/config.h.in ${CMAKE_CURRENT_BINARY_DIR}/include/nautilus/config.hpp)

add_subdirectory(src)
add_subdirectory(${PROJECT_SOURCE_DIR}/tools/nir-opt ${CMAKE_CURRENT_BINARY_DIR}/tools/nir-opt)

get_source(nautilus NAUTILUS_SOURCE_FILES)

# Add Library
# nautilus tracing requires frame-pointers
target_compile_options(nautilus INTERFACE -fno-omit-frame-pointer)
if (EMSCRIPTEN)
    # what every program with Nautilus needs: its exceptions, and more than the 64 KB of stack that are the default
    target_compile_options(nautilus INTERFACE -fwasm-exceptions)
    target_link_options(nautilus INTERFACE -fwasm-exceptions -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=1MB)
endif ()
target_sources(nautilus PRIVATE ${NAUTILUS_SOURCE_FILES})
target_include_directories(nautilus PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/nautilus/>)

target_include_directories(nautilus PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:include/>)

target_include_directories(nautilus PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<INSTALL_INTERFACE:src/nautilus/>)

set_target_properties(nautilus PROPERTIES
        VERSION ${PROJECT_VERSION}
        SOVERSION 1
        EXPORT_NAME nautilus
)

target_link_libraries(nautilus PRIVATE fmt::fmt)
# the extension registry lives in nautilus-nir; plugins register their intrinsics into the one instance in nautilus
target_link_libraries(nautilus PUBLIC nautilus-nir)

if (ENABLE_LOGGING)
    target_link_libraries(nautilus PRIVATE spdlog::spdlog)
endif ()

if (ENABLE_STACKTRACE)
    # Add Backward to your target (either Backward::Interface, Backward::Object, or Backward::Backward)
    target_link_libraries(nautilus PRIVATE Backward::Interface)
endif ()

if (ENABLE_TBC_BACKEND)
    # tools/nir-run links the library, so it is added after the target is complete
    add_subdirectory(${PROJECT_SOURCE_DIR}/tools/nir-run ${CMAKE_CURRENT_BINARY_DIR}/tools/nir-run)
endif ()

if (ENABLE_TESTS)
    enable_testing()
    add_subdirectory(test)
endif ()

if (ENABLE_FUZZING OR ENABLE_FUZZER_REPLAY)
    add_subdirectory(test/fuzz)
endif ()

# Handle CMake Install
include(GNUInstallDirs)
add_library(${PROJECT_NAME}::nautilus ALIAS nautilus)

list(APPEND EXPORT_TARGETS nautilus-nir)

if (ENABLE_TBC_BACKEND AND NOT ENABLE_FFI_CLOSURES AND TARGET dyncallback_s)
    list(APPEND EXPORT_TARGETS dyncallback_s)
endif ()

if (ENABLE_C_API_SHARED_LIBRARY)
    # libnautilus-c: the C API as one shared library with nautilus linked in statically. It exports the nautilus_*
    # functions and nothing else, so that a binding links one artifact and no C++ or LLVM symbol leaks into its process.
    # The sources are compiled into it, not taken from the archive, where nothing would refer to them.
    set(NAUTILUS_C_API_SOURCES
            src/nautilus/api/c/CommonCApi.cpp
            src/nautilus/api/c/BuilderCApi.cpp
            src/nautilus/api/c/CallAdapters.cpp
            src/nautilus/api/c/EngineCApi.cpp
            src/nautilus/api/c/ImageCApi.cpp
            src/nautilus/api/c/IrCApi.cpp)
    if (EMSCRIPTEN)
        # WebAssembly has no shared libraries to load; what a binding uses is a module: nautilus-c.mjs and nautilus-c.wasm
        add_executable(nautilus-c ${NAUTILUS_C_API_SOURCES})
        set_target_properties(nautilus-c PROPERTIES SUFFIX ".mjs")
        target_link_options(nautilus-c PRIVATE
                --no-entry -sMODULARIZE=1 -sEXPORT_ES6=1 -sEXPORT_NAME=createNautilus
                # to pass strings and structs, and to give JavaScript functions to nautilus_build_call_native()
                -sEXPORTED_FUNCTIONS=_malloc,_free
                -sEXPORTED_RUNTIME_METHODS=addFunction,removeFunction,HEAPU8,HEAP32,HEAPU32,HEAP64,HEAPU64,HEAPF32,HEAPF64)
    else ()
        add_library(nautilus-c SHARED ${NAUTILUS_C_API_SOURCES})
    endif ()
    target_include_directories(nautilus-c PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(nautilus-c PRIVATE nautilus fmt::fmt)
    if (ENABLE_SIMD_PLUGIN)
        # `simd.vectorize`, and modules with vector operations
        target_link_libraries(nautilus-c PRIVATE nautilus-simd-registered)
    endif ()
    if (ENABLE_LOGGING)
        target_link_libraries(nautilus-c PRIVATE spdlog::spdlog)
    endif ()
    target_compile_definitions(nautilus-c PRIVATE NAUTILUS_C_API_BUILD)
    set_target_properties(nautilus-c PROPERTIES
            CXX_VISIBILITY_PRESET hidden
            VISIBILITY_INLINES_HIDDEN ON)
    if (NOT EMSCRIPTEN)
        set_target_properties(nautilus-c PROPERTIES VERSION ${PROJECT_VERSION} SOVERSION 0)
    endif ()
    if (EMSCRIPTEN)
        # NAUTILUS_C_API exports the functions (nautilus/c/common.h)
        install(FILES $<TARGET_FILE_DIR:nautilus-c>/nautilus-c.wasm DESTINATION ${CMAKE_INSTALL_BINDIR})
    elseif (APPLE)
        target_link_options(nautilus-c PRIVATE
                "LINKER:-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/src/nautilus/api/c/exports.txt")
    elseif (UNIX)
        target_link_options(nautilus-c PRIVATE
                "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/src/nautilus/api/c/exports.map"
                "LINKER:--exclude-libs,ALL"
                # by which the cache plugin recognises the native code of this build
                "LINKER:--build-id")
    endif ()
    install(TARGETS nautilus-c
            LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
            RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif ()

# No PUBLIC_HEADER DESTINATION: it would apply to every target in this call,
# and fmt sets PUBLIC_HEADER with relative paths that CMake resolves against
# this dir (not fmt's source dir), which breaks `cmake --install`. Nautilus's
# headers are installed via the install(DIRECTORY ...) calls below instead.
install(
        TARGETS nautilus ${EXPORT_TARGETS}
        EXPORT ${PROJECT_NAME}-config
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(
        EXPORT ${PROJECT_NAME}-config
        FILE ${PROJECT_NAME}-targets.cmake
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}"
        NAMESPACE "${PROJECT_NAME}::"
)

# The package config loads the external packages the exported targets link
# against (e.g. Threads::Threads, used by spdlog) before including the targets.
include(CMakePackageConfigHelpers)
if (ENABLE_LOGGING AND USE_EXTERNAL_SPDLOG)
    set(NAUTILUS_EXPORT_EXTERNAL_SPDLOG ON)
else ()
    set(NAUTILUS_EXPORT_EXTERNAL_SPDLOG OFF)
endif ()
set(NAUTILUS_EXPORT_FFI OFF)
if (TARGET nautilus::ffi)
    set(NAUTILUS_EXPORT_FFI ON)
endif ()
configure_package_config_file(
        ${PROJECT_SOURCE_DIR}/cmake/nautilusConfig.cmake.in
        ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}-config.cmake
        INSTALL_DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}"
)
write_basic_package_version_file(
        ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}-config-version.cmake
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMinorVersion
)
install(FILES
        ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}-config.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/${PROJECT_NAME}-config-version.cmake
        DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}"
)
if (NAUTILUS_EXPORT_FFI)
    install(FILES ${PROJECT_SOURCE_DIR}/cmake/FindNautilusFFI.cmake
            DESTINATION "${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME}")
endif ()

install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/include/${PROJECT_NAME}/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME})

# Install config.hpp
install(DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/include/${PROJECT_NAME}/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/${PROJECT_NAME})
