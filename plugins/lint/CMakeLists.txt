# clang-tidy checks for C++ code that Nautilus traces wrongly or inefficiently (see README.md). Built twice:
#   NautilusTidy        loaded by clang-tidy (clang-tidy --load=...); clang-tidy provides the check infrastructure
#   NautilusClangPlugin loaded by clang during compilation (-fplugin=..., see nautilus_lint()); carries the clang-tidy plugin
#                       action of libclangTidyPlugin.a
# Both need the clang and clang-tidy development files of the compiler (libclang-<version>-dev) and are built like the
# compiler that loads them, as the inlining pass is (libstdc++, no sanitizers).

find_package(LLVM ${CMAKE_CXX_COMPILER_VERSION} CONFIG QUIET)
# The installation of the compiler first: with the MLIR backend, the LLVM that is found is the one of the MLIR binaries,
# which can have the same version but not the development files of clang.
get_filename_component(clang_dev_prefix "${CMAKE_CXX_COMPILER}" REALPATH)
get_filename_component(clang_dev_prefix "${clang_dev_prefix}/../.." ABSOLUTE)
if (NOT EXISTS "${clang_dev_prefix}/lib/libclangTidy.a")
	set(clang_dev_prefix "${LLVM_INSTALL_PREFIX}")
endif ()
set(NAUTILUS_CLANG_DEV_PREFIX "${clang_dev_prefix}" CACHE PATH
		"Prefix of the clang and clang-tidy development files (include/clang-tidy, lib/libclangTidy.a) for the lint plugin")
set(NAUTILUS_CLANG_DEV_INCLUDE_DIRS "${NAUTILUS_CLANG_DEV_PREFIX}/include;${LLVM_INCLUDE_DIRS}" CACHE STRING
		"Include directories of the LLVM, clang and clang-tidy headers for the lint plugin")

if (NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
	message(WARNING "The lint plugin needs clang; the build uses ${CMAKE_CXX_COMPILER_ID}. Not building it.")
	return()
endif ()
find_path(NAUTILUS_CLANG_TIDY_HEADERS clang-tidy/ClangTidyCheck.h PATHS ${NAUTILUS_CLANG_DEV_INCLUDE_DIRS} NO_DEFAULT_PATH)
if (NOT NAUTILUS_CLANG_TIDY_HEADERS OR NOT EXISTS "${NAUTILUS_CLANG_DEV_PREFIX}/lib/libclangTidy.a")
	message(WARNING "The lint plugin needs the clang-tidy development files of clang ${CMAKE_CXX_COMPILER_VERSION} "
			"(libclang-${LLVM_VERSION_MAJOR}-dev), which were not found under '${NAUTILUS_CLANG_DEV_PREFIX}'. Set "
			"NAUTILUS_CLANG_DEV_PREFIX to their location. Not building the lint plugin.")
	return()
endif ()
get_filename_component(clang_runtime_dir "${CMAKE_CXX_COMPILER}" REALPATH)
get_filename_component(clang_runtime_dir "${clang_runtime_dir}/../../lib" ABSOLUTE)
file(GLOB clang_cpp_library "${clang_runtime_dir}/libclang-cpp.so.*" "${clang_runtime_dir}/libclang-cpp.so")
file(GLOB llvm_library "${clang_runtime_dir}/libLLVM.so.*" "${clang_runtime_dir}/libLLVM-*.so" "${clang_runtime_dir}/libLLVM.so")
if (NOT clang_cpp_library OR NOT llvm_library)
	message(WARNING "The lint plugin needs a clang that links libclang-cpp and libLLVM dynamically (looked in "
			"${clang_runtime_dir}). Not building the lint plugin.")
	return()
endif ()
list(GET clang_cpp_library 0 clang_cpp_library)
list(GET llvm_library 0 llvm_library)

set(LINT_SOURCES
		${CMAKE_CURRENT_SOURCE_DIR}/src/LintModule.cpp
		${CMAKE_CURRENT_SOURCE_DIR}/src/JumpOverTracedDestructorCheck.cpp
		${CMAKE_CURRENT_SOURCE_DIR}/src/LoopWithoutStaticIterationCheck.cpp
		${CMAKE_CURRENT_SOURCE_DIR}/src/TracedBranchReturnsCheck.cpp
		${CMAKE_CURRENT_SOURCE_DIR}/src/TracedBranchTailCollisionCheck.cpp
		${CMAKE_CURRENT_SOURCE_DIR}/src/NoreturnInTracedBranchCheck.cpp
		${CMAKE_CURRENT_SOURCE_DIR}/src/UntracedStateInTracedBranchCheck.cpp)

function(nautilus_lint_library name)
	add_library(${name} MODULE ${LINT_SOURCES})
	target_include_directories(${name} PRIVATE src)
	target_include_directories(${name} SYSTEM PRIVATE ${NAUTILUS_CLANG_DEV_INCLUDE_DIRS})
	target_compile_definitions(${name} PRIVATE _GNU_SOURCE __STDC_CONSTANT_MACROS __STDC_FORMAT_MACROS __STDC_LIMIT_MACROS)
	# Override the global flags like the inlining pass: the plugin is loaded into clang / clang-tidy
	set_target_properties(${name} PROPERTIES
			COMPILE_OPTIONS "-fno-exceptions;-stdlib=libstdc++;-fno-sanitize=all"
			LINK_OPTIONS "-stdlib=libstdc++;-fno-sanitize=all"
			LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
endfunction()

nautilus_lint_library(NautilusTidy)
nautilus_lint_library(NautilusClangPlugin)
target_link_libraries(NautilusClangPlugin PRIVATE
		-Wl,--whole-archive ${NAUTILUS_CLANG_DEV_PREFIX}/lib/libclangTidyPlugin.a -Wl,--no-whole-archive
		${NAUTILUS_CLANG_DEV_PREFIX}/lib/libclangTidy.a
		${NAUTILUS_CLANG_DEV_PREFIX}/lib/libclangTidyUtils.a
		${clang_cpp_library}
		${llvm_library})
set_property(TARGET NautilusClangPlugin APPEND PROPERTY LINK_OPTIONS -Wl,--no-undefined)

if (ENABLE_TESTS)
	add_subdirectory(test)
endif ()

include(GNUInstallDirs)
install(
		TARGETS NautilusTidy NautilusClangPlugin
		EXPORT ${PROJECT_NAME}-config
		LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(FILES ${CMAKE_CURRENT_LIST_DIR}/cmake/NautilusLint.cmake
		DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME})
