# nautilus-aot: compiles a saved module ahead of time (docs/aot.md). It has the plugins of the build, whose operations a
# module may use.
include(GNUInstallDirs)
add_executable(nautilus-aot main.cpp)
target_link_libraries(nautilus-aot PRIVATE nautilus)
target_include_directories(nautilus-aot PRIVATE ${PROJECT_SOURCE_DIR}/nautilus/src)
foreach (plugin IN ITEMS std builtin specialization)
    if (TARGET nautilus-${plugin})
        string(TOUPPER ${plugin} name)
        target_link_libraries(nautilus-aot PRIVATE nautilus-${plugin})
        target_compile_definitions(nautilus-aot PRIVATE NAUTILUS_AOT_WITH_${name})
    endif ()
endforeach ()
if (TARGET nautilus-simd-registered)
    target_link_libraries(nautilus-aot PRIVATE nautilus-simd-registered)
endif ()
add_executable(${PROJECT_NAME}::nautilus-aot ALIAS nautilus-aot)
install(TARGETS nautilus-aot
        EXPORT ${PROJECT_NAME}-config
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if (ENABLE_TESTS AND NAUTILUS_AOT_OBJECTS)
    add_subdirectory(test)
endif ()
