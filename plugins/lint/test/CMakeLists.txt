include(CTest)
include(Catch)

# The cases against the real Nautilus headers only need to be in the compilation database: the test reads their compile
# commands from it. Compiling them as an object library also checks that they still compile.
add_library(nautilus-lint-real-header-cases OBJECT
		real-headers/jump-over-traced-destructor.cpp
		real-headers/loop-without-static-iteration.cpp
		real-headers/traced-branch-returns.cpp
		real-headers/traced-branch-tail-collision.cpp
		real-headers/noreturn-in-traced-branch.cpp
		real-headers/untraced-state-in-traced-branch.cpp)
target_link_libraries(nautilus-lint-real-header-cases PRIVATE nautilus)
set_target_properties(nautilus-lint-real-header-cases PROPERTIES EXPORT_COMPILE_COMMANDS ON)

# The checks run in-process through the clang-tidy library, like the compiler plugin does it, so the test links them directly
execute_process(COMMAND ${CMAKE_CXX_COMPILER} -print-resource-dir
		OUTPUT_VARIABLE clang_resource_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
add_executable(nautilus-lint-tests LintTest.cpp ${LINT_SOURCES})
target_include_directories(nautilus-lint-tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../src)
target_include_directories(nautilus-lint-tests SYSTEM PRIVATE ${NAUTILUS_CLANG_DEV_INCLUDE_DIRS})
target_compile_definitions(nautilus-lint-tests PRIVATE
		_GNU_SOURCE __STDC_CONSTANT_MACROS __STDC_FORMAT_MACROS __STDC_LIMIT_MACROS
		NAUTILUS_LINT_TEST_DIR="${CMAKE_CURRENT_SOURCE_DIR}"
		NAUTILUS_LINT_COMPILE_DATABASE_DIR="${CMAKE_BINARY_DIR}"
		NAUTILUS_LINT_CLANG="${CMAKE_CXX_COMPILER}"
		NAUTILUS_LINT_CLANG_RESOURCE_DIR="${clang_resource_dir}"
		NAUTILUS_LINT_COMPILER_PLUGIN="$<TARGET_FILE:NautilusClangPlugin>")
target_link_libraries(nautilus-lint-tests PRIVATE
		Catch2::Catch2WithMain
		${NAUTILUS_CLANG_DEV_PREFIX}/lib/libclangTidy.a
		${NAUTILUS_CLANG_DEV_PREFIX}/lib/libclangTidyUtils.a
		${clang_cpp_library}
		${llvm_library})
add_dependencies(nautilus-lint-tests NautilusClangPlugin nautilus-lint-real-header-cases)

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
catch_discover_tests(nautilus-lint-tests)
