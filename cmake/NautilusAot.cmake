# nautilus_add_aot_library(<name>
#         GENERATOR <source>... | IMAGE <file>
#         [SOURCE] [OUTPUTS <name>...] [LIBRARIES <target>...] [RUNTIMES <plugin>...] [CPU <cpu>] [PREFIX <prefix>])
#
# Makes the static library <name> of functions that Nautilus compiles during the build (docs/aot.md). A target that links
# it needs neither `nautilus` nor LLVM; `nautilus-rt` comes with the library, and the headers are in its include
# directories.
#
#   GENERATOR  The sources of a program that traces the functions and writes the object and the header with
#              `aot::Emitted::writeTo(argv[1])`. It is built for the machine that builds (and runs with
#              CMAKE_CROSSCOMPILING_EMULATOR if that is another one).
#   IMAGE      Instead of a program: a module that `saveModule` wrote, or its text form (`.nir`), for `nautilus-aot`.
#   SOURCE     The functions are written as C++, which the compiler of this project compiles, also for another target. A
#              GENERATOR sets `EmitOptions::output` itself.
#   OUTPUTS    The modules that the generator writes, if there are others than <name>. Each is <output>.o (.cpp) and <output>.h;
#              the program gets their paths without the extension as its arguments, in this order.
#   LIBRARIES  What the generator links besides `nautilus`, such as `nautilus::nautilus-std`.
#   RUNTIMES   The plugins whose runtime libraries the functions need, such as `std`. The header names them.
#   CPU        With IMAGE: `EmitOptions::targetCpu`.
#   PREFIX     With IMAGE: `EmitOptions::prefix`.
function(nautilus_add_aot_library NAME)
    cmake_parse_arguments(PARSE_ARGV 1 ARG "SOURCE" "IMAGE;CPU;PREFIX" "GENERATOR;OUTPUTS;LIBRARIES;RUNTIMES")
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
    if (ARG_SOURCE)
        list(TRANSFORM objects APPEND .cpp)
    else ()
        list(TRANSFORM objects APPEND .o)
    endif ()
    set(headers ${stems})
    list(TRANSFORM headers APPEND .h)

    if (ARG_GENERATOR)
        add_executable(${NAME}-generator ${ARG_GENERATOR})
        target_link_libraries(${NAME}-generator PRIVATE nautilus::nautilus ${ARG_LIBRARIES})
        # aot::linkSymbolNamer() finds a function of the program by its dynamic symbol
        set_target_properties(${NAME}-generator PROPERTIES ENABLE_EXPORTS ON)
        add_custom_command(OUTPUT ${objects} ${headers}
                COMMAND ${NAME}-generator ${stems}
                DEPENDS ${NAME}-generator
                COMMENT "Compiling ${NAME} ahead of time"
                VERBATIM)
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
                COMMAND nautilus::nautilus-aot ${image} ${options} -o ${objects} --header ${headers}
                DEPENDS ${image} nautilus::nautilus-aot
                COMMENT "Compiling ${NAME} ahead of time"
                VERBATIM)
    endif ()

    if (ARG_SOURCE)
        # NIR lets a loop without side effects run forever; GCC is told in the source
        set_source_files_properties(${objects} PROPERTIES GENERATED ON
                COMPILE_OPTIONS "-w;$<$<CXX_COMPILER_ID:Clang,AppleClang>:-fno-finite-loops>")
    else ()
        set_source_files_properties(${objects} PROPERTIES EXTERNAL_OBJECT ON GENERATED ON)
    endif ()
    add_library(${NAME} STATIC ${objects} ${headers})
    set_target_properties(${NAME} PROPERTIES LINKER_LANGUAGE CXX)
    target_include_directories(${NAME} PUBLIC $<BUILD_INTERFACE:${directory}>)
    foreach (plugin IN LISTS ARG_RUNTIMES)
        target_link_libraries(${NAME} PUBLIC nautilus::nautilus-${plugin}-rt)
    endforeach ()
    target_link_libraries(${NAME} PUBLIC nautilus::rt)
endfunction()
