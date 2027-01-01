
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
# The tracer tells operations apart by their call stack (docs/tracing.md, "Compiler Flags"). It walks the frame pointers,
# and the calls on both sides of a branch have to stay two calls with return addresses of their own.
target_compile_options(nautilus INTERFACE
        -fno-omit-frame-pointer
        $<$<COMPILE_LANGUAGE:CXX>:-fno-optimize-sibling-calls>
        $<$<COMPILE_LANG_AND_ID:CXX,GNU>:-fno-crossjumping>
        "$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>:SHELL:-mllvm -enable-tail-merge=false>"
        "$<$<COMPILE_LANG_AND_ID:CXX,Clang,AppleClang>:SHELL:-mllvm -simplifycfg-sink-common=false>")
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
