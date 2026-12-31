# nautilus-c-api: building, compiling and calling functions from C (docs/c-api.md), on the recorder of the core
# (nautilus/tracing/nir/ModuleRecorder.hpp). shared/ makes libnautilus-c of it.
include(GNUInstallDirs)

add_library(nautilus-c-api)
target_sources(nautilus-c-api PRIVATE
        src/CommonCApi.cpp
        src/AotCApi.cpp
        src/BuilderCApi.cpp
        src/CallAdapters.cpp
        src/EngineCApi.cpp
        src/ImageCApi.cpp
        src/IrCApi.cpp)

target_include_directories(nautilus-c-api PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/>)
target_include_directories(nautilus-c-api PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/src>)

target_link_libraries(nautilus-c-api PUBLIC nautilus)
target_link_libraries(nautilus-c-api PRIVATE fmt::fmt)
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-c-api PRIVATE spdlog::spdlog)
endif ()

add_library(${PROJECT_NAME}::nautilus-c-api ALIAS nautilus-c-api)

# nautilus_plugin_c_api(<target> <source>...): the C API of another plugin, nautilus/c/<plugin>.h, if there is one to
# add it to. The sources use CApiInternal.hpp and EngineInternal.hpp.
function(nautilus_plugin_c_api target)
    target_sources(${target} PRIVATE ${ARGN})
    target_link_libraries(${target} PUBLIC nautilus-c-api)
    target_include_directories(${target} PRIVATE
            $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/plugins/c-api/src>
            $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/src>)
endfunction()

# (as WebAssembly, plugins/wasm/engine/test runs them)
if (ENABLE_TESTS AND NOT EMSCRIPTEN)
    add_subdirectory(test)
endif ()

install(TARGETS nautilus-c-api
        EXPORT ${PROJECT_NAME}-config
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/include/nautilus/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nautilus)
