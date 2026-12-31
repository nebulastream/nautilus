# nautilus_plugin_runtime(<plugin> <source>...)
#
# Makes the static library `nautilus-<plugin>-rt` with the functions of a plugin that compiled code calls, links the
# plugin to it and installs both together. Code compiled ahead of time links it instead of the plugin, so its sources must
# not need `nautilus`, only `nautilus-rt` (docs/plans/nautilus-0.4/21-aot.md §4.5). Its functions are `extern "C"` and
# called `nautilus_<plugin>_rt_*`. The sources are relative to the directory of the plugin, and include relative to `src/`.
function(nautilus_plugin_runtime PLUGIN)
    set(runtime nautilus-${PLUGIN}-rt)
    add_library(${runtime} STATIC ${ARGN})
    target_include_directories(${runtime} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(${runtime} PUBLIC nautilus-rt)
    set_target_properties(${runtime} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    add_library(${PROJECT_NAME}::${runtime} ALIAS ${runtime})
    include(GNUInstallDirs)
    install(TARGETS ${runtime}
            EXPORT ${PROJECT_NAME}-config
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endfunction()
