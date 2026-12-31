nautilus_add_test(nautilus-aot-tests SOURCES BindingContextTest.cpp EmitTest.cpp HostFunctions.cpp
        LIBRARIES nautilus-aot INCLUDES ../src
        DEFINITIONS $<$<BOOL:${NAUTILUS_AOT_OBJECTS}>:NAUTILUS_AOT_OBJECTS>)
# aot::linkSymbolNamer finds a function of the program by its dynamic symbol
set_target_properties(nautilus-aot-tests PROPERTIES ENABLE_EXPORTS ON)
if (TARGET nautilus-c-api)
    target_sources(nautilus-aot-tests PRIVATE AotCApiTest.cpp)
    target_include_directories(nautilus-aot-tests PRIVATE ${nautilus_SOURCE_DIR}/plugins/c-api/test)
endif ()

if (NAUTILUS_AOT_OBJECTS)
    if (CMAKE_SYSTEM_NAME STREQUAL "Linux")
        set(inlines kernels_inlines)
    endif ()
    # the generator runs during the build, as that of a user
    nautilus_add_aot_library(nautilus-aot-test-kernels
            GENERATOR Generator.cpp HostFunctions.cpp
            OUTPUTS kernels kernels_stateful kernels_single ${inlines}
            LIBRARIES nautilus-sanitizer-suppressions)

    # Links the kernels and nautilus-rt, and not `nautilus`. It uses no Catch2, since the harness links `nautilus`.
    add_executable(nautilus-aot-linked-tests LinkedTest.cpp LinkedFromC.c HostFunctions.cpp)
    set_source_files_properties(LinkedFromC.c PROPERTIES
            LANGUAGE C
            COMPILE_OPTIONS "-std=c11;-Wall;-Wextra;-Wpedantic;-Werror")
    find_package(Threads REQUIRED)
    target_link_libraries(nautilus-aot-linked-tests PRIVATE nautilus-aot-test-kernels Threads::Threads)
    add_test(NAME nautilus-aot-linked-tests COMMAND nautilus-aot-linked-tests)
    add_test(NAME nautilus-aot-linked-symbols COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DKERNEL=kernels_sum
            -DPROGRAM=$<TARGET_FILE:nautilus-aot-linked-tests> -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckSymbols.cmake)
    if (inlines)
        target_compile_definitions(nautilus-aot-linked-tests PRIVATE WITH_INLINES)
        add_library(nautilus-aot-copy-emitted OBJECT copy/Emitted.cpp)
        add_library(nautilus-aot-copy-generator OBJECT copy/Generator.cpp)
        target_compile_options(nautilus-aot-copy-generator PRIVATE -ffunction-sections -fdata-sections)
        add_test(NAME nautilus-aot-copy-initializer COMMAND ${CMAKE_COMMAND}
                -DEMITTED=$<TARGET_OBJECTS:nautilus-aot-copy-emitted>
                -DGENERATOR=$<TARGET_OBJECTS:nautilus-aot-copy-generator>
                -DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/copied.o -DNM=${CMAKE_NM} -DOBJCOPY=${CMAKE_OBJCOPY}
                -DOBJDUMP=${CMAKE_OBJDUMP} -DLD=${NAUTILUS_LD_BFD} -P ${NAUTILUS_AOT_COPY_SCRIPT})
        set_tests_properties(nautilus-aot-copy-initializer PROPERTIES
                PASS_REGULAR_EXPRESSION "startsWithProgram is initialized when a program starts")
    endif ()
endif ()
