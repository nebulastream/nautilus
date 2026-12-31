# cmake -DEMITTED=<object>... -DGENERATOR=<object>... -DOUTPUT=<object> -DNM=.. -DOBJCOPY=.. -DOBJDUMP=.. -DLD=..
#       -P NautilusAotCopy.cmake
#
# A step of nautilus_add_aot_library(). The functions that the emitted objects call may be known to the generator only:
# instances of templates (what `val<std::vector<T>>` calls) and inline functions, which each program has if it uses
# them. This copies them, and what they need, from the objects of the generator to an object for the library.
#
# Only weak symbols are copied on demand. One that is not weak is of a source file which the application may have as
# well, so the application defines it (docs/plans/nautilus-0.4/21-aot.md §6.9).
cmake_minimum_required(VERSION 3.25)

function(run output)
    execute_process(COMMAND ${ARGN} OUTPUT_VARIABLE text ERROR_VARIABLE error RESULT_VARIABLE status)
    if (NOT status EQUAL 0)
        list(JOIN ARGN " " command)
        message(FATAL_ERROR "${command} failed:\n${error}")
    endif ()
    set(${output} "${text}" PARENT_SCOPE)
endfunction()

# The names of the symbols of the given kinds (letters of nm) in objects.
function(symbols output kinds)
    run(text ${NM} -P ${ARGN})
    string(REGEX MATCHALL "[^\n ]+ [${kinds}]( [^\n]*)?\n" lines "${text}")
    list(TRANSFORM lines REPLACE " .*" "")
    list(REMOVE_DUPLICATES lines)
    set(${output} "${lines}" PARENT_SCOPE)
endfunction()

symbols(wanted "Uw" ${EMITTED})
symbols(copyable "WVu" ${GENERATOR})
set(roots)
foreach (name IN LISTS wanted)
    if (name IN_LIST copyable)
        list(APPEND roots ${name})
    endif ()
endforeach ()

if (NOT roots)
    # an object without content, since the library has to have the file
    file(WRITE ${OUTPUT}.empty "")
    run(ignored ${LD} -r --format=binary ${OUTPUT}.empty -o ${OUTPUT})
    run(ignored ${OBJCOPY} --strip-all ${OUTPUT})
    return()
endif ()

# Everything that is not needed goes: the roots are all that keeps a section, so without the initializers, which would
# keep the tracer. The groups of sections go as well: Clang asks the linker to retain a variable of a template, and its
# group has the initializer. Weak symbols do without groups, also those that GCC has as unique. The application may also define the functions that are
# not weak, as it does with a source file that both have.
set(parts)
foreach (object IN LISTS GENERATOR)
    list(LENGTH parts index)
    set(part ${OUTPUT}.${index})
    symbols(strong "TDBRSGu" ${object})
    list(JOIN strong "\n" strong)
    file(WRITE ${part}.weaken "${strong}\n")
    run(ignored ${OBJCOPY} --wildcard --strip-debug --remove-section=.init_array* --remove-section=.ctors*
            --remove-section=.preinit_array* --remove-section=.fini_array* --remove-section=.dtors*
            --remove-section=.group --remove-section=.llvm_addrsig
            --weaken-symbols=${part}.weaken ${object} ${part})
    list(APPEND parts ${part})
endforeach ()
set(keep ${roots})
list(TRANSFORM keep PREPEND "--undefined=")
run(ignored ${LD} -r --gc-sections ${keep} ${parts} -o ${OUTPUT})
run(ignored ${OBJCOPY} --strip-unneeded ${OUTPUT})

# A variable that a removed initializer would have set. (Those within functions are initialized by the function.)
run(sections ${OBJDUMP} -h ${OUTPUT})
string(REGEX MATCHALL "\\.bss\\.[^ \n]+" variables "${sections}")
if (variables)
    run(uses ${OBJDUMP} -r ${OUTPUT})
    run(relocations ${OBJDUMP} -r ${GENERATOR})
    # (the second name is that of GCC without optimization)
    string(REGEX MATCHALL "FOR \\[\\.text\\.(startup|_Z[0-9]+__static_init|_GLOBAL__sub_I)[^\n]*\n([^\n]+\n)+" initializers "${relocations}")
    foreach (variable IN LISTS variables)
        string(REPLACE ".bss." "" variable ${variable})
        string(FIND "${initializers}" "${variable}" position)
        string(FIND "${uses}" "${variable}" use)
        if (NOT position EQUAL -1 AND NOT use EQUAL -1)
            message(WARNING "${variable} is initialized when a program starts, but its initializer is not copied to the "
                    "library. Move it to a library that the generator and the application link.")
        endif ()
    endforeach ()
endif ()
