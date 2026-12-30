#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: a session, which traces C++ functions and those they call, and the passes over one of them.

namespace nautilus::tracing::nirtrace {

// Thread-local tracer object.
static thread_local NirTracer nirTracer;

NirTraceResult NirTracer::Trace(std::list<compiler::CompilableFunction>& functions, const engine::Options& options,
                                common::Arena& arena) {
	return nirTracer.traceSession(functions, options, arena);
}

NirTraceResult NirTracer::traceSession(std::list<compiler::CompilableFunction>& functions,
                                       const engine::Options& options, common::Arena& arena) {
	log::debug("Initialize NIR tracing");
	sessionState_ = std::make_unique<SessionState>();
	arena_ = &arena;
	auto& session = *sessionState_;
	session_ = this;
	parent_ = nullptr;
	stats_ = {};
	// the functions of the list get their indices up front, the entry first; the others are numbered as they are met
	for (const auto& f : functions) {
		session.indexOf(f.getName());
	}
	session.debugInfo = options.getOptionOrDefault("debug", false) || options.getOptionOrDefault("perf", false) ||
	                    options.getOptionOrDefault("perf.sample", false);
	session.sourceLocations = recordSources_ = options.getOptionOrDefault("tracing.sourceLocations", false);
	operationTags_.clear();
	// the names of the native addresses (07 §3): an engine without a namer and without `engine.pointers.buildId` leaves
	// every pointer entry process-local and pays nothing here
	const auto& symbols = options.symbolEnvironment();
	if (symbols && symbols->namer()) {
		session.namer = &symbols->namer();
	}
	session.buildId = session.namer != nullptr || options.getOptionOrDefault("engine.pointers.buildId", false);
	session.runtimeBindings = &options.getRuntimeBindings();
	setActiveTracer(this);
	syncAlive();
	ActiveTracerGuard activeTracerGuard;
	// engine.checkDeclarations: declared callees are traced through the checking thunks of DeclarationChecks.hpp
	struct DeclarationChecksGuard {
		explicit DeclarationChecksGuard(bool active) {
			compiler::setDeclarationChecksActive(active);
		}
		~DeclarationChecksGuard() {
			compiler::setDeclarationChecksActive(false);
		}
	} declarationChecksGuard(options.getOptionOrDefault("engine.checkDeclarations", false));
	setFoldStaticConstants(options.getOptionOrDefault("engine.foldStaticConstants", true));
	unwindPaused_ = options.getOptionOrDefault("tracing.unwindPausedPasses", false);
	continueAfterMerge_ = options.getOptionOrDefault("tracing.continueAfterMerge", true);
	recordCopySites_ = options.getOptionOrDefault("dump.copySites", false);
	copyTags_.clear();
	checkOperands_ = options.getOptionOrDefault("tracing.checkOperands", true);
	shortCircuit_ = options.getOptionOrDefault("tracing.shortCircuit", false);
	forceRestarts_ = options.getOptionOrDefault("tracing.forceConstructRestarts", false);
	loops_.clear();
	diagnosticsMode_ = diagnosticsMode(options);
	hotTag_ = lastBranchTag_ = lastTag_ = nullptr;
	hotFile_.clear();
	hotLine_ = 0;
	maxPasses_ = static_cast<uint64_t>(options.getOptionOrDefault("tracing.diagnostics.maxPasses", 256));
	maxReplayed_ = static_cast<uint64_t>(options.getOptionOrDefault("tracing.diagnostics.replayedOperations", 100000));

	// Every function the caller registered is an export of the module (13 §4.5), not only the first: a saved image
	// keeps exactly its exports and what they reach. The functions traced on demand are internal.
	// They have the first indices.
	const auto rootCount = session.functionIndex.size();
	std::vector<std::vector<TagAddress>> copySites;
	auto nextRoot = functions.begin();
	std::list<compiler::CompilableFunction> taken; // the function being traced, if it was met while tracing
	while (nextRoot != functions.end() || !session.functionsToTrace.empty()) {
		const bool isRoot = nextRoot != functions.end();
		if (!isRoot) {
			taken.clear();
			taken.splice(taken.begin(), session.functionsToTrace, session.functionsToTrace.begin());
		}
		const auto& currentFunction = isRoot ? *nextRoot++ : taken.front();
		const auto index = session.indexOf(currentFunction.getName());
		if (session.functionStates[index].traced) {
			log::debug("Function '{}' already traced, skipping.", currentFunction.getName());
			continue;
		}
		session.functionStates[index].traced = true;
		const bool exported = index < rootCount;
		session.currentFunctionName = currentFunction.getName();
		session.currentFunctionLocation = currentFunction.getLocation();
		auto wrapperFunc = currentFunction.getFunction();

		static thread_local FlatTrace flatTrace(session.module);
		auto& trace = flatTrace;
		trace.reset(session.module);
		TagRecorder tr(arena, ++lastRecorder_);
		// kept by the thread: its tables survive from one function to the next
		static thread_local PathExplorer explorer;
		explorer.reset(continueAfterMerge_, checkOperands_);
		state.emplace(TraceScope {&tr, trace, explorer, options});

		if (regionState_) {
			regionState_->tagRecorders.clear();
		}
		entryBlock_ = 0;
		parent_ = nullptr;
		kind_ = ScopeKind::Function;
		optimistic_ = false;
		loops_.clear();
		try {
			runScope(wrapperFunc);
		} catch (const ConstantLoopError&) {
			state.reset();
			fail(makeDiagnostic("NAUT-T001", "constant loop",
			                    "an operation was reached again with the same call stack and the same static values, "
			                    "so the loop it is in has a condition that does not depend on a val",
			                    "use a val loop variable, or static_val to unroll", nullptr,
			                    trace.lastMerge().getTag()));
		}

		state.reset();
		if (hotTag_ != nullptr &&
		    (stats_.maxScopeIterations >= maxPasses_ || stats_.replayedOperations >= maxReplayed_)) {
			// the tags are in the arena of this iteration, which they do not outlive
			auto located = makeDiagnostic("", "", "", "", nullptr, hotTag_);
			hotFile_ = located.file;
			hotLine_ = located.line;
			hotTag_ = nullptr;
		}
		// the same holds for the tags of the copies
		for (const Tag* tag : copyTags_) {
			copySites.push_back(addressesOf(tag));
		}
		copyTags_.clear();
		if (recordSources_) {
			session.noteSourceStacks(trace, operationTags_);
			operationTags_.clear();
		}
		trace.collapseRegionSeams();
		stats_.operations += trace.recs.size() - 1;
		session.emitFunction(index, currentFunction.getName(), trace, exported);
	}
	session.finish();
	NirTraceResult result {
	    std::move(session.module), stats_, {}, std::move(copySites), std::move(session.sourceStacks)};
	{
		const auto maxPasses = maxPasses_;
		const auto maxReplayed = maxReplayed_;
		if (stats_.maxScopeIterations >= maxPasses) {
			result.diagnostics.push_back(makeDiagnostic(
			    "NAUT-T002", "path explosion",
			    "a scope of the traced code ran " + std::to_string(stats_.maxScopeIterations) +
			        " passes, one per explored path",
			    "wrap independent branches in region(), write them with If/While/For (nautilus/control_flow.hpp), or "
			    "use select",
			    nullptr, nullptr));
			locateHot(result.diagnostics.back());
		}
		const double passTime = stats_.firstRunMs + stats_.rerunMs;
		if (stats_.replayedOperations >= maxReplayed && passTime > 0 && stats_.rerunMs / passTime > 0.5) {
			result.diagnostics.push_back(makeDiagnostic(
			    "NAUT-T003", "replay share",
			    "re-runs replayed " + std::to_string(stats_.replayedOperations) + " operations and took " +
			        std::to_string(static_cast<int>(100 * stats_.rerunMs / passTime)) + "% of the tracing time",
			    "bound the replay with region(), or write the control flow with If/While/For "
			    "(nautilus/control_flow.hpp)",
			    nullptr, nullptr));
			locateHot(result.diagnostics.back());
		}
		for (const auto& diagnostic : result.diagnostics) {
			reportDiagnostic(diagnostic, diagnosticsMode_);
		}
	}
	sessionState_.reset();
	return result;
}

// ---- calls of functions that are traced too ----------------------------------------------------------------------

uint32_t NirTracer::nautilusFunctionIndex(const NautilusFunctionDefinition* definition,
                                          const std::function<void()>& fwrapper, FunctionAttributes fnAttrs,
                                          bool takesAddress) {
	auto& session = *session_->sessionState_;
	uint32_t index;
	if (const auto it = session.registeredFunctions.find(definition); it != session.registeredFunctions.end()) {
		index = it->second;
	} else {
		// registered for tracing on first sight, by its name (two functions of one name get distinct ones)
		std::string name = definition->name();
		if (session.usedFunctionNames.contains(name)) {
			const std::string base = name;
			uint32_t suffix = 1;
			do {
				++suffix;
				name = base + "_" + std::to_string(suffix);
			} while (session.usedFunctionNames.contains(name));
			log::warn("Two distinct NautilusFunctions are named '{}'; tracing the second as '{}'. Give them distinct "
			          "names to keep generated code readable.",
			          base, name);
		}
		session.usedFunctionNames.insert(name);
		index = session.indexOf(name);
		session.registeredFunctions.emplace(definition, index);
		session.functionsToTrace.push_back(
		    compiler::CompilableFunction(name, fwrapper, definition->attributes(), definition, definition->location()));
	}
	// what every call of the function states is what the function may be assumed to guarantee; taking the address
	// makes no promise
	session.noteCallAttributes(index, takesAddress ? 0u : attrBits(fnAttrs));
	return index;
}

TypedValueRef& NirTracer::traceNautilusCall(const NautilusFunctionDefinition* definition,
                                            const std::function<void()>& fwrapper, Type resultType,
                                            const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const auto function = nautilusFunctionIndex(definition, fwrapper, fnAttrs, false);
	return traceOperation([&] { return operandsOf(arguments); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto first = state->trace.nextId();
		                      return recordCallRecord(first, tag, internalCallee(function), false, resultType,
		                                              arguments, fnAttrs, false, nullptr);
	                      });
}

TypedValueRef& NirTracer::traceNautilusCallWithExceptionHandling(const NautilusFunctionDefinition* definition,
                                                                 const std::function<void()>& fwrapper, Type resultType,
                                                                 const std::vector<TypedValueRef>& arguments,
                                                                 FunctionAttributes fnAttrs) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const auto function = nautilusFunctionIndex(definition, fwrapper, fnAttrs, false);
	return traceOperation([&] { return operandsOf(arguments); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto first = state->trace.nextId();
		                      return recordCallRecord(first, tag, internalCallee(function), true, resultType, arguments,
		                                              fnAttrs, false, nullptr);
	                      });
}

