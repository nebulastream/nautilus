# Installs the build to a new prefix, and configures, builds and runs the project of this directory with it.
#   cmake -DBUILD=<build dir> -DWORK=<dir> -DGENERATOR=.. -DC=.. -DCXX=.. -DTYPE=.. -DVERSION=.. -DMLIR=.. -P check_package.cmake
function(run)
    execute_process(COMMAND ${ARGN} RESULT_VARIABLE result OUTPUT_VARIABLE output ERROR_VARIABLE output)
    if (NOT result EQUAL 0)
        string(LENGTH "${output}" length)
        if (length GREATER 6000)
            string(SUBSTRING "${output}" 0 6000 output)
        endif ()
        message(FATAL_ERROR "failed (${result}): ${ARGN}\n${output}")
    endif ()
endfunction()

file(REMOVE_RECURSE "${WORK}")
file(MAKE_DIRECTORY "${WORK}")
run(${CMAKE_COMMAND} --install "${BUILD}" --prefix "${WORK}/prefix" --config "${TYPE}")
file(GLOB_RECURSE config "${WORK}/prefix/*/nautilus-config.cmake")
get_filename_component(config "${config}" DIRECTORY)
run(${CMAKE_COMMAND} -G "${GENERATOR}" -S "${CMAKE_CURRENT_LIST_DIR}" -B "${WORK}/build"
        "-Dnautilus_DIR=${config}" "-DMLIR_DIR=${MLIR}" "-DEXPECTED_VERSION=${VERSION}"
        "-DCMAKE_C_COMPILER=${C}" "-DCMAKE_CXX_COMPILER=${CXX}" "-DCMAKE_BUILD_TYPE=${TYPE}")
run(${CMAKE_COMMAND} --build "${WORK}/build" --config "${TYPE}")
execute_process(COMMAND "${WORK}/build/consumer" WORKING_DIRECTORY "${WORK}" RESULT_VARIABLE result)
if (NOT result EQUAL 0)
    message(FATAL_ERROR "the consumer failed: ${result}")
endif ()
file(REMOVE_RECURSE "${WORK}")
