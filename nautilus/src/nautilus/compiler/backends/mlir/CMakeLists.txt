
if (ENABLE_MLIR_BACKEND)
    find_package(MLIR REQUIRED CONFIG)
    message(STATUS MLIR_INCLUDE_DIRS=${MLIR_INCLUDE_DIRS})
    target_include_directories(nautilus SYSTEM PRIVATE
            $<BUILD_INTERFACE:${MLIR_INCLUDE_DIRS}>
            $<INSTALL_INTERFACE:include/nautilus/>)
    add_compile_definitions(MLIR_COMPILER)
    get_property(mlir_libs GLOBAL PROPERTY MLIR_ALL_LIBS)
    get_property(dialect_libs GLOBAL PROPERTY MLIR_DIALECT_LIBS)
    get_property(conversion_libs GLOBAL PROPERTY MLIR_CONVERSION_LIBS)
    get_property(extension_libs GLOBAL PROPERTY MLIR_EXTENSION_LIBS)
    message(STATUS "Using MLIRConfig.cmake in: ${MLIR_DIR}")
    message(STATUS "mlir_libs: ${mlir_libs}")
    message(STATUS "dialect_libs: ${dialect_libs}")
    message(STATUS "conversion_libs: ${conversion_libs}")
    message(STATUS "extension_libs: ${extension_libs}")
    # Native codegen libs (host target backend + asm printer); used to be
    # pulled in transitively via MLIRExecutionEngine.
    llvm_map_components_to_libnames(nautilus_llvm_native_libs native)

    target_link_libraries(nautilus
            PRIVATE
            # MLIRExecutionEngine is deliberately NOT linked: Nautilus drives
            # LLJIT directly via our own MLIRJit wrapper (see jit/).
            MLIRTargetLLVMIRExport                  # translateModuleToLLVMIR
            MLIRBuiltinToLLVMIRTranslation          # registerBuiltinDialectTranslation
            MLIRLLVMToLLVMIRTranslation             # registerLLVMDialectTranslation
            MLIRFuncAllExtensions
            # LLVM libs for our direct LLJIT build.
            LLVMPasses                             # PassBuilder: user-selected LLVM pass pipelines
            LLVMOrcJIT
            LLVMExecutionEngine
            LLVMJITLink                            # JITLink-based object linking
            LLVMOrcDebugging                       # GDB JIT interface; DebugInfoPreservationPlugin + createDWARFContext
            LLVMOrcTargetProcess                   # llvm_orc_registerJITLoaderPerf{Start,End,Impl} (perf jitdump)
            ${nautilus_llvm_native_libs}
            # Dialects
            MLIRMathToLLVM
            MLIRFuncToLLVM
            MLIRReconcileUnrealizedCasts
            # Debug info: LocationSnapshot in MLIRTransforms, DIScopeForLLVMFuncOp in MLIRLLVMIRTransforms.
            MLIRTransforms
            MLIRLLVMIRTransforms
    )

    add_subdirectory(debug)
    add_subdirectory(intrinsics)
    add_subdirectory(jit)
    add_source_files(nautilus
            MLIRCompilationBackend.cpp
            MLIRNirBackend.cpp
            MLIRNirLowering.cpp
            MLIRPayload.cpp
            LinkNames.cpp
            MLIRLinkable.cpp
            ObjectCompiler.cpp
            MachOObject.cpp
            PayloadObject.cpp
            SymbolPolicy.cpp
            ExceptionPersonality.cpp
            MLIRThreadState.cpp
            MLIRExecutable.cpp
            MLIRPassManager.cpp
            LLVMIROptimizer.cpp
            LoopCounterHiding.cpp
            JITCompiler.cpp
            LLVMBackendHooks.cpp
            PropagatePersonalityPass.cpp
            ThreadTargetMachineCompiler.cpp
    )
    # Every file built with -fno-rtti (here, in jit/ and in debug/) is also built with -fno-exceptions, like LLVM.
    # Otherwise the inline functions of libc++ that throw (std::vector growing) make Clang emit the typeinfo of
    # std::exception into the object. On Apple targets that copy is hidden, the linker binds every
    # `catch (const std::exception&)` of the binary to it, and none catches a std::runtime_error anymore.
    # PropagatePersonalityPass subclasses mlir::PassWrapper; MLIR is built with
    # -fno-rtti and does not export typeinfo for mlir::Pass (see debug/).
    get_filename_component(_nautilus_target_dir
            "${CMAKE_CURRENT_LIST_DIR}/../../../../.."
            ABSOLUTE)
    set_source_files_properties(
            ${CMAKE_CURRENT_SOURCE_DIR}/PropagatePersonalityPass.cpp
            DIRECTORY ${_nautilus_target_dir}
            PROPERTIES COMPILE_OPTIONS "-fno-rtti;-fno-exceptions"
    )
    # MachOObject handles an llvm::Error with a template of LLVM, which refers to the typeinfo of llvm::ErrorInfoBase
    # where it is not optimized.
    set_source_files_properties(
            ${CMAKE_CURRENT_SOURCE_DIR}/MachOObject.cpp
            DIRECTORY ${_nautilus_target_dir}
            PROPERTIES COMPILE_OPTIONS "-fno-rtti;-fno-exceptions"
    )
    # ThreadTargetMachineCompiler subclasses llvm::orc::IRCompileLayer::IRCompiler, which LLVM (built with -fno-rtti)
    # does not export typeinfo for either.
    set_source_files_properties(
            ${CMAKE_CURRENT_SOURCE_DIR}/ThreadTargetMachineCompiler.cpp
            DIRECTORY ${_nautilus_target_dir}
            PROPERTIES COMPILE_OPTIONS "-fno-rtti;-fno-exceptions"
    )
endif ()

