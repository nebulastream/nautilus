include(${CMAKE_CURRENT_LIST_DIR}/cmake/NautilusCallSites.cmake)
include(GNUInstallDirs)

# Installed also without the pass, as nautilusConfig.cmake includes it.
install(FILES ${CMAKE_CURRENT_LIST_DIR}/cmake/NautilusCallSites.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/${PROJECT_NAME})

# The API of LLVM passes changes between major versions: check a new one before adding it here.
if (NOT (CMAKE_CXX_COMPILER_ID STREQUAL "Clang"
        AND CMAKE_CXX_COMPILER_VERSION VERSION_GREATER_EQUAL "19"
        AND CMAKE_CXX_COMPILER_VERSION VERSION_LESS "23"))
    message(STATUS "KeepCallSitesPass is not built: it needs clang 19 to 22")
    return()
endif ()
add_subdirectory(pass)
if (NOT TARGET KeepCallSitesPass)
    message(STATUS "KeepCallSitesPass is not built: the LLVM development files of clang ${CMAKE_CXX_COMPILER_VERSION} "
            "were not found")
    return()
endif ()

install(TARGETS KeepCallSitesPass
        EXPORT ${PROJECT_NAME}-config
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
        RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

if (ENABLE_TESTS)
    add_subdirectory(test)
endif ()
