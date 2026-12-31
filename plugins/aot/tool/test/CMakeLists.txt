# The tool. (nautilus/test/package uses the installed CMake functions.)
nautilus_add_aot_library(nautilus-aot-tool-test-kernels IMAGE kernels.nir OUTPUTS tool PREFIX tool_)
add_executable(nautilus-aot-tool-tests main.c)
target_link_libraries(nautilus-aot-tool-tests PRIVATE nautilus-aot-tool-test-kernels)
add_test(NAME nautilus-aot-tool-tests COMMAND nautilus-aot-tool-tests)
add_test(NAME nautilus-aot-tool-refuses COMMAND nautilus-aot-tool ${CMAKE_CURRENT_SOURCE_DIR}/unnamed.nir
        -o ${CMAKE_CURRENT_BINARY_DIR}/unnamed.o)
set_tests_properties(nautilus-aot-tool-refuses PROPERTIES PASS_REGULAR_EXPRESSION "NAUT-A001")
