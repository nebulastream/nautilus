# Standalone project against an installed Nautilus (see run.sh). One build per Nautilus installation
# (ENABLE_SHORT_CIRCUIT_BOOL off / on) and host optimization level.
cmake_minimum_required(VERSION 3.24)
project(bool-difftest CXX)
set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# The installed nautilus target names the MLIR libraries without a path
find_package(MLIR CONFIG REQUIRED)
link_directories(${LLVM_LIBRARY_DIRS})
find_package(nautilus CONFIG REQUIRED)

set(HOST_OPT "-O2" CACHE STRING "Optimization level of the traced code (the host compiler's, not Nautilus's)")
set(GENERATED_DIR "" CACHE PATH "Directory with Generated.hpp and its .cpp files (gen.py)")

file(GLOB generated_sources "${GENERATED_DIR}/*.cpp")
add_executable(bool-difftest Main.cpp ${generated_sources})
target_include_directories(bool-difftest PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
if (GENERATED_DIR)
    target_include_directories(bool-difftest PRIVATE ${GENERATED_DIR})
endif ()
target_compile_options(bool-difftest PRIVATE ${HOST_OPT} -Wno-unused-variable -Wno-unused-but-set-variable)
target_compile_definitions(bool-difftest PRIVATE BDT_HOST_OPT="${HOST_OPT}")
target_link_libraries(bool-difftest PRIVATE nautilus::nautilus)
