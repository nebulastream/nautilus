#include "nautilus/compiler/backends/mlir/MLIRCompilationBackend.hpp"
#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/backends/mlir/MLIRNirBackend.hpp"

namespace nautilus::compiler::mlir {

std::unique_ptr<Executable> MLIRCompilationBackend::compile(const CompilationUnit& unit, const DumpHandler& dumpHandler,
                                                            const engine::Options& options,
                                                            CompilationStatistics* statistics,
                                                            const nirbackend::CancellationToken* cancellation) const {
	// a pointer of the module is an address, a symbol or a build id; the options hold what resolves them
	const nirbackend::CompileContext context {dumpHandler, options, statistics, cancellation,
	                                          nirbackend::hostEnvironmentFor(unit.importLink.get(), options)};
	return MLIRNirBackend().compileNamed(unit.module, context, unit.id);
}

} // namespace nautilus::compiler::mlir
