# M6.4 (docs/plans/nautilus-0.4/06-semantics.md §5): no plugin source switches on a signed type. NIR values are signless:
# a plugin asks the operation (`ext::isUnsignedOp`) or the width (`integerBits`), never `Type::ui32` and its kin.
#
#   cmake -DPLUGINS_DIR=<repo>/plugins -P cmake/CheckPluginSources.cmake
if (NOT PLUGINS_DIR)
    message(FATAL_ERROR "PLUGINS_DIR is not set")
endif ()

file(GLOB_RECURSE sources
        "${PLUGINS_DIR}/*.cpp" "${PLUGINS_DIR}/*.hpp" "${PLUGINS_DIR}/*.h" "${PLUGINS_DIR}/*.cu" "${PLUGINS_DIR}/*.mm")
# The C API is a front end, as val<T> is: it gives the recorder the types of the caller, before there is any NIR.
list(FILTER sources EXCLUDE REGEX "^${PLUGINS_DIR}/c-api/")

set(violations "")
foreach (source ${sources})
    file(STRINGS "${source}" hits REGEX "Type::ui(8|16|32|64)|TypeId::(U|Ui)(8|16|32|64)")
    foreach (hit ${hits})
        string(APPEND violations "${source}: ${hit}\n")
    endforeach ()
endforeach ()

if (violations)
    message(FATAL_ERROR "plugin sources that switch on a signed type (ask `ext::isUnsignedOp` or `integerBits` "
            "instead, docs/plans/nautilus-0.4/06-semantics.md §5):\n${violations}")
endif ()
list(LENGTH sources count)
message(STATUS "no signed type in ${count} plugin sources")
