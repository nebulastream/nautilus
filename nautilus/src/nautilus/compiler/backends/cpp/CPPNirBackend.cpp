#include "nautilus/compiler/backends/cpp/CPPNirBackend.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/compiler/backends/cpp/CPPCompiler.hpp"
#include "nautilus/compiler/backends/cpp/CPPExecutable.hpp"
#include "nautilus/compiler/backends/cpp/CPPNirLowering.hpp"
#include "nautilus/compiler/backends/nir/NirRuntime.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <string>
#include <string_view>
#include <unistd.h>
#include <vector>

namespace nautilus::compiler::cpp {

namespace {

/// `-O1` unless `optimizationLevel` says otherwise: most of a compile is the start of the compiler and the linker, so
/// `-O1` is no slower than `-O0 -g` was and the code runs several times faster. The levels above vectorize, for a
/// longer compile.
int optimizationLevel(const engine::Options& options) {
	const int defaultLevel = options.getOptionOrDefault("debug", false) ? 0 : 1;
	return std::clamp(options.getOptionOrDefault("optimizationLevel", defaultLevel), 0, 3);
}

std::vector<std::string> codegenFlags(int level) {
	std::vector<std::string> flags {"-O" + std::to_string(level)};
#ifdef __linux__
	// A frame larger than the guard page must not reach past it. Not every compiler does this by default. On macOS it
	// has no flag, and Clang always does it.
	flags.emplace_back("-fstack-clash-protection");
#ifdef __aarch64__
	// GCC expects a guard of 64 KiB there, but that of a thread is one page. Clang ignores this: it expects 4 KiB.
	flags.emplace_back("--param=stack-clash-protection-guard-size=12");
#endif
#endif
	if (level == 0) {
		flags.emplace_back("-g");
		return flags;
	}
	// The semantics of NIR, not of C++: a loop without side effects may run forever, and a multiplication and an
	// addition round separately on targets with a fused instruction as well.
	flags.insert(flags.end(), {"-fno-finite-loops", "-ffp-contract=off"});
	return flags;
}

} // namespace

std::unique_ptr<Executable> CPPNirBackend::compile(std::shared_ptr<const nir::Module> module,
                                                   const nirbackend::CompileContext& context) const {
	static std::atomic<uint64_t> counter {0};
	return compileNamed(std::move(module), context,
	                    "nir_" + std::to_string(::getpid()) + "_" + std::to_string(counter.fetch_add(1)));
}

nirbackend::LinkableResult CPPNirBackend::compileLinkable(const std::shared_ptr<const nir::Module>& module,
                                                          const nirbackend::LinkableRequest& request,
                                                          const nirbackend::CompileContext& context) const {
	nirbackend::LinkableResult result;
	// what the compiler calls on its own, and would then call the function of the module
	static constexpr std::string_view reserved[] = {"memcpy", "memmove", "memset", "memcmp",
	                                                "fmod",   "fmodf",   "abort",  "nautilus_rt_throw_arith"};
	for (const auto& function : module->functions) {
		auto name = request.prefix + std::string(module->name(function.nameId));
		if (function.visibility == static_cast<uint8_t>(nir::Visibility::Exported) &&
		    std::ranges::find(reserved, name) != std::end(reserved)) {
			result.names.push_back(std::move(name));
		}
	}
	if (!result.names.empty()) {
		result.reason = "exports";
		return result;
	}
	lowerNirToLinkableCpp(*nirbackend::legalizeExtensions(module, context), context.host, request, result);
	return result;
}

std::unique_ptr<Executable> CPPNirBackend::compileNamed(std::shared_ptr<const nir::Module> module,
                                                        const nirbackend::CompileContext& context,
                                                        const std::string& unit) const {
	if (context.cancellation != nullptr && context.cancellation->cancelled()) {
		return nullptr;
	}
	const auto backendStart = std::chrono::steady_clock::now();

	module = nirbackend::legalizeExtensions(std::move(module), context);
	const auto loweringStart = std::chrono::steady_clock::now();
	auto code = lowerNirToCpp(*module, context.host);
	context.dumpHandler.dump("after_c_generation", ".c", [&]() { return code; });
	if (context.statistics != nullptr) {
		context.statistics->recordTimingMs("cpp.loweringFromNir.ms", loweringStart);
		context.statistics->set("cpp.sourceSize.bytes", static_cast<int64_t>(code.size()));
	}

	const auto compileStart = std::chrono::steady_clock::now();
	const int level = optimizationLevel(context.options);
	auto compiler = CPPCompiler::create();
	auto library = compiler->compile("nautilus_" + unit, code, codegenFlags(level));
	if (context.statistics != nullptr) {
		context.statistics->recordTimingMs("cpp.compile.ms", compileStart);
		context.statistics->set("cpp.optimizationLevel", static_cast<int64_t>(level));
		context.statistics->recordTimingMs("backend.totalMs", backendStart);
	}
	return std::make_unique<CPPExecutable>(library, nirbackend::functionsNeedingCapture(*module), module,
	                                       FUNCTION_SYMBOL_PREFIX);
}

} // namespace nautilus::compiler::cpp
