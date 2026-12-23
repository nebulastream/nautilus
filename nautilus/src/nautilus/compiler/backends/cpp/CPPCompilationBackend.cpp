
#include "nautilus/compiler/backends/cpp/CPPCompilationBackend.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/compiler/backends/CapturedExceptionTransport.hpp"
#include "nautilus/compiler/backends/cpp/CPPCompiler.hpp"
#include "nautilus/compiler/backends/cpp/CPPExecutable.hpp"
#include "nautilus/compiler/backends/cpp/CPPLoweringProvider.hpp"
#include "nautilus/compiler/backends/cpp/CPPNirBackend.hpp"
#include <chrono>
#include <iostream>
namespace nautilus::compiler::cpp {

std::unique_ptr<Executable> CPPCompilationBackend::compile(const std::shared_ptr<ir::IRGraph>& ir,
                                                           const DumpHandler& dumpHandler,
                                                           const engine::Options& options,
                                                           CompilationStatistics* statistics,
                                                           const nirbackend::CancellationToken* cancellation) const {
	// The graph of the NIR front end carries the module and no IR: it compiles natively (M4.3)
	if (ir->getNirModule() != nullptr && ir->getFunctionOperations().empty()) {
		auto module = std::static_pointer_cast<const nir::Module>(ir->getNirModule());
		// a pointer of the module is an address, a symbol or a build id; the options hold what resolves them
		const nirbackend::CompileContext context {dumpHandler, options, statistics, cancellation,
		                                          nirbackend::hostEnvironmentFor(ir->getImportLink(), options)};
		return CPPNirBackend().compileNamed(std::move(module), context, ir->getId());
	}
	const auto backendStart = std::chrono::steady_clock::now();

	const auto loweringStart = std::chrono::steady_clock::now();
	auto code = CPPLoweringProvider::lower(ir);
	dumpHandler.dump("after_c_generation", ".c", [&]() { return code; });
	if (statistics != nullptr) {
		statistics->recordTimingMs("cpp.loweringFromIR.ms", loweringStart);
		statistics->set("cpp.sourceSize.bytes", static_cast<int64_t>(code.size()));
	}

	const auto compileStart = std::chrono::steady_clock::now();
	auto compiler = CPPCompiler::create();
	// Not optimized: the 0.3 lowering prints signed arithmetic and typed pointer accesses, which only mean what the IR
	// says as long as the compiler does not exploit their undefined cases.
	auto res = compiler->compile("nautilus_" + ir->getId(), code, {"-g"});
	if (statistics != nullptr) {
		statistics->recordTimingMs("cpp.compile.ms", compileStart);
		statistics->recordTimingMs("backend.totalMs", backendStart);
	}
	return std::make_unique<CPPExecutable>(res, CapturedExceptionTransport::functionsNeedingCapture(*ir));
}

} // namespace nautilus::compiler::cpp
