# A project that uses an installed Nautilus, as an embedder does. check_package.cmake installs, builds and runs it.
cmake_minimum_required(VERSION 3.25)
project(nautilus-package-consumer LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(nautilus ${EXPECTED_VERSION} EXACT REQUIRED)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE nautilus::nautilus)
if (TARGET nautilus::nautilus-cache)
    target_link_libraries(consumer PRIVATE nautilus::nautilus-cache)
    target_compile_definitions(consumer PRIVATE WITH_CACHE)
endif ()
