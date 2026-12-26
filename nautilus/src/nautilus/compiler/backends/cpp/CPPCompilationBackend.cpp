#include "nautilus/compiler/backends/cpp/CPPCompilationBackend.hpp"
#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/backends/cpp/CPPNirBackend.hpp"

namespace nautilus::compiler::cpp {

std::unique_ptr<Executable> CPPCompilationBackend::compile(const CompilationUnit& unit, const DumpHandler& dumpHandler,
                                                           const engine::Options& options,
                                                           CompilationStatistics* statistics,
                                                           const nirbackend::CancellationToken* cancellation) const {
	// a pointer of the module is an address, a symbol or a build id; the options hold what resolves them
	const nirbackend::CompileContext context {dumpHandler, options, statistics, cancellation,
	                                          nirbackend::hostEnvironmentFor(unit.importLink.get(), options)};
	return CPPNirBackend().compileNamed(unit.module, context, unit.id);
}

} // namespace nautilus::compiler::cpp
