# In a directory of its own, after the MLIR backend has found its LLVM, because find_package sets LLVM_DIR and more.
find_package(LLVM ${CMAKE_CXX_COMPILER_VERSION} CONFIG QUIET)
if (NOT LLVM_FOUND)
    return()
endif ()
add_library(KeepCallSitesPass SHARED KeepCallSitesPass.cpp)
target_include_directories(KeepCallSitesPass SYSTEM PRIVATE ${LLVM_INCLUDE_DIRS})
target_compile_definitions(KeepCallSitesPass PRIVATE ${LLVM_DEFINITIONS})
# Loaded into clang, so built like it and not with the flags of this project (sanitizers, libc++).
set_target_properties(KeepCallSitesPass PROPERTIES
        COMPILE_OPTIONS "-Wno-unused-parameter;-stdlib=libstdc++;-fno-rtti;-fno-sanitize=all"
        LINK_OPTIONS "-stdlib=libstdc++;-fno-sanitize=all"
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib)
target_link_libraries(KeepCallSitesPass PRIVATE "$<$<PLATFORM_ID:Darwin>:-undefined dynamic_lookup>")
# For the targets that are compiled with the pass: a dependency on the library alone does not order their sources behind it.
add_custom_target(KeepCallSitesPassDependency DEPENDS $<TARGET_FILE:KeepCallSitesPass>)
