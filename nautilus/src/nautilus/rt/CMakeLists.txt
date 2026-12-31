# nautilus-rt: what compiled code calls by name, and the exceptions it throws (docs/plans/nautilus-0.4/21-aot.md §4.5).
# It must link without `nautilus`: code compiled ahead of time runs with this library alone. `nautilus` links it, so
# that a process has one definition of the helpers and of the exception types.
add_library(nautilus-rt STATIC
        Runtime.cpp
        ../exceptions/ArithmeticException.cpp
        ../exceptions/RuntimeException.cpp
        ../exceptions/Stacktrace.cpp)
# The include directories are spelled as `nautilus` spells them, so that CMake sees the same directory and the command
# line of no other target changes (another spelling adds a flag to every one of them and empties the compiler cache).
target_include_directories(nautilus-rt PUBLIC
        $<BUILD_INTERFACE:${PROJECT_SOURCE_DIR}/nautilus/include>
        $<BUILD_INTERFACE:${PROJECT_BINARY_DIR}/nautilus/include>
        $<INSTALL_INTERFACE:include/nautilus/>
        $<INSTALL_INTERFACE:include/>)
target_include_directories(nautilus-rt PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../..)
target_compile_features(nautilus-rt PUBLIC cxx_std_20)
set_target_properties(nautilus-rt PROPERTIES POSITION_INDEPENDENT_CODE ON EXPORT_NAME rt)
if (ENABLE_STACKTRACE)
    target_link_libraries(nautilus-rt PRIVATE Backward::Interface)
endif ()
add_library(${PROJECT_NAME}::rt ALIAS nautilus-rt)
