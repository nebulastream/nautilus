# nautilus-rt on its own (docs/plans/nautilus-0.4/19-aot.md, A1). The test links the runtime and not `nautilus`, so
# it stops linking as soon as the runtime needs anything of the core; it uses no Catch2, since the harness links
# `nautilus`. RtHeader.c is compiled as strict C11: the header is for C.
add_executable(nautilus-rt-tests RtTest.cpp RtHeader.c)
set_source_files_properties(RtHeader.c PROPERTIES
        LANGUAGE C
        COMPILE_OPTIONS "-std=c11;-Wall;-Wextra;-Wpedantic;-Werror")
target_link_libraries(nautilus-rt-tests PRIVATE nautilus-rt)
add_test(NAME nautilus-rt-tests COMMAND nautilus-rt-tests)
