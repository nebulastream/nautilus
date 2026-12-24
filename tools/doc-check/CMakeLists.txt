# The code examples of docs/*.md as a build target: doc-examples.py makes a translation unit of each document, and
# `cmake --build <dir> --target nautilus-doc-examples` compiles them. Not part of `all`; CI builds it (pr.yml).
find_package(Python3 COMPONENTS Interpreter)
if (NOT Python3_FOUND)
    return()
endif ()

file(GLOB documents CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/docs/*.md)
set(examples_dir ${CMAKE_CURRENT_BINARY_DIR}/examples)
set(generator ${CMAKE_CURRENT_SOURCE_DIR}/doc-examples.py)
# at configure time as well, because which files exist depends on the documents
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${documents} ${generator})
execute_process(COMMAND ${Python3_EXECUTABLE} ${generator} --output ${examples_dir} ${documents}
        RESULT_VARIABLE failed)
if (failed)
    message(FATAL_ERROR "doc-examples.py failed: a code block of docs/ has a wrong annotation (see above)")
endif ()
file(GLOB examples ${examples_dir}/*.cpp ${examples_dir}/*.c)

add_library(nautilus-doc-examples OBJECT EXCLUDE_FROM_ALL ${examples})
target_link_libraries(nautilus-doc-examples PRIVATE nautilus)
# The headers of every plugin, whether this build has the plugin or not: the examples are compiled, not linked.
file(GLOB plugin_includes ${PROJECT_SOURCE_DIR}/plugins/*/include)
target_include_directories(nautilus-doc-examples PRIVATE ${plugin_includes})
set_target_properties(nautilus-doc-examples PROPERTIES C_STANDARD 11)
target_compile_options(nautilus-doc-examples PRIVATE -O0 -Wno-unused -Wno-unused-value
        -Wno-unused-parameter)
