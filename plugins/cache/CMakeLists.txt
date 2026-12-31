# nautilus-cache: reuse of compiled modules in memory and on disk (docs/cache-plugin.md).
include(GNUInstallDirs)

add_library(nautilus-cache)
target_sources(nautilus-cache PRIVATE
        src/Cache.cpp
        src/CachingCompiler.cpp
        src/Keys.cpp
        src/Storage.cpp
        src/Writer.cpp)

if (TARGET nautilus-c-api)
    nautilus_plugin_c_api(nautilus-cache src/CacheCApi.cpp)
endif ()

# The identity of the source that generates and loads native code, for `engine.cache.acrossBuilds`. It is made again
# whenever one of the files changes, so that code of an older Nautilus is never taken for that of this one.
set(NAUTILUS_CACHE_SOURCE_ROOTS nautilus/src nautilus/include plugins)
set(NAUTILUS_CACHE_SOURCE_FILES "")
foreach (root IN LISTS NAUTILUS_CACHE_SOURCE_ROOTS)
    file(GLOB_RECURSE files CONFIGURE_DEPENDS LIST_DIRECTORIES false
            ${nautilus_SOURCE_DIR}/${root}/*.cpp ${nautilus_SOURCE_DIR}/${root}/*.hpp ${nautilus_SOURCE_DIR}/${root}/*.h
            ${nautilus_SOURCE_DIR}/${root}/*.inc ${nautilus_SOURCE_DIR}/${root}/*.def)
    list(FILTER files EXCLUDE REGEX "/test/")
    list(APPEND NAUTILUS_CACHE_SOURCE_FILES ${files})
endforeach ()
set(NAUTILUS_CACHE_SOURCE_IDENTITY ${CMAKE_CURRENT_BINARY_DIR}/SourceIdentity.cpp)
add_custom_command(OUTPUT ${NAUTILUS_CACHE_SOURCE_IDENTITY}
        COMMAND ${CMAKE_COMMAND} -DBASE=${nautilus_SOURCE_DIR} "-DROOTS=${NAUTILUS_CACHE_SOURCE_ROOTS}"
        -DOUTPUT=${NAUTILUS_CACHE_SOURCE_IDENTITY} -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/SourceIdentity.cmake
        DEPENDS ${NAUTILUS_CACHE_SOURCE_FILES} ${CMAKE_CURRENT_SOURCE_DIR}/cmake/SourceIdentity.cmake
        COMMENT "Hashing the source of Nautilus for the cache"
        VERBATIM)
target_sources(nautilus-cache PRIVATE ${NAUTILUS_CACHE_SOURCE_IDENTITY})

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