TypedValueRef& NirTracer::traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
                                                   const std::function<void()>& fwrapper) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const auto function = nautilusFunctionIndex(definition, fwrapper, {}, true);
	return traceOperation([] { return 0u; },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto first = state->trace.nextId();
		                      const auto id = emit(NOp::FuncAddr, TypeId::Ptr, 0, internalCallee(function));
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

// ---- passes ------------------------------------------------------------------------------------------------------

void NirTracer::resume() {
	staticVars.clear();
	aliveVars.reset();
	if (parent_ != nullptr) {
		activeDestructors = parent_->activeDestructors;
	} else {
		activeDestructors.clear();
	}
	paused_ = false;
	syncAlive();
}

void NirTracer::beginPass(bool rerun) {
	rerunPass_ = rerun;
	phase_ = rerun ? Phase::Follow : Phase::Record;
	phaseStart_ = passStart_ = std::chrono::steady_clock::now();
}

void NirTracer::endPass() {
	const auto now = std::chrono::steady_clock::now();
	accountPhase(now);
	const double ms = std::chrono::duration<double, std::milli>(now - passStart_).count();
	(rerunPass_ ? session_->stats_.rerunMs : session_->stats_.firstRunMs) += ms;
	phase_ = Phase::None;
}

// The tag of an operation is the chain of return addresses from the operation to this function, so it includes the
// address in this function the body is called from; peeling the loop below would give the first pass another
// call site than the later ones.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("no-peel-loops")
#endif
void NirTracer::runScope(std::function<void()>& body) {
	auto& explorer = state->explorer;
	state->tagRecorder->setRoot(__builtin_frame_address(0), __builtin_return_address(0));
	auto traceIteration = 0;
	unwindEnabled_ = session_->unwindPaused_;
	unwindThrown_ = false;
	restart_ = false;
	if (optimistic_) {
		checkpoint_ = state->trace.checkpoint(entryBlock_);
	}
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
	while (explorer.startPass(state->trace.conds)) {
		traceIteration = traceIteration + 1;
		state->trace.setCurrentBlock(entryBlock_);
		resume();
		++session_->stats_.iterations;
		if (parent_ == nullptr) {
			beginPass(traceIteration > 1);
		}
		try {
			body();
		} catch (const PausedPass&) {
			// the pass was finished by a merge and unwound (R4); this scope's pass ends here
			unwindThrown_ = false;
		}
		if (unwindThrown_) {
			// the body returned although the pass was unwound: user code swallowed the signal (`catch (...)`). The pass
			// is paused as before (R3) and this scope does not throw again.
			unwindThrown_ = false;
			unwindEnabled_ = false;
			++session_->stats_.unwindFallbacks;
		}
		if (parent_ == nullptr) {
			endPass();
		}
		if (optimistic_ && session_->forceRestarts_) {
			restart_ = true; // the test mode: every optimistic scope starts over once, to exercise the rollback
		}
		if (restart_) {
			restartScope();
			traceIteration = 0;
			continue;
		}
		if (parent_ != nullptr) {
			traceScopeExit();
		}
		assert(staticVars.empty() && "static variable stack not empty after tracing iteration");
	}
	if (checkpoint_) {
		state->trace.release(*checkpoint_);
		checkpoint_.reset();
	}
	optimistic_ = false;
	++session_->stats_.scopes;
	if (static_cast<uint64_t>(traceIteration) > session_->stats_.maxScopeIterations) {
		session_->hotTag_ = lastBranchTag_;
	}
	session_->stats_.maxScopeIterations = std::max<uint64_t>(session_->stats_.maxScopeIterations, traceIteration);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

} // namespace nautilus::tracing::nirtrace
