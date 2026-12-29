
if(CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64|i[3-6]86")
    set(ASMJIT_LOWERING_SRC X64NirLowering.cpp X64PostRAPeepholePass.cpp)
else()
    set(ASMJIT_LOWERING_SRC A64NirLowering.cpp A64PostRAPeepholePass.cpp A64MemOffsetLegalizationPass.cpp
        A64BranchRangeLegalizationPass.cpp)
endif()

add_source_files(nautilus
        AsmJitCompilationBackend.cpp
        AsmJitNirBackend.cpp
        AsmJitExtensionLowering.cpp
        ${ASMJIT_LOWERING_SRC}
        AsmJitExecutable.cpp
        intrinsics/AsmJitBackendIntrinsic.cpp
        intrinsics/AsmJitCopyIntrinsics.cpp
)

target_link_libraries(nautilus PRIVATE asmjit)
