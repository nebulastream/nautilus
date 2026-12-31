# nautilus_add_aot_library(<name>
#         GENERATOR <source>... | IMAGE <file>
#         [OUTPUTS <name>...] [LIBRARIES <target>...] [RUNTIMES <plugin>...] [CPU <cpu>] [PREFIX <prefix>])
#
# Makes the static library <name> of functions that Nautilus compiles during the build (docs/aot.md). A target that links
# it needs neither `nautilus` nor LLVM; `nautilus-rt` comes with the library, and the headers are in its include
# directories.
#
#   GENERATOR  The sources of a program that traces the functions and writes the object and the header with
#              `aot::Emitted::writeTo(argv[1])`. It is built for the machine that builds (and runs with
#              CMAKE_CROSSCOMPILING_EMULATOR if that is another one). On Linux the instances of templates and the inline
#              functions that the emitted code calls are copied from these sources to the library (NautilusAotCopy.cmake),
#              which other functions are not: they are of the application, or of LIBRARIES that it links as well.
#   IMAGE      Instead of a program: a module that `saveModule` wrote, or its text form (`.nir`), for `nautilus-aot`.
#   OUTPUTS    The modules that the generator writes, if there are others than <name>. Each is <output>.o and <output>.h;
#              the program gets their paths without the extension as its arguments, in this order.
#   LIBRARIES  What the generator links besides `nautilus-aot`, such as `nautilus::nautilus-std`.
#   RUNTIMES   The plugins whose runtime libraries the functions need, such as `std`. The header names them.
#   CPU        With IMAGE: `EmitOptions::targetCpu`.
#   PREFIX     With IMAGE: `EmitOptions::prefix`.
set(NAUTILUS_AOT_COPY_SCRIPT ${CMAKE_CURRENT_LIST_DIR}/NautilusAotCopy.cmake)

function(nautilus_add_aot_library NAME)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "" "IMAGE;CPU;PREFIX" "GENERATOR;OUTPUTS;LIBRARIES;RUNTIMES")
    if (ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR "nautilus_add_aot_library(${NAME}): unknown arguments ${ARG_UNPARSED_ARGUMENTS}")
    endif ()
    if ((ARG_GENERATOR AND ARG_IMAGE) OR NOT (ARG_GENERATOR OR ARG_IMAGE))
        message(FATAL_ERROR "nautilus_add_aot_library(${NAME}): give either GENERATOR or IMAGE")
    endif ()
    if (NOT ARG_OUTPUTS)
        set(ARG_OUTPUTS ${NAME})
    endif ()
    set(directory ${CMAKE_CURRENT_BINARY_DIR}/${NAME}-aot)
    file(MAKE_DIRECTORY ${directory})
    set(stems ${ARG_OUTPUTS})
    list(TRANSFORM stems PREPEND ${directory}/)
    set(objects ${stems})
    list(TRANSFORM objects APPEND .o)
    set(headers ${stems})
    list(TRANSFORM headers APPEND .h)

    if (ARG_GENERATOR)
        add_executable(${NAME}-generator ${ARG_GENERATOR})
        target_link_libraries(${NAME}-generator PRIVATE nautilus::nautilus-aot ${ARG_LIBRARIES})
        # aot::linkSymbolNamer() finds a function of the program by its dynamic symbol
        set_target_properties(${NAME}-generator PROPERTIES ENABLE_EXPORTS ON
                CXX_VISIBILITY_PRESET default VISIBILITY_INLINES_HIDDEN OFF)
        add_custom_command(OUTPUT ${objects} ${headers}
                COMMAND ${NAME}-generator ${stems}
                DEPENDS ${NAME}-generator
                COMMENT "Compiling ${NAME} ahead of time"
                VERBATIM)

        # GNU ld, since others do not remove sections from an object
        find_program(NAUTILUS_LD_BFD NAMES ${CMAKE_LIBRARY_ARCHITECTURE}-ld.bfd ld.bfd)
        mark_as_advanced(NAUTILUS_LD_BFD)
        if (CMAKE_SYSTEM_NAME STREQUAL "Linux" AND NAUTILUS_LD_BFD AND CMAKE_OBJCOPY AND CMAKE_OBJDUMP)
            # one section for each function, in machine code that a shared library can have as well
            target_compile_options(${NAME}-generator PRIVATE -ffunction-sections -fdata-sections -fPIC -fno-lto)
            set(copied ${directory}/${NAME}-copied.o)
            add_custom_command(OUTPUT ${copied}
                    COMMAND ${CMAKE_COMMAND} "-DEMITTED=${objects}" "-DGENERATOR=$<TARGET_OBJECTS:${NAME}-generator>"
                    -DOUTPUT=${copied} -DNM=${CMAKE_NM} -DOBJCOPY=${CMAKE_OBJCOPY} -DOBJDUMP=${CMAKE_OBJDUMP}
                    -DLD=${NAUTILUS_LD_BFD} -P ${NAUTILUS_AOT_COPY_SCRIPT}
                    DEPENDS ${objects} $<TARGET_OBJECTS:${NAME}-generator> ${NAUTILUS_AOT_COPY_SCRIPT}
                    COMMENT "Copying the templates and inline functions that ${NAME} calls"
                    VERBATIM)
            list(APPEND objects ${copied})
        endif ()
    else ()
        list(LENGTH ARG_OUTPUTS count)
        if (count GREATER 1)
            message(FATAL_ERROR "nautilus_add_aot_library(${NAME}): an image has one output")
        endif ()
        get_filename_component(image ${ARG_IMAGE} ABSOLUTE BASE_DIR ${CMAKE_CURRENT_SOURCE_DIR})
        set(options)
        if (ARG_CPU)
            list(APPEND options --cpu=${ARG_CPU})
        endif ()
        if (DEFINED ARG_PREFIX)
            list(APPEND options --prefix=${ARG_PREFIX})
        endif ()
        add_custom_command(OUTPUT ${objects} ${headers}
                COMMAND nautilus::nautilus-aot-tool ${image} ${options} -o ${objects} --header ${headers}
                DEPENDS ${image} nautilus::nautilus-aot-tool
                COMMENT "Compiling ${NAME} ahead of time"
                VERBATIM)
    endif ()

    set_source_files_properties(${objects} PROPERTIES EXTERNAL_OBJECT ON GENERATED ON)
    add_library(${NAME} STATIC ${objects} ${headers})
    set_target_properties(${NAME} PROPERTIES LINKER_LANGUAGE CXX)
    target_include_directories(${NAME} PUBLIC $<BUILD_INTERFACE:${directory}>)
    foreach (plugin IN LISTS ARG_RUNTIMES)
        target_link_libraries(${NAME} PUBLIC nautilus::nautilus-${plugin}-rt)
    endforeach ()
    target_link_libraries(${NAME} PUBLIC nautilus::rt)
endfunction()
