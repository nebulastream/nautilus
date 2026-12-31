# libnautilus-c: the C API as one shared library with nautilus linked in statically. It exports the nautilus_* functions
# and nothing else, so that a binding links one artifact and no C++ or LLVM symbol leaks into its process.
include(GNUInstallDirs)

# The sources are compiled into it, not taken from the archive, where nothing would refer to them.
get_target_property(NAUTILUS_C_API_SOURCES nautilus-c-api SOURCES)
list(TRANSFORM NAUTILUS_C_API_SOURCES PREPEND ${CMAKE_CURRENT_SOURCE_DIR}/../)
add_library(nautilus-c SHARED ${NAUTILUS_C_API_SOURCES})
target_include_directories(nautilus-c PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/../include>)
target_include_directories(nautilus-c PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src ${nautilus_SOURCE_DIR}/nautilus/src)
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
        VISIBILITY_INLINES_HIDDEN ON
        VERSION ${PROJECT_VERSION}
        SOVERSION 0)
if (APPLE)
    target_link_options(nautilus-c PRIVATE "LINKER:-exported_symbols_list,${CMAKE_CURRENT_SOURCE_DIR}/exports.txt")
elseif (UNIX)
    target_link_options(nautilus-c PRIVATE
            "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/exports.map"
            "LINKER:--exclude-libs,ALL"
            # by which the cache plugin recognises the native code of this build
            "LINKER:--build-id")
endif ()

if (NAUTILUS_C_API_PLUGINS)
    set(NAUTILUS_C_API_PLUGIN_NAMES ${NAUTILUS_C_API_PLUGINS})
    if (NAUTILUS_C_API_PLUGINS STREQUAL "all")
        set(NAUTILUS_C_API_PLUGIN_NAMES simd std specialization inlining gpu builtin profiling cache aot)
        foreach (plugin IN LISTS NAUTILUS_C_API_PLUGIN_NAMES)
            if (NOT TARGET nautilus-${plugin})
                list(REMOVE_ITEM NAUTILUS_C_API_PLUGIN_NAMES ${plugin})
            endif ()
        endforeach ()
    endif ()
    foreach (plugin IN LISTS NAUTILUS_C_API_PLUGIN_NAMES)
        if (NOT TARGET nautilus-${plugin})
            string(TOUPPER ${plugin} plugin_option)
            message(FATAL_ERROR "NAUTILUS_C_API_PLUGINS names '${plugin}', which is not built (ENABLE_${plugin_option}_PLUGIN)")
        endif ()
        # The objects, not the archive: nothing refers to the static initializers that register a plugin. The archive
        # adds what the plugin links to.
        target_sources(nautilus-c PRIVATE $<TARGET_OBJECTS:nautilus-${plugin}>)
        target_link_libraries(nautilus-c PRIVATE nautilus-${plugin})
    endforeach ()
    # (plugins/rust asks for the ones that the library has)
    set(NAUTILUS_C_API_PLUGIN_NAMES ${NAUTILUS_C_API_PLUGIN_NAMES} PARENT_SCOPE)
endif ()

install(TARGETS nautilus-c
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
