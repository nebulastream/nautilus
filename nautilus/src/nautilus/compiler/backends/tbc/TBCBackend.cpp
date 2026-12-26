#include "nautilus/compiler/backends/tbc/TBCBackend.hpp"
#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/backends/tbc/TBCNirBackend.hpp"

namespace nautilus::compiler::tbc {

std::unique_ptr<Executable> TBCBackend::compile(const CompilationUnit& unit, const DumpHandler& dumpHandler,
                                                const engine::Options& options, CompilationStatistics* statistics,
                                                const nirbackend::CancellationToken* cancellation) const {
	// a pointer of the module is an address, a symbol or a build id; the options hold what resolves them
	const nirbackend::CompileContext context {dumpHandler, options, statistics, cancellation,
	                                          nirbackend::hostEnvironmentFor(unit.importLink.get(), options)};
	return TBCNirBackend().compile(unit.module, context);
}

} // namespace nautilus::compiler::tbc
