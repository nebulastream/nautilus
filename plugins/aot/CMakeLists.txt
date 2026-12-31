# nautilus-aot: compiles modules ahead of time into objects for programs without an engine (docs/aot.md).
include(GNUInstallDirs)

add_library(nautilus-aot)
target_sources(nautilus-aot PRIVATE
        src/BindingContext.cpp
        src/Emit.cpp
        src/Header.cpp
        src/LinkSymbolNamer.cpp)
target_include_directories(nautilus-aot PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:include/>)
# the plugin reads modules and generates code with what the core has for that
target_include_directories(nautilus-aot PRIVATE
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src>
        $<BUILD_INTERFACE:${nautilus_SOURCE_DIR}/nautilus/src>)
target_link_libraries(nautilus-aot PUBLIC nautilus)
target_link_libraries(nautilus-aot PRIVATE fmt::fmt)
if (ENABLE_LOGGING)
    target_link_libraries(nautilus-aot PRIVATE spdlog::spdlog)
endif ()

if (ENABLE_MLIR_BACKEND)
    find_package(MLIR REQUIRED CONFIG)
    target_sources(nautilus-aot PRIVATE src/mlir/Linkable.cpp src/mlir/LinkNames.cpp src/mlir/MachOObject.cpp)
    target_include_directories(nautilus-aot SYSTEM PRIVATE $<BUILD_INTERFACE:${MLIR_INCLUDE_DIRS}>)
    # It handles an llvm::Error with a template of LLVM, which refers to the typeinfo of llvm::ErrorInfoBase where it is
    # not optimized. LLVM is built without RTTI.
    set_source_files_properties(src/mlir/MachOObject.cpp PROPERTIES COMPILE_OPTIONS "-fno-rtti;-fno-exceptions")
else ()
    target_sources(nautilus-aot PRIVATE src/NoBackend.cpp)
endif ()

if (TARGET nautilus-c-api)
    nautilus_plugin_c_api(nautilus-aot src/AotCApi.cpp)
endif ()

add_library(${PROJECT_NAME}::nautilus-aot ALIAS nautilus-aot)

if (NAUTILUS_AOT_OBJECTS)
    add_subdirectory(tool)
endif ()
if (ENABLE_TESTS)
    add_subdirectory(test)
endif ()

install(TARGETS nautilus-aot
        EXPORT ${PROJECT_NAME}-config
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(DIRECTORY ${CMAKE_CURRENT_LIST_DIR}/include/nautilus/
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR}/nautilus)
install(FILES ${CMAKE_CURRENT_LIST_DIR}/cmake/NautilusAot.cmake ${CMAKE_CURRENT_LIST_DIR}/cmake/NautilusAotCopy.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME})
