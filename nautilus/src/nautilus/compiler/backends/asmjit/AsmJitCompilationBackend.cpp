#include "nautilus/compiler/backends/asmjit/AsmJitCompilationBackend.hpp"
#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/backends/asmjit/AsmJitNirBackend.hpp"

namespace nautilus::compiler::asmjit {

std::unique_ptr<Executable> AsmJitCompilationBackend::compile(const CompilationUnit& unit,
                                                              const DumpHandler& dumpHandler,
                                                              const engine::Options& options,
                                                              CompilationStatistics* statistics,
                                                              const nirbackend::CancellationToken* cancellation) const {
	// a pointer of the module is an address, a symbol or a build id; the options hold what resolves them
	const nirbackend::CompileContext context {dumpHandler, options, statistics, cancellation,
	                                          nirbackend::hostEnvironmentFor(unit.importLink.get(), options)};
	return AsmJitNirBackend().compile(unit.module, context);
}

} // namespace nautilus::compiler::asmjit
