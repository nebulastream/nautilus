# nautilus-aot: compiles a saved module ahead of time (docs/aot.md). It has the plugins of the build, whose operations a
# module may use.
add_executable(nautilus-aot-tool main.cpp)
set_target_properties(nautilus-aot-tool PROPERTIES OUTPUT_NAME nautilus-aot)
target_link_libraries(nautilus-aot-tool PRIVATE nautilus-aot)
target_include_directories(nautilus-aot-tool PRIVATE ${PROJECT_SOURCE_DIR}/nautilus/src)
foreach (plugin IN ITEMS std builtin specialization)
    if (TARGET nautilus-${plugin})
        string(TOUPPER ${plugin} name)
        target_link_libraries(nautilus-aot-tool PRIVATE nautilus-${plugin})
        target_compile_definitions(nautilus-aot-tool PRIVATE NAUTILUS_AOT_WITH_${name})
    endif ()
endforeach ()
if (TARGET nautilus-simd-registered)
    target_link_libraries(nautilus-aot-tool PRIVATE nautilus-simd-registered)
endif ()
add_executable(${PROJECT_NAME}::nautilus-aot-tool ALIAS nautilus-aot-tool)
install(TARGETS nautilus-aot-tool
        EXPORT ${PROJECT_NAME}-config
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if (ENABLE_TESTS)
    add_subdirectory(test)
endif ()
