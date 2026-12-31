cmake_dependent_option(ENABLE_CUDA_BACKEND "Enable the CUDA GPU backend" ON "ENABLE_GPU_PLUGIN" OFF)
cmake_dependent_option(ENABLE_METAL_BACKEND "Enable the Apple Metal GPU backend" ON "ENABLE_GPU_PLUGIN" OFF)

configure_file(
        ${CMAKE_CURRENT_SOURCE_DIR}/include/nautilus/gpu/config.hpp.in
        ${CMAKE_CURRENT_BINARY_DIR}/include/nautilus/gpu/config.hpp
)

add_library(nautilus-gpu)

set(GPU_SOURCES
        src/gpu.cpp
        src/codegen/DeviceBuiltins.cpp
        src/codegen/DeviceEmitter.cpp
        src/codegen/Structurizer.cpp
        src/partition/DeviceProgram.cpp
        src/partition/GpuPartition.cpp
        src/runtime/Emulator.cpp
        src/runtime/Fiber.cpp
        src/runtime/HostArrays.cpp
        src/runtime/Runtime.cpp
)

target_sources(nautilus-gpu PRIVATE ${GPU_SOURCES})

# the C API of the plugin, nautilus/c/gpu.h, for libnautilus-c (NAUTILUS_C_API_PLUGINS)
if (TARGET nautilus-c-api)
    nautilus_plugin_c_api(nautilus-gpu src/GpuCApi.cpp)
endif ()

# The CUDA driver and NVRTC are loaded at run time, so the backend builds without a CUDA toolkit.
if (ENABLE_CUDA_BACKEND)
    target_sources(nautilus-gpu PRIVATE src/runtime/CudaApi.cpp src/runtime/CudaRuntime.cpp)
    target_link_libraries(nautilus-gpu PRIVATE ${CMAKE_DL_LIBS})
endif ()

# Elsewhere than on macOS, ENABLE_METAL_BACKEND generates Metal code (gpu.codegenOnly) but has no device.
if (ENABLE_METAL_BACKEND AND APPLE)
    target_sources(nautilus-gpu PRIVATE src/runtime/MetalRuntime.mm)
    set_source_files_properties(src/runtime/MetalRuntime.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
    target_link_libraries(nautilus-gpu PRIVATE "-framework Foundation" "-framework Metal")
endif ()

target_include_directories(nautilus-gpu PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/include>
        $<INSTALL_INTERFACE:include/>)

target_include_directories(nautilus-gpu PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/nautilus/src>)

target_link_libraries(nautilus-gpu PUBLIC nautilus)
target_link_libraries(nautilus-gpu PRIVATE fmt::fmt)
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-gpu PRIVATE spdlog::spdlog)
endif ()

if (ENABLE_TESTS)
    if (TARGET nautilus-std)
        add_subdirectory(test)
    else ()
        message(STATUS "The tests of the GPU plugin call the mathematical functions of ENABLE_STD_PLUGIN; skipping them")
    endif ()
endif ()

# Install rules: register nautilus-gpu in the same export set used by the
# core nautilus library so that `find_package(nautilus)` exposes this plugin
# as `nautilus::nautilus-gpu`.
include(GNUInstallDirs)
add_library(${PROJECT_NAME}::nautilus-gpu ALIAS nautilus-gpu)

install(
        TARGETS nautilus-gpu
        EXPORT ${PROJECT_NAME}-config
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/include/nautilus/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nautilus)

# The configured config.hpp is generated into the build tree and is part of
# the public API surface of the GPU plugin.
install(DIRECTORY ${CMAKE_CURRENT_BINARY_DIR}/include/nautilus/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nautilus)
