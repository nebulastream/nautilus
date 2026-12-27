# Runs two builds of an application on one cache directory (RebuiltApplication.cpp).
file(REMOVE_RECURSE ${DIRECTORY})

function(run application factor level name)
    execute_process(COMMAND ${application} ${DIRECTORY}/${name} ${factor} ${level} ${ARGN} RESULT_VARIABLE result)
    if (NOT result EQUAL 0)
        message(FATAL_ERROR "${application} ${ARGN}, which multiplies by ${factor}: expected the level '${level}'")
    endif ()
endfunction()

run(${APPLICATION2} 2 miss executable)
run(${APPLICATION2} 2 L1 executable)
run(${APPLICATION3} 3 miss executable)
run(${APPLICATION3} 3 L1 executable)
run(${APPLICATION2} 2 L1 executable)

if (LIBRARY2)
    run(${APPLICATION2} 2 miss library ${LIBRARY2})
    run(${APPLICATION2} 2 L1 library ${LIBRARY2})
    run(${APPLICATION2} 3 miss library ${LIBRARY3})
    run(${APPLICATION2} 3 L1 library ${LIBRARY3})
endif ()
