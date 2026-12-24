

if (ENABLE_TBC_BACKEND)
    # Outgoing external calls are marshaled through dyncall's forward-call VM,
    # which builds call frames in data memory and never generates code. Incoming
    # native entry points come from the shared NativeClosure component (wired up
    # one directory above), whose libffi configuration is likewise codegen-free.
    target_link_libraries(nautilus PRIVATE dyncall_s)

    add_source_files(nautilus
            TBCBackend.cpp
            TBCClosure.cpp
            TBCCode.cpp
            TBCExecutable.cpp
            TBCInterpreter.cpp
            TBCLoweringProvider.cpp
            TBCNirBackend.cpp
            TBCNirLowering.cpp
            TBCProgramSetup.cpp
            TBCVm.cpp
    )

    # The project keeps frame pointers for its unwinders. The handlers of the interpreter's opcodes are leaves that run
    # a handful of instructions each, and setting up a frame in every one of them costs about a tenth of the dispatch;
    # the handlers that call something keep theirs. A multiplication and an addition in one handler round separately.
    if (CMAKE_CXX_COMPILER_ID MATCHES "Clang|GNU" AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64|aarch64|arm64|ARM64)$")
        set_property(SOURCE ${CMAKE_CURRENT_SOURCE_DIR}/TBCInterpreter.cpp TARGET_DIRECTORY nautilus
                APPEND PROPERTY COMPILE_OPTIONS -momit-leaf-frame-pointer -ffp-contract=off)
    endif ()

    if (ENABLE_TBC_JIT)
        # Copy-and-patch JIT execution mode (tbc.mode=jit): stitches
        # pre-compiled stencils (jit/generated/*.inc, regenerated via
        # tools/stencils/build_stencils.py) into executable memory managed by
        # asmjit's JitAllocator. TBCStencilSource.cpp is deliberately NOT
        # listed: it is the offline input to the stencil extractor.
        target_link_libraries(nautilus PRIVATE asmjit)
        add_source_files(nautilus
                jit/TBCJit.cpp
                jit/TBCStencilHelpers.cpp
                jit/TBCStencils.cpp
                jit/TBCStitcher.cpp
        )

        # Regenerate the checked-in stencil tables (requires clang >= 19 and
        # its llvm-readobj and llvm-objdump; normal builds never need these).
        add_custom_target(tbc-regen-stencils
                COMMAND ${CMAKE_COMMAND} -E env python3
                ${CMAKE_CURRENT_SOURCE_DIR}/../../../../../../tools/stencils/build_stencils.py
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                COMMENT "Regenerating tbc copy-and-patch stencil tables"
                VERBATIM)
    endif ()
endif ()
