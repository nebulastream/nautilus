# nautilus-cache: reuse of compiled modules in memory and on disk (docs/cache-plugin.md).
include(GNUInstallDirs)

add_library(nautilus-cache)
target_sources(nautilus-cache PRIVATE
        src/Cache.cpp
        src/CachingCompiler.cpp
        src/Keys.cpp
        src/Storage.cpp
        src/Writer.cpp)

if (ENABLE_TRACING)
    target_sources(nautilus-cache PRIVATE src/CacheCApi.cpp)
endif ()

target_include_directories(nautilus-cache PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/>)
# the plugin implements an interface of the compiler, and reads and writes images with the code of the core
target_include_directories(nautilus-cache PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/src>)

target_link_libraries(nautilus-cache PUBLIC nautilus)
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-cache PRIVATE spdlog::spdlog)
endif ()

add_library(${PROJECT_NAME}::nautilus-cache ALIAS nautilus-cache)

if (ENABLE_TESTS)
    add_subdirectory(test)
endif ()

install(TARGETS nautilus-cache
        EXPORT ${PROJECT_NAME}-config
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/include/nautilus/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nautilus)
