# Compiling ahead of time (docs/plans/nautilus-0.4/21-aot.md). Objects are made by the MLIR backend, C++ source by the
# cpp backend.
nautilus_add_test(nautilus-aot-tests SOURCES EmitTest.cpp HostFunctions.cpp
        DEFINITIONS $<$<BOOL:${NAUTILUS_AOT_OBJECTS}>:NAUTILUS_AOT_OBJECTS>
        $<$<BOOL:${NAUTILUS_AOT_SOURCE}>:NAUTILUS_AOT_SOURCE>)
# aot::linkSymbolNamer finds a function of the program by its dynamic symbol
set_target_properties(nautilus-aot-tests PROPERTIES ENABLE_EXPORTS ON)

set_source_files_properties(LinkedFromC.c PROPERTIES
        LANGUAGE C
        COMPILE_OPTIONS "-std=c11;-Wall;-Wextra;-Wpedantic;-Werror")
find_package(Threads REQUIRED)

# <name> links the kernels and nautilus-rt, and not `nautilus`. It uses no Catch2, since the harness links
# `nautilus`. The generator runs during the build, as that of a user.
function(add_linked_tests NAME)
    nautilus_add_aot_library(${NAME}-kernels ${ARGN}
            GENERATOR Generator.cpp HostFunctions.cpp
            OUTPUTS kernels kernels_stateful kernels_single
            LIBRARIES nautilus-sanitizer-suppressions)
    add_executable(${NAME} LinkedTest.cpp LinkedFromC.c HostFunctions.cpp)
    target_link_libraries(${NAME} PRIVATE ${NAME}-kernels Threads::Threads)
    add_test(NAME ${NAME} COMMAND ${NAME})
    add_test(NAME ${NAME}-symbols COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM}
            -DPROGRAM=$<TARGET_FILE:${NAME}> -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckSymbols.cmake)
endfunction()

if (NAUTILUS_AOT_OBJECTS)
    add_linked_tests(nautilus-aot-linked-tests)
endif ()
if (NAUTILUS_AOT_SOURCE)
    add_linked_tests(nautilus-aot-source-linked-tests SOURCE)
    target_compile_definitions(nautilus-aot-source-linked-tests-kernels-generator PRIVATE NAUTILUS_AOT_TEST_SOURCE)
endif ()
