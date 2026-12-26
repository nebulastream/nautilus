// Suppressions for known LLVM/MLIR internal memory leaks.
// LLVM uses static/global allocations for target info and JIT infrastructure
// that are intentionally never freed (reclaimed at process exit).
// These are not bugs in Nautilus code.

#if defined(__has_feature)
#if __has_feature(address_sanitizer) || __has_feature(leak_sanitizer)
#define HAS_SANITIZER 1
#endif
#elif defined(__SANITIZE_ADDRESS__)
#define HAS_SANITIZER 1
#endif

#ifdef HAS_SANITIZER
extern "C" const char* __lsan_default_suppressions() {
	return "leak:llvm::orc::LLJIT\n"
	       "leak:llvm::orc::SelfExecutorProcessControl\n"
	       "leak:llvm::X86TargetLowering\n"
	       "leak:llvm::X86LegalizerInfo\n"
	       "leak:llvm::LLVMContextImpl\n"
	       "leak:llvm::GIMatchTableExecutor\n"
	       "leak:mlir::ExecutionEngine\n"
	       "leak:llvm::Module::Module\n"
	       "leak:llvm::MCSubtargetInfo\n"
	       "leak:llvm::DataLayout\n"
	       "leak:llvm::detail::IEEEFloat\n"
	       "leak:createX86MCInstrInfo\n"
	       "leak:createX86MCRegisterInfo\n"
	       "leak:llvm::X86_MC::createX86MCSubtargetInfo\n"
	       "leak:LegacyLegalizerInfo\n"
	       "leak:GenericLLVMIRPlatformSupport\n"
	       "leak:llvm::TargetLoweringBase\n"
	       "leak:llvm::Function::Create\n"
	       "leak:llvm::Function::BuildLazyArguments\n"
	       "leak:llvm::MCCFIInstruction\n"
	       "leak:llvm::APFloat\n"
	       "leak:LegalityPredicates\n"
	       "leak:llvm::orc::EPCDynamicLibrarySearchGenerator\n"
	       "leak:llvm::orc::DynamicLibrarySearchGenerator\n"
	       "leak:llvm::orc::JITDylib\n"
	       "leak:llvm::orc::setUpGenericLLVMIRPlatform\n"
	       "leak:llvm::sys::getProcessTriple\n"
	       "leak:llvm::raw_ostream\n"
	       "leak:nautilus::compiler::mlir::MLIRCompilationBackend::compile\n"
	       "leak:llvm::allocate_buffer\n";
}
#endif

#if defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define HAS_THREAD_SANITIZER 1
#endif
#elif defined(__SANITIZE_THREAD__)
#define HAS_THREAD_SANITIZER 1
#endif

#ifdef HAS_THREAD_SANITIZER
// The bundled MLIR/LLVM is prebuilt without TSan instrumentation, so the
// synchronization inside its thread pool (std::future state inlined into LLVM)
// and its lock-free uniquing is invisible to TSan and every hand-off to an
// llvm-worker thread is reported as a race. Nautilus itself uses no futures.
//
// The same holds for libgcc, where the JIT registers the exception tables of its code: threads that compile at the same
// time insert them into one tree, whose nodes have locks that TSan does not see. `called_from_lib` ignores only the
// calls libgcc makes to malloc and memmove. `race` would hide every race of a destructor that runs while the stack is
// unwound, because libgcc is on the stack then.
extern "C" const char* __tsan_default_suppressions() {
	return "race:std::__future_base::_State_baseV2::_M_do_set\n"
	       "race:mlir::StorageUniquer\n"
	       "race:mlir::LLVM::detail::getAttrNameToKindMapping\n"
	       "called_from_lib:libgcc_s.so\n";
}
#endif
