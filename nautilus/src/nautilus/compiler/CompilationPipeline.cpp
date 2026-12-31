#include "nautilus/compiler/CompilationPipeline.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/common/Deterministic.hpp"
#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/RemovedOptions.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/config.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/link/LinkSession.hpp"
#include "nautilus/logging.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <fmt/chrono.h>
#include <fmt/format.h>
#include <fstream>
#include <iomanip>
#include <mutex>
#include <random>
#include <set>
#include <sstream>
#include <string>

#ifdef ENABLE_COMPILER

#include "nautilus/CompilableFunction.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Eligibility.hpp"
#include "nautilus/nir/Graph.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/Passes.hpp"
#include "nautilus/persist/Persistence.hpp"
#include "nautilus/tracing/CopyAttribution.hpp"
#include "nautilus/tracing/SourceLocations.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include "nautilus/tracing/tag/SourceLocationResolver.hpp"
#endif

namespace nautilus::compiler {

CompilationPipeline::CompilationPipeline(engine::Options options, common::ArenaPool& traceArenaPool)
    : options(std::move(options)), backends(CompilationBackendRegistry::getInstance()),
      traceArenaPool_(&traceArenaPool) {
}

CompilationPipeline::~CompilationPipeline() = default;

#if defined(ENABLE_COMPILER) && defined(ENABLE_TRACING)

std::string createCompilationUnitID() {
	if (common::deterministicMode()) {
		// the same shape as below, from a counter: no clock, no entropy source, no dependence on when a second ends
		static std::atomic<uint64_t> counter {0};
		return fmt::format("1970-01-01_00-00-00.000000000_#{:07X}", counter.fetch_add(1) & 0xFFFFFFF);
	}
	// `<local date and time to the clock's precision>_#<7 hex digits>`. Every
	// compile makes two of these, so neither part may cost much: a
	// std::random_device opens the system's entropy source each time it is
	// constructed, and formatting the calendar part is most of the rest.
	const auto now = std::chrono::system_clock::now();
	const auto second = std::chrono::floor<std::chrono::seconds>(now);
	thread_local std::chrono::sys_seconds formattedSecond {};
	thread_local std::string formattedPrefix;
	if (formattedPrefix.empty() || second != formattedSecond) {
		formattedPrefix = fmt::format(fmt::runtime("{:%Y-%m-%d_%H-%M-%S}"), second);
		formattedSecond = second;
	}
	// The sub-second digits, as many as fmt prints for the clock's period.
	constexpr auto fractionDigits = [] {
		int digits = 0;
		for (auto den = std::chrono::system_clock::period::den; den > 1; den /= 10) {
			++digits;
		}
		return digits;
	}();
	const auto fraction = (now - second).count();

	// One process-wide splitmix64 sequence, seeded once: distinct suffixes for
	// every compile in this process, unpredictable across processes.
	static std::atomic<uint64_t> state = [] {
		std::random_device device;
		return (static_cast<uint64_t>(device()) << 32) | device();
	}();
	uint64_t mixed = state.fetch_add(0x9E3779B97F4A7C15ull, std::memory_order_relaxed) + 0x9E3779B97F4A7C15ull;
	mixed = (mixed ^ (mixed >> 30)) * 0xBF58476D1CE4E5B9ull;
	mixed = (mixed ^ (mixed >> 27)) * 0x94D049BB133111EBull;
	mixed ^= mixed >> 31;
	char suffix[7];
	for (auto& digit : suffix) {
		digit = "0123456789ABCDEF"[mixed & 0xF];
		mixed >>= 4;
	}

	if constexpr (fractionDigits == 0) {
		return fmt::format("{}_#{}", formattedPrefix, std::string_view(suffix, sizeof(suffix)));
	} else {
		return fmt::format("{}.{:0{}}_#{}", formattedPrefix, fraction, fractionDigits,
		                   std::string_view(suffix, sizeof(suffix)));
	}
}

namespace {

/// The `tracing.*` statistics of one trace.
void recordTracingStatistics(CompilationStatistics& statistics, const tracing::TracingStatistics& t) {
	// kept as the plain struct and turned into entries when the statistics are read
	statistics.defer([t](CompilationStatistics& s) {
		s.set("tracing.iterations", static_cast<int64_t>(t.iterations));
		s.set("tracing.replayedOperations", static_cast<int64_t>(t.replayedOperations));
		s.set("tracing.snapshots", static_cast<int64_t>(t.snapshots));
		s.set("tracing.operations", static_cast<int64_t>(t.operations));
		s.set("tracing.pausedOperations", static_cast<int64_t>(t.pausedOperations));
		s.set("tracing.copies", static_cast<int64_t>(t.copies()));
		s.set("tracing.copies.construct", static_cast<int64_t>(t.copiesConstruct));
		s.set("tracing.copies.assign", static_cast<int64_t>(t.copiesAssign));
		s.set("tracing.copies.explicit", static_cast<int64_t>(t.copiesExplicit));
		s.set("tracing.scopes", static_cast<int64_t>(t.scopes));
		s.set("tracing.maxScopeIterations", static_cast<int64_t>(t.maxScopeIterations));
		s.set("tracing.firstRun.ms", t.firstRunMs);
		s.set("tracing.rerun.ms", t.rerunMs);
		s.set("tracing.rerun.follow.ms", t.rerunFollowMs);
		s.set("tracing.rerun.record.ms", t.rerunRecordMs);
		s.set("tracing.rerun.paused.ms", t.rerunPausedMs);
		// the share of the pass time that went into re-runs (0 when nothing ran twice): the target of R1-R4
		const double passes = t.firstRunMs + t.rerunMs;
		s.set("tracing.rerun.share", passes > 0 ? t.rerunMs / passes : 0.0);
		s.set("tracing.unwoundPasses", static_cast<int64_t>(t.unwoundPasses));
		s.set("tracing.unwindFallbacks", static_cast<int64_t>(t.unwindFallbacks));
		s.set("tracing.constructs", static_cast<int64_t>(t.constructs));
		s.set("tracing.constructRestarts", static_cast<int64_t>(t.constructRestarts));
		s.set("tracing.shortCircuits", static_cast<int64_t>(t.shortCircuits));
	});
}

/// The warnings of the tracer (docs/diagnostics.md) as `diagnostics.count` and
/// `diagnostics.<n>.{code,message,hint,location}`.
void recordTracingDiagnostics(CompilationStatistics& statistics, const std::vector<tracing::TracingDiagnostic>& list) {
	statistics.set("diagnostics.count", static_cast<int64_t>(list.size()));
	for (size_t i = 0; i < list.size(); ++i) {
		const auto prefix = "diagnostics." + std::to_string(i) + ".";
		statistics.set(prefix + "code", list[i].code);
		statistics.set(prefix + "message", list[i].message);
		statistics.set(prefix + "hint", list[i].hint);
		statistics.set(prefix + "location", list[i].location());
	}
}

/// Throws if `module` does not verify; `what` names the module in the message.
void verifyOrThrow(const nir::Module& module, const std::string& what, const nir::Module* from = nullptr) {
	auto diagnostics = nir::verify(module);
	if (diagnostics.empty()) {
		return;
	}
	std::string message = what + " does not verify:";
	for (const auto& d : diagnostics) {
		message += "\n  " + d.str();
	}
	message += "\n" + nir::print(module);
	if (from != nullptr) {
		message += "\nfrom\n" + nir::print(*from);
	}
	throw RuntimeException(message);
}

/// The conversion of a pre-SSA module (03-conversion-and-passes.md), with its statistics, the verification of its
/// result when `verify` is set and the recorded attribute bits when `attributesFile` names a file.
/// `owned` is `pre` if the caller does not need it afterwards, else null.
nir::Module convertToSSA(const nir::Module& pre, nir::Module* owned, const engine::ModuleOptions& moduleOptions,
                         CompilationStatistics* statistics, bool verify, const std::string& attributesFile) {
	conversion::ConversionStatistics conversionStats;
	const auto conversionStart = std::chrono::steady_clock::now();
	nir::Module ssa;
	try {
		const conversion::ConversionOptions options {
		    .countExceptionHandling = moduleOptions.getOptionOrDefault("ir.exceptionStatistics", false),
		    .useExtensionTraits =
		        !moduleOptions.hasIrOptions() || moduleOptions.getOptionOrDefault("ir.extensionTraits", true)};
		// with `verify` the input is printed if the conversion fails
		ssa = owned != nullptr && !verify ? conversion::convert(std::move(*owned), options, &conversionStats)
		                                  : conversion::convert(pre, options, &conversionStats);
	} catch (const std::exception& e) {
		if (!verify) {
			throw;
		}
		throw RuntimeException(std::string(e.what()) + "\nwhile converting\n" + nir::print(pre));
	}
	if (statistics != nullptr) {
		statistics->recordTimingMs("conversion.ms", conversionStart);
		statistics->defer([conversionStats](CompilationStatistics& s) {
			// the exception handling of the call sites (06 §3.2, §6): what the trace recorded, which is what 0.3
			// emitted, and what is left after the conversion dropped the unwind entries of callees that cannot throw
			s.set("exceptions.callSites", static_cast<int64_t>(conversionStats.callSites));
			s.set("exceptions.mayUnwindCallSites", static_cast<int64_t>(conversionStats.mayUnwindCallSites));
			s.set("exceptions.cleanupCallSites", static_cast<int64_t>(conversionStats.cleanupCallSites));
			s.set("exceptions.captureThunks", static_cast<int64_t>(conversionStats.captureThunks));
			s.set("exceptions.mlirThunks", static_cast<int64_t>(conversionStats.mlirThunks));
			s.set("exceptions.share", conversionStats.callSites == 0
			                              ? 0.0
			                              : double(conversionStats.mayUnwindCallSites) / conversionStats.callSites);
			s.set("exceptions.recorded.mayUnwindCallSites",
			      static_cast<int64_t>(conversionStats.mayUnwindCallSites + conversionStats.droppedUnwinds));
			s.set("exceptions.recorded.captureThunks",
			      static_cast<int64_t>(conversionStats.captureThunks + conversionStats.droppedCaptureThunks));
			s.set("exceptions.checkedDivisions", static_cast<int64_t>(conversionStats.checkedDivisions));
			s.set("conversion.uncheckedDivisions", static_cast<int64_t>(conversionStats.uncheckedDivisions));
			s.set("conversion.provenDivisions", static_cast<int64_t>(conversionStats.provenDivisions));
			s.set("conversion.throwingDivisions", static_cast<int64_t>(conversionStats.throwingDivisions));
			s.set("conversion.droppedUnwinds", static_cast<int64_t>(conversionStats.droppedUnwinds));
			s.set("conversion.declaredFunctions", static_cast<int64_t>(conversionStats.declaredFunctions));
			s.set("conversion.instructions", static_cast<int64_t>(conversionStats.instructions));
			s.set("conversion.phis", static_cast<int64_t>(conversionStats.phis));
			s.set("conversion.removedPhis", static_cast<int64_t>(conversionStats.removedPhis));
			s.set("conversion.folded", static_cast<int64_t>(conversionStats.folded));
			s.set("conversion.cse", static_cast<int64_t>(conversionStats.cse));
			s.set("conversion.combinedConstants", static_cast<int64_t>(conversionStats.combinedConstants));
			s.set("conversion.mergedBlocks", static_cast<int64_t>(conversionStats.mergedBlocks));
			s.set("conversion.refoldSweeps", static_cast<int64_t>(conversionStats.refoldSweeps));
			s.set("conversion.refoldedInsts", static_cast<int64_t>(conversionStats.refoldedInsts));
			s.set("conversion.deadBlocks", static_cast<int64_t>(conversionStats.deadBlocks));
			s.set("conversion.deadValues", static_cast<int64_t>(conversionStats.deadValues));
			s.set("conversion.foldedBranches", static_cast<int64_t>(conversionStats.foldedBranches));
			s.set("conversion.loops", static_cast<int64_t>(conversionStats.loops));
			// no optional pass has run yet; the passes that do set the key themselves (03 §6)
			if (!s.containsDirect("irPasses.pipelineIterations")) {
				s.set("irPasses.pipelineIterations", int64_t {0});
			}
		});
	}
	if (verify) {
		verifyOrThrow(ssa, "the SSA NIR converted from the trace", &pre);
	}
	if (!attributesFile.empty()) {
		// the guarantee bits the attribute pre-pass derived, one line per internal function: name, bits
		std::ofstream out(attributesFile, std::ios::app);
		for (const auto& f : ssa.functions) {
			if (f.visibility == static_cast<uint8_t>(nir::Visibility::Internal)) {
				out << ssa.name(f.nameId) << '\t' << (f.attrs & nir::GUARANTEE_MASK) << '\n';
			}
		}
	}
	(void) moduleOptions;
	return ssa;
}

/// What a pipeline of passes did, added to the statistics under `irPasses.*`.
void recordPassStatistics(CompilationStatistics& statistics, const passes::PipelineReport& report) {
	auto addMs = [&](const std::string& key, double ms) {
		const auto* existing = statistics.findDirect(key);
		statistics.set(key, ms + (existing != nullptr && std::holds_alternative<double>(*existing)
		                              ? std::get<double>(*existing)
		                              : 0.0));
	};
	// (what the conversion deferred has the count of a compile without passes, 0, and is not read here)
	auto addCount = [&](const std::string& key, uint64_t n) {
		const auto* existing = statistics.findDirect(key);
		statistics.set(key, static_cast<int64_t>(n) + (existing != nullptr && std::holds_alternative<int64_t>(*existing)
		                                                   ? std::get<int64_t>(*existing)
		                                                   : int64_t {0}));
	};
	addCount("irPasses.pipelineIterations", report.iterations);
	addMs("irPasses.totalMs", report.totalMs);
	for (const auto& pass : report.passes) {
		const std::string prefix = "irPasses." + pass.name;
		addMs(prefix + ".ms", pass.ms);
		addCount(prefix + ".runs", pass.runs);
		addCount(prefix + ".changes", pass.changes);
		if (!pass.decisions.empty()) {
			statistics.set(prefix + ".decisions", pass.decisions);
		}
	}
}

/// Gives the inlining pass the modules that the import link of a compile resolved (13 §4.4.3).
class LinkImportView final : public passes::ImportView {
public:
	explicit LinkImportView(const link::ImportLink& link) : link_(link) {
	}
	Exporter exporter(const nir::Module&, uint32_t importIndex) const override {
		Exporter result;
		if (importIndex >= link_.bindings.size()) {
			return result;
		}
		const auto& binding = link_.bindings[importIndex];
		result.name = binding.module;
		result.hash = binding.exporterHash;
		if (binding.exporter != nullptr) {
			result.module = binding.exporter->module();
		}
		return result;
	}

private:
	const link::ImportLink& link_;
};

/// Whether the optional passes run in a compile (03 §5): not at all with `ir.runPasses=false` or
/// `ir.runOptimizationPasses=false`, always with `ir.runOptimizationPasses=true`, and otherwise unless the compile is
/// latency-critical (the tier-0 compile of a module that is promoted).
bool optionalPassesRun(const engine::ModuleOptions& options, bool latencyCritical) {
	if (!options.getOptionOrDefault("ir.runPasses", true)) {
		return false;
	}
	if (options.hasOption("ir.runOptimizationPasses")) {
		return options.getOptionOrDefault("ir.runOptimizationPasses", true);
	}
	return !latencyCritical;
}

/// Runs the passes of one compile for `backendName`: the optional plugin passes of `afterConversion`, the optional core
/// passes, and the passes of `beforeLowering` (the required ones always). Returns `unit` itself when no pass changed
/// the module, else a unit with the new module: the module of `unit` is shared by the tiers of a module and stays as
/// the conversion made it.
std::shared_ptr<const CompilationUnit> runLoweringPasses(const std::shared_ptr<const CompilationUnit>& unit,
                                                         const std::string& backendName,
                                                         const engine::ModuleOptions& options,
                                                         CompilationStatistics* statistics,
                                                         const DumpHandler& dumpHandler, bool latencyCritical,
                                                         std::vector<std::shared_ptr<const void>>& resources) {
	const auto& module = unit->module;
	if (!options.hasIrOptions() && !ext::ExtensionRegistry::instance().hasPassesFor(*module, options)) {
		return unit; // the default compile: nothing is configured, and no plugin has something to do
	}
	const bool optional = optionalPassesRun(options, latencyCritical);
	const auto which = optional ? passes::optionalPassesOf(options) : passes::OptionalPasses {};

	passes::PassManager manager;
	passes::addLoweringPasses(manager, which, optional, *module, options,
	                          {backendName, statistics, &dumpHandler, &resources});
	if (manager.empty()) {
		return unit;
	}

	std::vector<std::string> notes;
	std::vector<passes::PassContext::InlinedImport> inlinedImports;
	passes::PassContext context {options};
	context.notes = statistics != nullptr ? &notes : nullptr;
	context.inlinedImports = &inlinedImports;
	std::optional<LinkImportView> imports;
	if (unit->importLink != nullptr) {
		imports.emplace(*unit->importLink);
		context.imports = &*imports;
	}
	const bool verify = options.getOptionOrDefault("tracing.verifyNir", false) ||
	                    options.getOptionOrDefault("ir.verifyAfterEachPass", false);
	const bool dumpEachPass = dumpHandler.shouldDump("after_each_nir_pass");
	uint32_t changedModules = 0;
	passes::PipelineReport report;
	auto result = manager.run(*module, context, report, [&](const nir::Module& changed, std::string_view pass) {
		if (dumpEachPass) {
			// numbered: a pass that runs in several rounds writes one file per round that changed the module
			dumpHandler.forceDump(fmt::format("after_nir_pass_{:02}_{}", ++changedModules, pass), "nir",
			                      nir::printAnnotated(changed));
		}
		if (verify) {
			verifyOrThrow(changed, "the module after the pass " + std::string(pass), module.get());
		}
	});
	if (statistics != nullptr) {
		recordPassStatistics(*statistics, report);
		if (!inlinedImports.empty()) {
			std::string text;
			for (const auto& i : inlinedImports) {
				text += i.module + "." + i.function + "=" + (i.hash ? i.hash->hex() : std::string("unknown")) + ";";
			}
			statistics->set("irPasses.inline.importedModules", text);
		}
	}
	if (!result) {
		return unit;
	}
	auto derived = std::make_shared<CompilationUnit>();
	derived->id = unit->id;
	derived->module = std::make_shared<const nir::Module>(std::move(*result));
	derived->importLink = unit->importLink;
	dumpHandler.dump("after_nir_passes", "nir", [&]() { return nir::printAnnotated(*derived->module); });
	return derived;
}

/// The plugin passes that run on the module the conversion made, in every compile and once for all tiers of a module:
/// the *required* passes of `afterConversion`. They are part of what the module means (the partition pass of the GPU
/// plugin), so they run whatever the options say.
nir::Module runRequiredPluginPasses(nir::Module module, const engine::ModuleOptions& options,
                                    CompilationStatistics* statistics, bool verify) {
	passes::PassManager manager;
	manager.addGroup(passes::pluginPasses(ext::PassPoint::AfterConversion, ext::PassRequirement::Required, module,
	                                      options, {{}, statistics}),
	                 1);
	if (manager.empty()) {
		return module;
	}
	passes::PassContext context {options};
	passes::PipelineReport report;
	auto result = manager.run(module, context, report, [&](const nir::Module& changed, std::string_view pass) {
		if (verify) {
			verifyOrThrow(changed, "the module after the pass " + std::string(pass), &module);
		}
	});
	if (statistics != nullptr) {
		recordPassStatistics(*statistics, report);
	}
	return result ? std::move(*result) : std::move(module);
}

} // namespace

std::shared_ptr<const CompilationUnit> CompilationPipeline::compileToIR(std::list<CompilableFunction>& functions,
                                                                        const engine::ModuleOptions& moduleOptions,
                                                                        CompilationStatistics* statistics) const {
#ifdef __EMSCRIPTEN__
	// The tracer identifies an operation by its call stack.
	throw RuntimeException("C++ functions cannot be traced in WebAssembly, which gives a program no access to its call "
	                       "stack. Build the function with the C API (docs/wasm-engine.md).");
#endif
	const CompilationUnitID compilationId = createCompilationUnitID();
	const auto dumpHandler = DumpHandler(moduleOptions, compilationId);
	if (statistics != nullptr && !statistics->containsDirect("compilation.unitId")) {
		statistics->set("compilation.unitId", compilationId);
	}
	const auto frontendStart = std::chrono::steady_clock::now();
	const auto tracingStart = std::chrono::steady_clock::now();
	// A trace arena per compile: concurrent compiles never share a bump allocator, and the arena is recycled into the
	// pool when the handle goes out of scope (the NIR module owns its data, so nothing refers to it afterwards).
	auto traceArenaHandle = traceArenaPool_->acquire();
	auto traced = tracing::nirtrace::NirTracer::Trace(functions, moduleOptions, *traceArenaHandle);
	if (statistics != nullptr) {
		statistics->recordTimingMs("tracing.ms", tracingStart);
		recordTracingStatistics(*statistics, traced.statistics);
		recordTracingDiagnostics(*statistics, traced.diagnostics);
	}
	// Not part of dump.all: resolving every copy's call stack through the debug information is slow.
	if (moduleOptions.getOptionOrDefault("dump.copySites", false)) {
		tracing::SourceLocationResolver resolver;
		dumpHandler.forceDump("copy_sites", "txt", tracing::formatCopySites(traced.copySites, resolver));
	}
	if (moduleOptions.getOptionOrDefault("tracing.sourceLocations", false)) {
		const auto resolvingStart = std::chrono::steady_clock::now();
		tracing::resolveSourceLocations(traced.module, traced.sourceStacks);
		if (statistics != nullptr) {
			statistics->recordTimingMs("tracing.sourceLocations.ms", resolvingStart);
		}
	}
	auto unit = convertToUnit(traced.module, &traced.module, moduleOptions, statistics, compilationId, dumpHandler);
	if (statistics != nullptr) {
		statistics->recordTimingMs("frontend.totalMs", frontendStart);
	}
	return unit;
}

std::shared_ptr<const CompilationUnit>
CompilationPipeline::unitFromRecording(const std::shared_ptr<const void>& module,
                                       const engine::ModuleOptions& moduleOptions,
                                       CompilationStatistics* statistics) const {
	const CompilationUnitID compilationId = createCompilationUnitID();
	const auto dumpHandler = DumpHandler(moduleOptions, compilationId);
	const auto frontendStart = std::chrono::steady_clock::now();
	if (statistics != nullptr) {
		statistics->set("compilation.unitId", compilationId);
	}
	auto unit = convertToUnit(*std::static_pointer_cast<const nir::Module>(module), nullptr, moduleOptions, statistics,
	                          compilationId, dumpHandler);
	if (statistics != nullptr) {
		statistics->recordTimingMs("frontend.totalMs", frontendStart);
	}
	return unit;
}

std::shared_ptr<const CompilationUnit> CompilationPipeline::convertToUnit(const nir::Module& preSSA, nir::Module* owned,
                                                                          const engine::ModuleOptions& moduleOptions,
                                                                          CompilationStatistics* statistics,
                                                                          const CompilationUnitID& compilationId,
                                                                          const DumpHandler& dumpHandler) const {
	dumpHandler.dump("after_nir_tracing", "nir", [&]() { return nir::printAnnotated(preSSA); });

	// The verifier is a debugging tool here: `tracing.verifyNir`, or the `ir.verifyAfterEachPass` hook of the tests.
	const bool verify = moduleOptions.getOptionOrDefault("tracing.verifyNir", false) ||
	                    moduleOptions.getOptionOrDefault("ir.verifyAfterEachPass", false);
	if (verify) {
		verifyOrThrow(preSSA, "the pre-SSA NIR of the trace");
	}
	// The options of the engine were checked when it was made; this finds those of a module, and costs a compile
	// without such options nothing.
	if (moduleOptions.hasIrOptions() || moduleOptions.hasDumpOptions()) {
		warnRemovedOptions(moduleOptions);
	}
	// 07 §5: the module keeps what a save and `explain()` need; the eligibility scan runs when one of them asks
	auto persistence = std::make_shared<persist::Persistence>();
	auto ssa = convertToSSA(preSSA, owned, moduleOptions, statistics, verify,
	                        moduleOptions.getOptionOrDefault<std::string>("tracing.nirAttributesFile", ""));
	dumpHandler.dump("after_nir_conversion", "nir", [&]() { return nir::printAnnotated(ssa); });
	if (ext::ExtensionRegistry::instance().hasPassesAt(ext::PassPoint::AfterConversion)) {
		ssa = runRequiredPluginPasses(std::move(ssa), moduleOptions, statistics, verify);
	}
	if (moduleOptions.getOptionOrDefault("dump.graph", false)) {
		const bool mermaid = moduleOptions.getOptionOrDefault<std::string>("dump.graph.type", "graphviz") == "mermaid";
		const auto format = mermaid ? nir::GraphFormat::Mermaid : nir::GraphFormat::Graphviz;
		dumpHandler.forceDump(mermaid ? "mermaid" : "graphviz", mermaid ? "mermaid" : "dot",
		                      nir::printGraph(ssa, format, moduleOptions.getOptionOrDefault("dump.graph.full", false)));
	}

	// A module that is named or imports others takes part in the module registry of its engine (13 §4.4): the session
	// of this compile resolves its imports against the compiled modules and the backends call through the slots.
	auto* linkSession = engine::details::LinkSession::current();
	auto unit = std::make_shared<CompilationUnit>();
	unit->id = compilationId;
	if (linkSession != nullptr) {
		unit->importLink = link::prepareModule(*linkSession, ssa);
	}
	unit->module = std::make_shared<const nir::Module>(std::move(ssa));
	if (linkSession != nullptr) {
		link::noteCompiledModule(*linkSession, unit->module);
	}
	persistence->module = unit->module;
	// registered once the module is set: expanding deferred groups (a statistics read during the compile) runs the scan
	if (statistics != nullptr) {
		statistics->defer([persistence](CompilationStatistics& stats) {
			const auto& eligibility = persistence->eligibility();
			stats.set("artifact.eligible", static_cast<int64_t>(eligibility.eligible() ? 1 : 0));
			if (!eligibility.eligible()) {
				stats.set("artifact.ineligibleReason", eligibility.reason());
			}
		});
	}
	unit->persistence = std::move(persistence);
	return unit;
}

std::shared_ptr<const CompilationUnit>
CompilationPipeline::unitFromNir(std::shared_ptr<const nir::Module> module,
                                 std::shared_ptr<const persist::Persistence> persistence,
                                 CompilationStatistics* statistics) const {
	const CompilationUnitID compilationId = createCompilationUnitID();
	if (statistics != nullptr) {
		statistics->set("compilation.unitId", compilationId);
		statistics->set("artifact.loaded", static_cast<int64_t>(persistence->loaded ? 1 : 0));
		if (!persistence->payloadRejected.empty()) {
			statistics->set("cache.payloadRejected", persistence->payloadRejected);
		}
		const auto& eligibility = persistence->eligibility();
		statistics->set("artifact.eligible", static_cast<int64_t>(eligibility.eligible() ? 1 : 0));
		if (!eligibility.eligible()) {
			statistics->set("artifact.ineligibleReason", eligibility.reason());
		}
	}
	auto unit = std::make_shared<CompilationUnit>();
	unit->id = compilationId;
	// an image has no imports, but a module that was built at the SSA level may (convertToUnit)
	if (auto* linkSession = engine::details::LinkSession::current()) {
		auto linked = std::make_shared<nir::Module>(*module);
		unit->importLink = link::prepareModule(*linkSession, *linked);
		link::noteCompiledModule(*linkSession, linked);
		module = std::move(linked);
	}
	unit->module = std::move(module);
	unit->persistence = std::move(persistence);
	return unit;
}

std::unique_ptr<Executable>
CompilationPipeline::compileIR(const std::shared_ptr<const CompilationUnit>& unit, const std::string& backendName,
                               const engine::ModuleOptions& moduleOptions, CompilationStatistics* statistics,
                               const CompilationUnitID& unitId, const nirbackend::CancellationToken* cancellation,
                               bool latencyCritical) const {
	return compileWith(unit, backendName, moduleOptions, statistics, unitId, cancellation,
	                   latencyCritical ? OptionalPassesAre::leftOut : OptionalPassesAre::run);
}

std::unique_ptr<Executable>
CompilationPipeline::compileOptimized(const std::shared_ptr<const CompilationUnit>& unit,
                                      const std::string& backendName, const engine::ModuleOptions& moduleOptions,
                                      CompilationStatistics* statistics, const CompilationUnitID& unitId,
                                      const nirbackend::CancellationToken* cancellation) const {
	return compileWith(unit, backendName, moduleOptions, statistics, unitId, cancellation,
	                   OptionalPassesAre::theReason);
}

bool CompilationPipeline::leavesOutPasses(const CompilationUnit& unit, const engine::ModuleOptions& moduleOptions) {
	if (optionalPassesRun(moduleOptions, true) || !optionalPassesRun(moduleOptions, false)) {
		return false;
	}
	return (moduleOptions.hasIrOptions() && passes::optionalPassesOf(moduleOptions).any()) ||
	       ext::ExtensionRegistry::instance().hasOptionalPassesFor(*unit.module, moduleOptions);
}

std::unique_ptr<Executable>
CompilationPipeline::compileWith(const std::shared_ptr<const CompilationUnit>& unit, const std::string& backendName,
                                 const engine::ModuleOptions& moduleOptions, CompilationStatistics* statistics,
                                 const CompilationUnitID& unitId, const nirbackend::CancellationToken* cancellation,
                                 OptionalPassesAre optionalPasses) const {
	const CompilationUnitID compilationId = unitId.empty() ? createCompilationUnitID() : unitId;
	auto dumpHandler = DumpHandler(moduleOptions, compilationId);

	if (statistics != nullptr) {
		if (!statistics->containsDirect("compilation.unitId")) {
			statistics->set("compilation.unitId", compilationId);
		}
		statistics->set("backend.name", backendName);
	}

	// the passes of this compile (03 §5) work on a copy of the module: the unit's own is shared by the tiers
	std::vector<std::shared_ptr<const void>> resources;
	const auto lowered = runLoweringPasses(unit, backendName, moduleOptions, statistics, dumpHandler,
	                                       optionalPasses == OptionalPassesAre::leftOut, resources);
	if (optionalPasses == OptionalPassesAre::theReason && lowered == unit) {
		return nullptr;
	}
	const auto backend = backends->getBackend(backendName);
	auto executable = backend->compile(*lowered, dumpHandler, moduleOptions, statistics, cancellation);
	if (executable == nullptr) {
		return nullptr; // cancelled
	}
	executable->setGeneratedFiles(dumpHandler.getGeneratedFiles());
	executable->setResources(std::move(resources));
	return executable;
}

namespace {

template <class T>
bool startsWith(const std::vector<T>& table, const std::vector<T>& prefix) {
	return table.size() >= prefix.size() &&
	       (prefix.empty() || std::memcmp(table.data(), prefix.data(), prefix.size() * sizeof(T)) == 0);
}

} // namespace

nirbackend::PayloadResult CompilationPipeline::compilePayload(const std::shared_ptr<const nir::Module>& module,
                                                              const std::string& backendName,
                                                              const engine::ModuleOptions& moduleOptions,
                                                              CompilationStatistics* statistics,
                                                              const nirbackend::CancellationToken* cancellation) {
	const auto* backend = nirbackend::NirBackendRegistry::instance().find(backendName);
	if (backend == nullptr) {
		return {nullptr, "backend"};
	}
	auto unit = std::make_shared<CompilationUnit>();
	unit->id = createCompilationUnitID();
	unit->module = module;
	const DumpHandler dumpHandler(moduleOptions, unit->id);
	std::vector<std::shared_ptr<const void>> resources;
	const auto lowered = runLoweringPasses(unit, backendName, moduleOptions, statistics, dumpHandler, false, resources);
	if (!resources.empty()) {
		return {nullptr, "resources"}; // objects of this process that the code refers to (GPU kernels, 17 §4.8)
	}
	const auto& code = lowered->module;
	// the import table of a payload has indices into the tables of the image, so a pass may only append to them
	if (code != module &&
	    (code->bindings.size() != module->bindings.size() || !startsWith(code->bindings, module->bindings) ||
	     code->pointers.size() != module->pointers.size() || !startsWith(code->pointers, module->pointers) ||
	     code->data.size() != module->data.size() || !startsWith(code->data, module->data) ||
	     code->extensions.size() != module->extensions.size() || !startsWith(code->extensions, module->extensions))) {
		return {nullptr, "passes"};
	}
	return backend->compilePayload(code, {dumpHandler, moduleOptions, statistics, cancellation,
	                                      nirbackend::hostEnvironmentFor(nullptr, moduleOptions)});
}

nirbackend::LinkableResult CompilationPipeline::compileLinkable(const std::shared_ptr<const nir::Module>& module,
                                                                const std::string& backendName,
                                                                const nirbackend::LinkableRequest& request,
                                                                const engine::ModuleOptions& moduleOptions) {
	nirbackend::LinkableResult refused;
	const auto* backend = nirbackend::NirBackendRegistry::instance().find(backendName);
	if (backend == nullptr) {
		refused.reason = "backend";
		return refused;
	}
	auto unit = std::make_shared<CompilationUnit>();
	unit->id = createCompilationUnitID();
	unit->module = module;
	const DumpHandler dumpHandler(moduleOptions, unit->id);
	std::vector<std::shared_ptr<const void>> resources;
	const auto lowered = runLoweringPasses(unit, backendName, moduleOptions, nullptr, dumpHandler, false, resources);
	if (!resources.empty()) {
		refused.reason = "resources";
		return refused;
	}
	auto host = nirbackend::hostEnvironmentFor(nullptr, moduleOptions);
	host.resolveSymbol = [known = std::move(host.resolveSymbol),
	                      process = dlSymbolResolver()](std::string_view name) -> void* {
		void* address = known ? known(name) : nullptr;
		return address != nullptr ? address : process(name);
	};
	return backend->compileLinkable(lowered->module, request,
	                                {dumpHandler, moduleOptions, nullptr, nullptr, std::move(host)});
}

nirbackend::LoadedPayload CompilationPipeline::loadPayload(const std::shared_ptr<const nir::Module>& module,
                                                           const nir::Artifact& artifact,
                                                           const std::string& backendName,
                                                           const engine::ModuleOptions& moduleOptions,
                                                           CompilationStatistics* statistics) {
	nirbackend::LoadedPayload result {nullptr, "backend"};
	const auto* backend = nirbackend::NirBackendRegistry::instance().find(backendName);
	if (backend == nullptr) {
		return result;
	}
	const DumpHandler dumpHandler(moduleOptions, "payload");
	for (const auto& payload : artifact.payloads) {
		result = backend->loadPayload(
		    module, payload,
		    {dumpHandler, moduleOptions, statistics, nullptr, nirbackend::hostEnvironmentFor(nullptr, moduleOptions)});
		if (result.executable != nullptr) {
			break;
		}
	}
	return result;
}

#else

nirbackend::PayloadResult CompilationPipeline::compilePayload(const std::shared_ptr<const nir::Module>&,
                                                              const std::string&, const engine::ModuleOptions&,
                                                              CompilationStatistics*,
                                                              const nirbackend::CancellationToken*) {
	return {nullptr, "compiler"};
}

nirbackend::LinkableResult CompilationPipeline::compileLinkable(const std::shared_ptr<const nir::Module>&,
                                                                const std::string&, const nirbackend::LinkableRequest&,
                                                                const engine::ModuleOptions&) {
	nirbackend::LinkableResult refused;
	refused.reason = "backend";
	return refused;
}

nirbackend::LoadedPayload CompilationPipeline::loadPayload(const std::shared_ptr<const nir::Module>&,
                                                           const nir::Artifact&, const std::string&,
                                                           const engine::ModuleOptions&, CompilationStatistics*) {
	return {nullptr, "compiler"};
}

std::shared_ptr<const CompilationUnit> CompilationPipeline::compileToIR(std::list<CompilableFunction>&,
                                                                        const engine::ModuleOptions&,
                                                                        CompilationStatistics*) const {
	throw RuntimeException("Jit not initialised");
}

std::unique_ptr<Executable> CompilationPipeline::compileIR(const std::shared_ptr<const CompilationUnit>&,
                                                           const std::string&, const engine::ModuleOptions&,
                                                           CompilationStatistics*, const CompilationUnitID&,
                                                           const nirbackend::CancellationToken*, bool) const {
	throw RuntimeException("Jit not initialised");
}

std::unique_ptr<Executable> CompilationPipeline::compileOptimized(const std::shared_ptr<const CompilationUnit>&,
                                                                  const std::string&, const engine::ModuleOptions&,
                                                                  CompilationStatistics*, const CompilationUnitID&,
                                                                  const nirbackend::CancellationToken*) const {
	throw RuntimeException("Jit not initialised");
}

bool CompilationPipeline::leavesOutPasses(const CompilationUnit&, const engine::ModuleOptions&) {
	return false;
}

std::shared_ptr<const CompilationUnit> CompilationPipeline::unitFromNir(std::shared_ptr<const nir::Module>,
                                                                        std::shared_ptr<const persist::Persistence>,
                                                                        CompilationStatistics*) const {
	throw RuntimeException("Jit not initialised");
}

std::shared_ptr<const CompilationUnit> CompilationPipeline::unitFromRecording(const std::shared_ptr<const void>&,
                                                                              const engine::ModuleOptions&,
                                                                              CompilationStatistics*) const {
	throw RuntimeException("Jit not initialised");
}

#endif

} // namespace nautilus::compiler
