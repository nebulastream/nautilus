
is_inlining_supported(NAUTILUS_INLINE_SUPPORTED)
if (NAUTILUS_INLINE_SUPPORTED)
    # Match llvm to the clang version. A toolchain without the LLVM development files of that version (a Clang next
    # to the LLVM of another release, as on the macOS runners) cannot build the pass: nautilus_inline() then does
    # nothing. The search stays here, after the MLIR backend has found its own LLVM, because it sets LLVM_DIR.
    find_package(LLVM ${CMAKE_CXX_COMPILER_VERSION} CONFIG QUIET)
    if (NOT LLVM_FOUND)
        message(WARNING "Nautilus function inlining needs the LLVM development files of the compiler (${CMAKE_CXX_COMPILER_VERSION}); they were not found and inlining will not be applied. You can safely ignore this warning.")
        set(NAUTILUS_INLINE_SUPPORTED_CACHED FALSE CACHE INTERNAL
                "Whether the Nautilus inlining plugin is supported on this host/toolchain")
        return()
    endif ()
    add_library(InliningPass SHARED FunctionInliningPass.cpp InliningUtils.cpp)

    target_include_directories(InliningPass PRIVATE
            $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
            $<INSTALL_INTERFACE:src/nautilus/>)

    target_include_directories(InliningPass PRIVATE ${LLVM_INCLUDE_DIRS})
    target_compile_definitions(InliningPass PRIVATE ${LLVM_DEFINITIONS})
    set_target_properties(InliningPass PROPERTIES
            COMPILE_OPTIONS "-Wno-unused-parameter;-Wno-unused-variable;-Wno-extra-semi;-Wno-deprecated-copy-with-dtor;-stdlib=libstdc++;-fno-sanitize=all"
            LINK_OPTIONS "-stdlib=libstdc++;-fno-sanitize=all"
    ) #override global compile and link flags for the pass

    target_link_libraries(InliningPass
            "$<$<PLATFORM_ID:Darwin>:-undefined dynamic_lookup>")

    set_target_properties(InliningPass PROPERTIES
            LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/lib
    )

    add_custom_target(InliningPassDependency
            DEPENDS $<TARGET_FILE:InliningPass>
    )
endif ()
