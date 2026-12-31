# Compiling ahead of time (docs/plans/nautilus-0.4/21-aot.md). Objects are made by the MLIR backend, for ELF.
if (ENABLE_MLIR_BACKEND AND CMAKE_SYSTEM_NAME STREQUAL "Linux"
        AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|aarch64|arm64)$")
    set(NAUTILUS_AOT_OBJECTS ON)
endif ()

nautilus_add_test(nautilus-aot-tests SOURCES EmitTest.cpp HostFunctions.cpp
        DEFINITIONS $<$<BOOL:${NAUTILUS_AOT_OBJECTS}>:NAUTILUS_AOT_OBJECTS>)
# aot::linkSymbolNamer finds a function of the program by its dynamic symbol
set_target_properties(nautilus-aot-tests PROPERTIES ENABLE_EXPORTS ON)

if (NAUTILUS_AOT_OBJECTS)
    # the generator runs during the build, as that of a user
    add_executable(nautilus-aot-test-generator Generator.cpp HostFunctions.cpp)
    target_link_libraries(nautilus-aot-test-generator PRIVATE nautilus nautilus-sanitizer-suppressions)
    set_target_properties(nautilus-aot-test-generator PROPERTIES ENABLE_EXPORTS ON)
    set(NAUTILUS_AOT_TEST_STEM ${CMAKE_CURRENT_BINARY_DIR}/kernels)
    set(NAUTILUS_AOT_TEST_OBJECTS ${NAUTILUS_AOT_TEST_STEM}.o ${NAUTILUS_AOT_TEST_STEM}_stateful.o
            ${NAUTILUS_AOT_TEST_STEM}_single.o)
    set(NAUTILUS_AOT_TEST_HEADERS ${NAUTILUS_AOT_TEST_STEM}.h ${NAUTILUS_AOT_TEST_STEM}_stateful.h
            ${NAUTILUS_AOT_TEST_STEM}_single.h)
    add_custom_command(OUTPUT ${NAUTILUS_AOT_TEST_OBJECTS} ${NAUTILUS_AOT_TEST_HEADERS}
            COMMAND nautilus-aot-test-generator ${NAUTILUS_AOT_TEST_STEM}
            DEPENDS nautilus-aot-test-generator
            VERBATIM)

    # Links the kernels and nautilus-rt, and not `nautilus`. It uses no Catch2, since the harness links `nautilus`.
    add_executable(nautilus-aot-linked-tests LinkedTest.cpp LinkedFromC.c HostFunctions.cpp
            ${NAUTILUS_AOT_TEST_OBJECTS} ${NAUTILUS_AOT_TEST_HEADERS})
    set_source_files_properties(LinkedFromC.c PROPERTIES
            LANGUAGE C
            COMPILE_OPTIONS "-std=c11;-Wall;-Wextra;-Wpedantic;-Werror")
    set_source_files_properties(${NAUTILUS_AOT_TEST_OBJECTS} PROPERTIES EXTERNAL_OBJECT ON GENERATED ON)
    target_include_directories(nautilus-aot-linked-tests PRIVATE ${CMAKE_CURRENT_BINARY_DIR})
    find_package(Threads REQUIRED)
    target_link_libraries(nautilus-aot-linked-tests PRIVATE nautilus-rt Threads::Threads)
    add_test(NAME nautilus-aot-linked-tests COMMAND nautilus-aot-linked-tests)
    add_test(NAME nautilus-aot-linked-symbols COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM}
            -DPROGRAM=$<TARGET_FILE:nautilus-aot-linked-tests> -P ${CMAKE_CURRENT_SOURCE_DIR}/CheckSymbols.cmake)
endif ()
