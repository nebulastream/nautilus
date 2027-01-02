#include "nautilus/tracing/nir/TracingSession.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/tracing/SourceLocations.hpp"
#include <algorithm>
#include <cstdlib>
#include <string_view>
#include <utility>

// What the scopes of a session share. How it writes a function into the module is in NirTracerEmission.cpp.

namespace nautilus::tracing::nirtrace {

namespace {

/// The tests switch `tracing.checkPaths` on for every function, whose options may not mention it.
bool checksPathsByDefault() {
	static const bool enabled = [] {
		const char* value = std::getenv("NAUTILUS_CHECK_PATHS");
		return value != nullptr && std::string_view(value) == "1";
	}();
	return enabled;
}

} // namespace

TracerOptions::TracerOptions(const engine::Options& options)
    : continueAfterMerge(options.getOptionOrDefault("tracing.continueAfterMerge", true)),
      unwindPausedPasses(options.getOptionOrDefault("tracing.unwindPausedPasses", false)),
      checkOperands(options.getOptionOrDefault("tracing.checkOperands", true)),
      checkPaths(IMPLICIT_TRACING && checkOperands &&
                 options.getOptionOrDefault("tracing.checkPaths", checksPathsByDefault())),
      shortCircuit(options.getOptionOrDefault("tracing.shortCircuit", false)),
      requireExplicit(!IMPLICIT_TRACING || options.getOptionOrDefault("tracing.requireExplicitControlFlow", false)),
      copySites(options.getOptionOrDefault("dump.copySites", false)),
      sourceLocations(options.getOptionOrDefault("tracing.sourceLocations", false)),
      maxPasses(static_cast<uint64_t>(options.getOptionOrDefault("tracing.diagnostics.maxPasses", 256))),
      maxReplayed(static_cast<uint64_t>(options.getOptionOrDefault("tracing.diagnostics.replayedOperations", 100000))),
      diagnostics(diagnosticsMode(options)),
      debugInfo(options.getOptionOrDefault("debug", false) || options.getOptionOrDefault("perf", false) ||
                options.getOptionOrDefault("perf.sample", false)) {
}

TracingSession::TracingSession(const engine::Options& engineOptions, common::Arena& arena)
    : options(engineOptions), arena(&arena), runtimeBindings(&engineOptions.getRuntimeBindings()) {
	// the names of the native addresses (07 §3): an engine without a namer and without `engine.pointers.buildId` leaves
	// every pointer entry process-local and pays nothing here
	const auto& symbols = engineOptions.symbolEnvironment();
	if (symbols && symbols->namer()) {
		namer = &symbols->namer();
	}
	buildId = namer != nullptr || engineOptions.getOptionOrDefault("engine.pointers.buildId", false);
}

void TracingSession::startFunction(const compiler::CompilableFunction& function) {
	currentFunctionName = function.getName();
	currentFunctionLocation = function.getLocation();
	controlFlow = options.requireExplicit ? ControlFlow::Explicit : ControlFlow::Undecided;
	firstConstruct = nullptr;
	loops.clear();
	operationTags.clear();
}

void TracingSession::noteSourceStacks(const FlatTrace& trace) {
	stackOfRecord.assign(trace.recs.size(), nir::NONE);
	std::unordered_map<const Tag*, uint32_t> known;
	uint32_t current = nir::NONE;
	for (uint32_t id = 0; id < trace.recs.size(); ++id) {
		// an operation is a group of records; what merges add in between belongs to none
		if ((trace.meta[id].flags & (RecJump | RecConstant)) != 0) {
			current = nir::NONE;
		} else if ((trace.meta[id].flags & RecGroup) != 0) {
			const auto* tag = id < operationTags.size() ? operationTags[id] : nullptr;
			current = nir::NONE;
			if (tag != nullptr) {
				const auto [entry, isNew] = known.try_emplace(tag, static_cast<uint32_t>(sourceStacks.size()));
				if (isNew) {
					sourceStacks.push_back(addressesOf(tag));
				}
				current = entry->second;
			}
		}
		stackOfRecord[id] = current;
	}
}

void TracingSession::finish() {
	for (uint32_t f = 0; f < functionStates.size(); ++f) {
		if (f >= module.functions.size()) {
			throw RuntimeException("NIR trace: a function was called but never traced");
		}
		module.functions[f].attrs = functionStates[f].attrs;
		if (functionStates[f].callee != nir::NONE) {
			auto& callee = module.callees[functionStates[f].callee];
			callee.signature = module.functions[f].signature;
			callee.attrs = functionStates[f].attrs;
		}
	}
	// only the signatures of internal callees changed after they were interned, so a module without one keeps the
	// interning tables the tracer built
	if (std::any_of(functionStates.begin(), functionStates.end(),
	                [](const auto& f) { return f.callee != nir::NONE; })) {
		module.rebuildIndexes();
	}
	if (processLocal) {
		module.module.processToken = nir::currentProcessToken();
	}
}

// ---- diagnostics -------------------------------------------------------------------------------------------------

std::vector<TagAddress> addressesOf(const Tag* tag) {
	if (tag == nullptr) {
		return {};
	}
	const auto stack = tag->addresses();
	return {stack.begin(), stack.end()};
}

TracingDiagnostic TracingSession::makeDiagnostic(const char* code, std::string title, std::string message,
                                                 std::string hint, const SourceLocation* at, const Tag* tag) const {
	TracingDiagnostic diagnostic {code, std::move(title),   std::move(message), std::move(hint), {},
	                              0,    currentFunctionName};
	const auto locate = [&](const SourceLocation& place) {
		diagnostic.file = place.file;
		diagnostic.line = place.line;
	};
	if (at != nullptr && at->isKnown()) {
		locate(*at);
		return diagnostic;
	}
	if (tag != nullptr) {
		SourceLocationResolver resolver;
		if (const auto* frame = findUserFrame(addressesOf(tag), resolver)) {
			diagnostic.file = frame->file;
			diagnostic.line = frame->line;
			return diagnostic;
		}
	}
	if (currentFunctionLocation.isKnown()) {
		locate(currentFunctionLocation);
	}
	return diagnostic;
}

void TracingSession::fail(const char* code, std::string title, std::string message, std::string hint,
                          const SourceLocation* at, const Tag* tag) const {
	const auto diagnostic = makeDiagnostic(code, std::move(title), std::move(message), std::move(hint), at, tag);
	reportDiagnostic(diagnostic, options.diagnostics);
	throw RuntimeException(diagnostic.toText());
}

std::string TracingSession::describeCurrentFunction() const {
	if (currentFunctionName.empty()) {
		return {};
	}
	std::string description = " in function '" + currentFunctionName + "'";
	if (currentFunctionLocation.isKnown()) {
		description += " (registered at " + currentFunctionLocation.toString() + ")";
	}
	return description;
}

void TracingSession::noteScope(uint64_t passes, const Tag* lastBranch) {
	++statistics.scopes;
	if (passes > statistics.maxScopeIterations) {
		statistics.maxScopeIterations = passes;
		hotBranch_ = lastBranch;
	}
}

std::vector<TracingDiagnostic> TracingSession::warnings() const {
	std::vector<TracingDiagnostic> warnings;
	if (statistics.maxScopeIterations >= options.maxPasses) {
		warnings.push_back(makeDiagnostic(
		    "NAUT-T002", "path explosion",
		    "a scope of the traced code ran " + std::to_string(statistics.maxScopeIterations) +
		        " passes, one per explored path",
		    "wrap independent branches in region(), use select, or write the control flow of the function with "
		    "If/While/For (nautilus/control_flow.hpp)",
		    nullptr, hotBranch_));
	}
	const double passTime = statistics.firstRunMs + statistics.rerunMs;
	if (statistics.replayedOperations >= options.maxReplayed && passTime > 0 && statistics.rerunMs / passTime > 0.5) {
		warnings.push_back(makeDiagnostic(
		    "NAUT-T003", "replay share",
		    "re-runs replayed " + std::to_string(statistics.replayedOperations) + " operations and took " +
		        std::to_string(static_cast<int>(100 * statistics.rerunMs / passTime)) + "% of the tracing time",
		    "bound the replay with region(), or write the control flow of the function with If/While/For "
		    "(nautilus/control_flow.hpp)",
		    nullptr, hotBranch_));
	}
	return warnings;
}

} // namespace nautilus::tracing::nirtrace
