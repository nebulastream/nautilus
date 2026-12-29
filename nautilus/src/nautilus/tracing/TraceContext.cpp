
#include <cstdlib>
#include "TraceContext.hpp"
#include "FunctionNameCache.hpp"
#include "TraceOperation.hpp"
#include "nautilus/CompilableFunction.hpp"
#include "nautilus/common/FunctionAttributes.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/logging.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "symbolic_execution/SymbolicExecutionContext.hpp"
#include <algorithm>
#include <cassert>
#include <cstddef>
#include <fmt/format.h>

namespace fmt {
template <>
struct formatter<nautilus::tracing::ExecutionTrace> : formatter<std::string_view> {
	static auto format(const nautilus::tracing::ExecutionTrace& trace, format_context& ctx) -> format_context::iterator;
};
} // namespace fmt

namespace nautilus::tracing {

// Thread-local TraceContext object (not a pointer)
static thread_local TraceContext traceContext;

// A std::string, so that looking the option up does not allocate one for every traced function.
static const std::string FOLD_CONSTANT_BRANCHES_OPTION = "engine.foldConstantBranches";

TraceState::TraceState(TagRecorder& tr, ExecutionTrace& et, SymbolicExecutionContext& sec, const engine::Options& opts)
    : tagRecorder(tr), executionTrace(et), symbolicExecutionContext(sec), options(opts),
      normalizeFunctionNames(opts.getOptionOrDefault("engine.normalizeFunctionNames", false)),
      recordCopySites(opts.getOptionOrDefault("dump.copySites", false)),
      verifyMerges(opts.getOptionOrDefault("engine.verifyMerges", std::getenv("NAUTILUS_VERIFY_MERGES") != nullptr)) {
	// TraceState only holds references - the actual objects are stack-allocated in trace()
	// The val<T> layer asks for this on every pointer offset, so it is kept in a thread-local, not looked up here.
	setFoldStaticConstants(opts.getOptionOrDefault("engine.foldStaticConstants", true));
	if (!et.constantBranches.configured) {
		et.constantBranches.enabled = opts.getOptionOrDefault(FOLD_CONSTANT_BRANCHES_OPTION, false);
		et.constantBranches.configured = true;
	}
	foldConstantBranches = et.constantBranches.enabled;
}

TraceContext* TraceContext::initialize(TagRecorder& tagRecorder, ExecutionTrace& executionTrace,
                                       SymbolicExecutionContext& symbolicExecutionContext,
                                       const engine::Options& options) {
	traceContext.state.emplace(tagRecorder, executionTrace, symbolicExecutionContext, options);
	traceContext.paused_ = false;
	traceContext.parent_ = nullptr;
	traceContext.session_ = &traceContext;
	setActiveTracer(&traceContext);
	return &traceContext;
}

void TraceContext::resume() {
	staticVars.clear();
	aliveVars.reset();
	// A region body is traced into its enclosing function, so a throwing call inside it
	// must also unwind the vals the enclosing scope still holds. The enclosing scope is
	// suspended at the region call site while the body is traced, so its list is exactly
	// the set of destructors live at the region entry.
	if (parent_ != nullptr) {
		activeDestructors = parent_->activeDestructors;
	} else {
		activeDestructors.clear();
	}
	paused_ = false;
	verification_.active = false;
}

void TraceContext::registerDestructor(const TypedValueRef& address, void* destructor) {
	activeDestructors.push_back(FunctionCall::Destructor {.address = address,
	                                                      .functionName = session_->normalizedFunctionName(destructor),
	                                                      .mangledName = {},
	                                                      .ptr = destructor});
}

void TraceContext::unregisterDestructor(const TypedValueRef& address) {
	auto it = std::find_if(activeDestructors.rbegin(), activeDestructors.rend(),
	                       [&](const FunctionCall::Destructor& destructor) { return destructor.address == address; });
	if (it != activeDestructors.rend()) {
		activeDestructors.erase(std::next(it).base());
	}
}

void TraceContext::transferDestructor(const TypedValueRef& from, const TypedValueRef& to) {
	auto it = std::find_if(activeDestructors.rbegin(), activeDestructors.rend(),
	                       [&](const FunctionCall::Destructor& destructor) { return destructor.address == from; });
	if (it != activeDestructors.rend()) {
		it->address = to;
	}
}

std::string TraceContext::describeCurrentFunction() const {
	if (session_->currentFunctionName_.empty()) {
		return {};
	}
	std::string description = " in function '" + session_->currentFunctionName_ + "'";
	if (session_->currentFunctionLocation_.isKnown()) {
		description += " (registered at " + session_->currentFunctionLocation_.toString() + ")";
	}
	return description;
}

TypedValueRef& TraceContext::registerFunctionArgument(Type type, size_t index) {
	if (paused_) {
		return dummyRef_;
	}
	if (parent_ != nullptr) {
		throw RuntimeException("Invalid region()" + describeCurrentFunction() +
		                       ": a region body has no arguments of its own.");
	}
	return state->executionTrace.setArgument(type, index);
}

bool TraceContext::isFollowing() {
	return state->symbolicExecutionContext.getCurrentMode() == SymbolicExecutionContext::MODE::FOLLOW;
}

TypedValueRef& TraceContext::follow([[maybe_unused]] Op op) {
	auto& currentOperation = state->executionTrace.getCurrentOperation();
	auto consumedTag = currentOperation.tag;
	state->executionTrace.nextOperation();
	assert(currentOperation.op == op);
	// traceConstant/traceCopy's globalTagMap-collision branch (see their
	// definitions below) records a *reconciliation* ASSIGN immediately after
	// the primary operation, sharing its exact tag, so that a stale value ref
	// from an earlier, structurally-identical call site is patched to the
	// freshly recorded value -- folding two recorded operations into a single
	// traceConstant()/traceCopy() call. A later FOLLOW-mode replay only ever
	// issues one follow() call per call site, so without this the cursor
	// would desynchronize from the recorded operation stream by one entry as
	// soon as it stepped over such a pair, corrupting every subsequent follow()
	// in the block (this was the root cause of #384). Skip any run of
	// same-tagged reconciliation operations here to keep the cursor aligned.
	TraceOperation* reconciliation = nullptr;
	while (true) {
		auto& block = state->executionTrace.getCurrentBlock();
		if (state->executionTrace.currentOperationIndex >= block.operations.size()) {
			break;
		}
		auto* next = block.operations[state->executionTrace.currentOperationIndex];
		if (!(next->tag == consumedTag)) {
			break;
		}
		if (next->op == Op::ASSIGN) {
			reconciliation = next;
		}
		state->executionTrace.nextOperation();
	}
	// The call that recorded such a pair returned the value its call site created first, the one the
	// reconciliation assigns. A replay has to hand out that value as well: the value of the primary operation
	// is not touched by the assignments that follow, so reading it after one of them is replayed reads a value
	// that is out of date.
	return reconciliation != nullptr ? reconciliation->resultRef : currentOperation.resultRef;
}

TypedValueRef& TraceContext::traceConstant(Type type, const ConstantLiteral& constValue) {
	if (paused_) {
		verifyPausedOperation(CONST, type, &constValue);
		return dummyRef_;
	}
	log::debug("Trace Constant");
	auto op = Op::CONST;
	if (isFollowing()) {
		return follow(op);
	}
	auto tag = recordSnapshot();
	auto globalTabIter = state->executionTrace.globalTagMap.find(tag);
	if (globalTabIter != state->executionTrace.globalTagMap.end()) {
		auto& ref = globalTabIter->second;
		auto* originalRef = state->executionTrace.getBlocks()[ref.blockIndex]->operations[ref.operationIndex];
		auto resultRef = state->executionTrace.addOperationWithResult(tag, op, type, {constValue});
		state->executionTrace.addAssignmentOperation(tag, originalRef->resultRef, resultRef, resultRef.type);
		if (state->foldConstantBranches) {
			// The value this call site created first is assigned here. It stays a constant only if this is the
			// literal it was created with.
			const auto* originalLiteral =
			    originalRef->op == Op::CONST ? std::get_if<ConstantLiteral>(&originalRef->input[0]) : nullptr;
			if (originalLiteral == nullptr || *originalLiteral != constValue) {
				state->executionTrace.constantBranches.assign(originalRef->resultRef.ref);
			}
		}
		return originalRef->resultRef;
	} else {
		return state->executionTrace.addOperationWithResult(tag, op, type, {constValue});
	}
}

template <typename OnCreation>
TypedValueRef& TraceContext::traceOperation(Op op, OnCreation&& onCreation) {
	if (paused_) {
		verifyPausedOperation(op, Type::v);
		return dummyRef_;
	}
	if (isFollowing()) {
		return follow(op);
	} else {
		auto tag = recordSnapshot();
		if (state->executionTrace.checkTag(tag)) {
			return onCreation(tag);
		} else {
			// Already explored from here: enter passive mode.
			paused_ = true;
			startMergeVerification(false);
			return dummyRef_;
		}
	}
}

TypedValueRef& TraceContext::traceAlloca(size_t size, size_t align) {
	auto op = Op::ALLOCA;
	auto resultType = Type::ptr;
	return traceOperation(op, [&, size, align](Snapshot& tag) -> TypedValueRef& {
		auto index = state->executionTrace.addAllocaSpec(size, align);
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {index});
	});
}

TypedValueRef& TraceContext::traceCopy(const TypedValueRef& ref) {
	// Copies are about half of all traced operations in real workloads, so this path does one tag lookup and
	// no logging.
	if (paused_) {
		return dummyRef_;
	}
	if (isFollowing()) {
		return follow(ASSIGN);
	}
	auto tag = recordSnapshot();
	auto& trace = state->executionTrace;
	if (state->recordCopySites) {
		trace.copyTags.push_back(tag.getTag());
	}
	auto globalTabIter = trace.globalTagMap.find(tag);
	if (globalTabIter != trace.globalTagMap.end()) {
		// This copy's call site was already reached by a different execution
		// path (e.g. the other arm of a native `cond ? a : b` ternary
		// copy-constructing from a different pre-existing value). The source
		// ref legitimately differs per branch, so reaching the same tag here
		// is not a genuine control-flow reconvergence and must not trigger a
		// premature merge (which would silently discard the diverging copy on
		// this path -- the root cause of the "double jump" miscompilation in
		// issue #95). Record a fresh copy of the current source value, and
		// reconcile it onto the canonical result ref established by the first
		// visit, mirroring traceConstant's handling of the same situation for
		// freshly-constructed literals.
		auto& originalIdentifier = globalTabIter->second;
		auto* originalOp =
		    trace.getBlocks()[originalIdentifier.blockIndex]->operations[originalIdentifier.operationIndex];
		auto resultRef = trace.getNextValueRef();
		trace.addAssignmentOperation(tag, {resultRef, ref.type}, ref, ref.type);
		if (state->foldConstantBranches) {
			trace.constantBranches.define(resultRef, trace.getCurrentBlock().operations.back());
			// The value this call site created first is assigned here. It stays a copy of one value only if
			// this is the value it was copied from.
			const auto* originalSource =
			    originalOp->op == Op::ASSIGN ? std::get_if<TypedValueRef>(&originalOp->input[0]) : nullptr;
			if (originalSource == nullptr || originalSource->ref != ref.ref) {
				trace.constantBranches.assign(originalOp->resultRef.ref);
			}
		}
		trace.addAssignmentOperation(tag, originalOp->resultRef, {resultRef, ref.type}, ref.type);
		return originalOp->resultRef;
	}
	// A tag that is not in globalTagMap is not a control-flow merge either (checkTag() would look it up again and
	// find nothing), so the copy is recorded directly.
	auto resultRef = trace.getNextValueRef();
	auto& copy = trace.addAssignmentOperation(tag, {resultRef, ref.type}, ref, ref.type);
	if (state->foldConstantBranches) {
		trace.constantBranches.define(resultRef, trace.getCurrentBlock().operations.back());
	}
	return copy;
}

TypedValueRef& TraceContext::traceCall(void* fptn, Type resultType,
                                       const std::vector<tracing::TypedValueRef>& arguments,
                                       FunctionAttributes fnAttrs) {
	if (paused_) {
		verifyPausedOperation(CALL, resultType, nullptr, fptn);
		return dummyRef_;
	}
	// Normalization is session-wide: a call traced inside a region must normalize to
	// the same name as the same call traced outside one.
	auto functionName = session_->normalizedFunctionName(fptn);
	auto op = Op::CALL;
	return traceOperation(op, [&](Snapshot& tag) -> TypedValueRef& {
		auto* functionArguments =
		    state->executionTrace.getArena().create<FunctionCall>(FunctionCall {.functionName = std::move(functionName),
		                                                                        .mangledName = {},
		                                                                        .ptr = fptn,
		                                                                        .arguments = arguments,
		                                                                        .fnAttrs = fnAttrs,
		                                                                        .destructors = {}});
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {functionArguments});
	});
}

TypedValueRef& TraceContext::traceCallWithExceptionHandling(void* fptn, Type resultType,
                                                            const std::vector<tracing::TypedValueRef>& arguments,
                                                            FunctionAttributes fnAttrs, void* captureFunc) {
	if (paused_) {
		verifyPausedOperation(CALL_WITH_EXCEPTION_HANDLING, resultType, nullptr, fptn);
		return dummyRef_;
	}
	auto functionName = session_->normalizedFunctionName(fptn);
	auto op = Op::CALL_WITH_EXCEPTION_HANDLING;
	return traceOperation(op, [&](Snapshot& tag) -> TypedValueRef& {
		auto* functionArguments =
		    state->executionTrace.getArena().create<FunctionCall>(FunctionCall {.functionName = std::move(functionName),
		                                                                        .mangledName = {},
		                                                                        .ptr = fptn,
		                                                                        .captureFunc = captureFunc,
		                                                                        .arguments = arguments,
		                                                                        .fnAttrs = fnAttrs,
		                                                                        .destructors = activeDestructors});
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {functionArguments});
	});
}

TypedValueRef& TraceContext::traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
                                               const std::vector<tracing::TypedValueRef>& arguments,
                                               FunctionAttributes fnAttrs, void* captureFunc) {
	if (paused_) {
		return dummyRef_;
	}
	auto op = Op::INDIRECT_CALL;
	return traceOperation(op, [&](Snapshot& tag) -> TypedValueRef& {
		auto* indirectCall = state->executionTrace.getArena().create<IndirectFunctionCall>(
		    IndirectFunctionCall {.fnPtr = fnPtrRef,
		                          .captureFunc = captureFunc,
		                          .arguments = arguments,
		                          .fnAttrs = fnAttrs,
		                          .destructors = {}});
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {indirectCall});
	});
}

TypedValueRef&
TraceContext::traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
                                                     const std::vector<tracing::TypedValueRef>& arguments,
                                                     FunctionAttributes fnAttrs, void* captureFunc) {
	if (paused_) {
		return dummyRef_;
	}
	auto op = Op::INDIRECT_CALL_WITH_EXCEPTION_HANDLING;
	return traceOperation(op, [&](Snapshot& tag) -> TypedValueRef& {
		auto* functionArguments = state->executionTrace.getArena().create<IndirectFunctionCall>(
		    IndirectFunctionCall {.fnPtr = fnPtrRef,
		                          .captureFunc = captureFunc,
		                          .arguments = arguments,
		                          .fnAttrs = fnAttrs,
		                          .destructors = activeDestructors});
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {functionArguments});
	});
}

const std::string& TraceContext::registerNautilusFunction(const NautilusFunctionDefinition* definition,
                                                          std::function<void()> fwrapper, bool& newlyRegistered) {
	if (const auto it = session_->registeredFunctions.find(definition); it != session_->registeredFunctions.end()) {
		newlyRegistered = false;
		return it->second;
	}
	newlyRegistered = true;

	// Uniquify against names already claimed by *other* definitions. Two
	// NautilusFunctions may legitimately share a name; both must be traced,
	// and each needs its own name so the trace module, the IR and every
	// backend can tell them apart.
	std::string name = definition->name();
	if (session_->usedFunctionNames.contains(name)) {
		const std::string base = name;
		uint32_t suffix = 1;
		do {
			++suffix;
			name = base + "_" + std::to_string(suffix);
		} while (session_->usedFunctionNames.contains(name));
		log::warn("Two distinct NautilusFunctions are named '{}'; tracing the second as '{}'. Give them distinct "
		          "names to keep generated code readable.",
		          base, name);
	}
	session_->usedFunctionNames.insert(name);

	const auto [inserted, _] = session_->registeredFunctions.emplace(definition, std::move(name));
	session_->functionsToTrace.push_back(compiler::CompilableFunction(
	    inserted->second, std::move(fwrapper), definition->attributes(), definition, definition->location()));
	log::debug("Added function '{}' to functionsToTrace list. List now has {} functions", inserted->second,
	           session_->functionsToTrace.size());
	return inserted->second;
}

TypedValueRef& TraceContext::traceNautilusCall(const NautilusFunctionDefinition* definition,
                                               std::function<void()> fwrapper, Type resultType,
                                               const std::vector<tracing::TypedValueRef>& arguments,
                                               FunctionAttributes fnAttrs) {
	if (paused_) {
		return dummyRef_;
	}
	bool newlyRegistered = false;
	const auto& functionName = registerNautilusFunction(definition, fwrapper, newlyRegistered);
	auto op = Op::CALL;
	return traceOperation(op, [&](Snapshot& tag) -> TypedValueRef& {
		auto* functionArguments =
		    state->executionTrace.getArena().create<FunctionCall>(FunctionCall {.functionName = functionName,
		                                                                        .mangledName = functionName,
		                                                                        .ptr = (void*) definition,
		                                                                        .kind = CalleeKind::Internal,
		                                                                        .arguments = arguments,
		                                                                        .fnAttrs = fnAttrs,
		                                                                        .destructors = {},
		                                                                        .isNautilusCall = true});
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {functionArguments});
	});
}

TypedValueRef& TraceContext::traceNautilusCallWithExceptionHandling(
    const NautilusFunctionDefinition* definition, std::function<void()> fwrapper, Type resultType,
    const std::vector<tracing::TypedValueRef>& arguments, FunctionAttributes fnAttrs) {
	if (paused_) {
		return dummyRef_;
	}
	bool newlyRegistered = false;
	const auto& functionName = registerNautilusFunction(definition, fwrapper, newlyRegistered);
	auto op = Op::CALL_WITH_EXCEPTION_HANDLING;
	return traceOperation(op, [&](Snapshot& tag) -> TypedValueRef& {
		auto* functionArguments =
		    state->executionTrace.getArena().create<FunctionCall>(FunctionCall {.functionName = functionName,
		                                                                        .mangledName = functionName,
		                                                                        .ptr = (void*) definition,
		                                                                        .kind = CalleeKind::Internal,
		                                                                        .arguments = arguments,
		                                                                        .fnAttrs = fnAttrs,
		                                                                        .destructors = activeDestructors,
		                                                                        .isNautilusCall = true});
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {functionArguments});
	});
}

TypedValueRef& TraceContext::traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
                                                      std::function<void()> fwrapper) {
	if (paused_) {
		return dummyRef_;
	}
	bool newlyRegistered = false;
	const auto& functionName = registerNautilusFunction(definition, std::move(fwrapper), newlyRegistered);
	auto op = Op::FUNC_ADDR;
	auto resultType = Type::ptr;
	return traceOperation(op, [&](Snapshot& tag) -> TypedValueRef& {
		auto* functionArguments =
		    state->executionTrace.getArena().create<FunctionCall>(FunctionCall {.functionName = functionName,
		                                                                        .mangledName = functionName,
		                                                                        .ptr = (void*) definition,
		                                                                        .kind = CalleeKind::Internal,
		                                                                        .arguments = {},
		                                                                        .fnAttrs = {},
		                                                                        .destructors = {}});
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {functionArguments});
	});
}

void TraceContext::traceAssignment(const TypedValueRef& target, const TypedValueRef& source, Type resultType) {
	if (paused_) {
		return;
	}
	if (isFollowing()) {
		follow(ASSIGN);
		return;
	}
	auto tag = recordSnapshot();
	auto& trace = state->executionTrace;

	// Tag identity is purely a call-stack return-address chain (TagRecorder.cpp),
	// so a tag match here does not by itself prove this ASSIGN is a genuine
	// control-flow re-entry (a loop back-edge or an if/else merge point): the
	// identical call-stack shape, with an identical alive-variable footprint,
	// can also be reached while assigning a *different* target -- e.g. two
	// structurally-identical sibling arguments of the same call (`f(0, x, 0)`)
	// evaluated by the same argument-evaluation loop, or two slots of the same
	// array assigned via the same loop body. Distinguish the two by checking
	// whether the operation already recorded at this tag assigned the same
	// target: if not, this is an unrelated assignment that merely collided,
	// so record it fresh instead of forcing a bogus merge that would discard
	// everything traced afterwards (issue #382). This mirrors how traceCopy
	// already reconciles instead of merging when a repeated call site's
	// *source* legitimately differs (issue #95/#384).
	if (auto it = trace.globalTagMap.find(tag); it != trace.globalTagMap.end()) {
		auto& existing = it->second;
		auto* existingOp = trace.getBlocks()[existing.blockIndex]->operations[existing.operationIndex];
		if (existingOp->op != ASSIGN || existingOp->resultRef.ref != target.ref) {
			trace.addAssignmentOperation(tag, target, source, resultType);
			if (state->foldConstantBranches) {
				trace.constantBranches.assign(target.ref);
			}
			return;
		}
	}
	if (!trace.checkTag(tag)) {
		paused_ = true;
		startMergeVerification(false);
		return;
	}
	trace.addAssignmentOperation(tag, target, source, resultType);
	if (state->foldConstantBranches) {
		trace.constantBranches.assign(target.ref);
	}
}

void TraceContext::traceReturnOperation(Type resultType, const TypedValueRef& ref) {
	if (paused_) {
		verifyPausedOperation(RETURN, resultType);
		return;
	}
	if (parent_ != nullptr) {
		throw RuntimeException("Invalid region()" + describeCurrentFunction() +
		                       ": a region body returns void and cannot return from the enclosing "
		                       "function; assign to a val<T> captured by reference instead.");
	}
	if (isFollowing()) {
		follow(RETURN);
	} else {
		auto tag = recordSnapshot();
		state->executionTrace.addReturn(tag, resultType, ref);
	}
}

TypedValueRef& TraceContext::traceBinaryOp(Op op, Type resultType, const TypedValueRef& left,
                                           const TypedValueRef& right) {
	if (paused_) {
		verifyPausedOperation(op, resultType);
		return dummyRef_;
	}
	return traceOperation(op, [&](Snapshot& tag) -> TypedValueRef& {
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {left, right});
	});
}

TypedValueRef& TraceContext::traceUnaryOp(Op op, Type resultType, const TypedValueRef& input) {
	if (paused_) {
		verifyPausedOperation(op, resultType);
		return dummyRef_;
	}
	return traceOperation(op, [&](Snapshot& tag) -> TypedValueRef& {
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {input});
	});
}

TypedValueRef& TraceContext::traceTernaryOp(Op op, Type resultType, const TypedValueRef& first,
                                            const TypedValueRef& second, const TypedValueRef& third) {
	if (paused_) {
		verifyPausedOperation(op, resultType);
		return dummyRef_;
	}
	return traceOperation(op, [&](Snapshot& tag) -> TypedValueRef& {
		return state->executionTrace.addOperationWithResult(tag, op, resultType, {first, second, third});
	});
}

bool TraceContext::traceBool(const TypedValueRef& value, const double probability) {
	if (paused_) {
		verifyPausedOperation(CMP, Type::v);
		// In passive mode, return false to guarantee loop termination.
		return false;
	}

	bool result;
	bool shouldTerminate = false;

	if (state->symbolicExecutionContext.getCurrentMode() == SymbolicExecutionContext::MODE::FOLLOW) {
		auto recordResult = state->symbolicExecutionContext.follow();
		result = recordResult.branchDirection;
		shouldTerminate = recordResult.shouldTerminate;
	} else {
		// record
		auto tag = recordSnapshot();
		if (state->executionTrace.checkTag(tag)) {
			state->executionTrace.addCmpOperation(tag, value, probability);
			if (const auto direction = state->foldConstantBranches ? constantDirection(value) : std::nullopt) {
				// The condition is a constant so far: explore the direction it selects, and the other one only
				// if a value it was computed from turns out to be assigned (see ConstantBranches).
				auto& trace = state->executionTrace;
				auto& explorer = state->symbolicExecutionContext;
				trace.constantBranches.decide(trace.getCurrentBlock().operations.back(), *direction, explorer,
				                              explorer.decide(tag, *direction), constantSupport_);
				result = *direction;
				shouldTerminate = false;
			} else {
				auto recordResult = state->symbolicExecutionContext.record(tag);
				result = recordResult.branchDirection;
				shouldTerminate = recordResult.shouldTerminate;
			}
		} else {
			// Control flow merge/loop detected. Enter passive mode.
			paused_ = true;
			startMergeVerification(true);
			return false;
		}
	}

	if (shouldTerminate) {
		// The symbolic execution signals termination (SecondVisit): enter passive mode.
		paused_ = true;
		return false;
	}

	auto& currentOperation = state->executionTrace.getCurrentOperation();
	assert(currentOperation.op == CMP);

	uint32_t nextBlock;
	if (result) {
		nextBlock = std::get<BlockRef*>(currentOperation.input[1])->block;
	} else {
		nextBlock = std::get<BlockRef*>(currentOperation.input[2])->block;
	}
	state->executionTrace.setCurrentBlock(nextBlock);
	return result;
}

std::optional<bool> TraceContext::constantDirection(const TypedValueRef& condition) {
	constantSupport_.clear();
	const auto value = state->executionTrace.constantBranches.evaluate(condition.ref, constantSupport_);
	if (!value || value->type != Type::b) {
		return std::nullopt;
	}
	if (parent_ != nullptr) {
		// A region scope can explore the other direction only until its body is completely traced, so it
		// decides on values its body created and nothing else: only those cannot be assigned afterwards.
		const auto lastOuterRef = regionState().lastOuterRef;
		for (const auto ref : constantSupport_) {
			if (ref <= lastOuterRef) {
				return std::nullopt;
			}
		}
	}
	return value->bits != 0;
}

void TraceContext::runScope(std::function<void()>& body) {
	auto& symbolicExecutionContext = state->symbolicExecutionContext;
	auto traceIteration = 0;
	while (symbolicExecutionContext.shouldContinue()) {
		traceIteration = traceIteration + 1;
		log::trace("Trace Iteration {}", traceIteration);
		log::trace("{}", state->executionTrace);

		// Prepare for the next iteration. Rewinding to entryBlock_ is what
		// resetExecution() does for a function scope (entryBlock_ == 0) and what a
		// region scope needs to replay from its own entry instead of the function's.
		symbolicExecutionContext.next();
		state->executionTrace.setCurrentBlock(entryBlock_);
		resume(); // Reset persistent state (staticVars, aliveVars, paused_)

		// Execute the scope body - it always returns normally.
		body();

		// A region scope has no terminator of its own; see traceScopeExit().
		if (parent_ != nullptr) {
			traceScopeExit();
		}

		// After each iteration, the static variable stack must be empty.
		// Since the body completes normally, all destructors fire in order.
		assert(staticVars.empty() && "static variable stack not empty after tracing iteration");
	}
	log::debug("Scope traced with {} iterations", traceIteration);
}

TraceContext::RegionScopeState& TraceContext::regionState() {
	if (!regionState_) {
		regionState_ = std::make_unique<RegionScopeState>();
	}
	return *regionState_;
}

TraceContext& TraceContext::acquireChildScope() {
	auto& region = regionState();
	if (!region.childScope) {
		region.childScope = std::make_unique<TraceContext>();
	}
	return *region.childScope;
}

void TraceContext::initRegionScope(TraceContext& parent, uint32_t entry, uint32_t exit, TagRecorder& recorder,
                                   const RegionAttributes& attributes) {
	parent_ = &parent;
	session_ = parent.session_;
	entryBlock_ = entry;
	paused_ = false;
	staticVars.clear();
	aliveVars.reset();
	auto& region = regionState();
	region.exitBlock = exit;
	region.lastOuterRef = parent.state->executionTrace.lastValueRef;
	region.attributes = attributes;
	region.exitSnapshot.reset();
	// Regions recorded by a previous engagement of this pooled scope belong to that
	// engagement's body; their entries are unreachable from here.
	region.regionMemo.clear();
	region.symbolicExecutionContext.reset();
	state.emplace(recorder, parent.state->executionTrace, region.symbolicExecutionContext, parent.state->options);
}

void TraceContext::traceScopeExit() {
	// Each of the skipped cases has already been terminated by other machinery: a pass
	// paused by a control-flow merge had its jump added by processControlFlowMerge, a
	// pass paused by a second visit ends on the CMP that paused it, and a pass that ran
	// entirely in FOLLOW mode is replaying a marker that is already recorded.
	if (paused_ || isFollowing()) {
		return;
	}
	auto& region = regionState();

	// Nothing created inside a region may outlive it. A val<T> constructed in the body
	// and still held when the body returns owns a ref this scope allocated, and there is
	// no way to hand that to the enclosing scope correctly: on a replay pass the body is
	// skipped, so the C++ object is never constructed, and once the enclosing scope's
	// exploration flips from FOLLOW to RECORD every operation it records afterwards would
	// take its inputs from an object that does not exist. Assigning to a val<T> declared
	// outside the region has none of that problem -- that ref is allocated before the
	// region and stays stable across it -- which is why it is the supported way to carry
	// a value out. See docs/region.md.
	if (aliveVars.size() > 0) {
		std::string escaped;
		aliveVars.forEachAlive([&escaped](uint32_t ref, uint32_t) {
			escaped += (escaped.empty() ? "" : ", ") + std::string("$") + std::to_string(ref);
		});
		throw RuntimeException(
		    "Invalid region() " + region.attributes.toString() + describeCurrentFunction() +
		    ": a value created inside the region body outlives it (" + escaped +
		    "). Carry the value out through a val<T> declared outside the region and assigned to inside it.");
	}

	auto snapshot = recordSnapshot();
	if (!region.exitSnapshot.has_value()) {
		region.exitSnapshot = snapshot;
	} else if (*region.exitSnapshot != snapshot) {
		// Same escape set, different snapshot: the remaining input to the hash is the
		// static-variable stack, so a captured static_val was written inside the body.
		throw RuntimeException(
		    "Invalid region() " + region.attributes.toString() + describeCurrentFunction() +
		    ": the state alive at the end of the region body differs between the paths through it, so what escapes the "
		    "region would depend on which path was explored last. Build the escaping value on every path (assigning to "
		    "a val<T> declared outside the region merges across branches).");
	}
	auto& trace = state->executionTrace;
	if (!trace.checkTag(snapshot)) {
		// This pass's tail was merged with an earlier pass's exit. The pass is over.
		paused_ = true;
		return;
	}
	trace.getBlock(region.exitBlock).predecessors.emplace_back(trace.getCurrentBlockIndex());
	trace.addJumpOperation(snapshot, region.exitBlock);
}

void TraceContext::traceRegion(std::function<void()>& regionFunction, const RegionAttributes& attributes) {
	if (paused_) {
		return;
	}
	auto& trace = state->executionTrace;
	// A region is an operation to its enclosing scope and a function to its own body:
	// identified at its call site exactly like any other traced operation.
	auto key = recordSnapshot();

	if (isFollowing()) {
		// Memoized replay: the body was fully explored when it was first reached, so
		// skip it and continue where it handed control back. The tagged jump recorded
		// below is invisible here - the cursor traverses JMPs transparently - which is
		// why this looks the region up by key rather than following the operation.
		auto& memo = regionState().regionMemo;
		auto memoized = memo.find(key);
		if (memoized == memo.end()) {
			throw RuntimeException("Invalid region() " + attributes.toString() + describeCurrentFunction() +
			                       ": replaying a recorded path reached a region() call site that was not recorded "
			                       "there.");
		}
		trace.setCurrentBlock(memoized->second.exitBlock);
		return;
	}

	if (!trace.checkTag(key)) {
		// Re-entering the same region call site in the same state is a control-flow
		// re-entry (a loop around the region); checkTag has merged, so this pass ends.
		paused_ = true;
		return;
	}

	auto entry = trace.createBlock();
	auto exit = trace.createBlock();
	trace.getBlock(entry).predecessors.emplace_back(trace.getCurrentBlockIndex());
	trace.addJumpOperation(key, entry);
	trace.setCurrentBlock(entry);

	// The recorder is rooted at this frame's return address, so tags inside the body are
	// the call path *from the region entry* and cannot collide with the enclosing
	// scope's. It is owned by the session because the Tag* it mints outlive the region.
	auto& recorder = session_->regionState().tagRecorders.emplace_back(
	    reinterpret_cast<TagAddress>(__builtin_return_address(0)), trace.getArena());
	auto& child = acquireChildScope();
	child.initRegionScope(*this, entry, exit, recorder, attributes);
	const auto firstDecision = trace.constantBranches.getDecisionCount();

	// The region's attributes are metadata on the enclosing trace, not an operation in it:
	// recorded once, here, against the blocks that bound the body about to be traced.
	auto regionIndex = trace.addRegion(attributes, entry);

	// Everything recorded until the body is done belongs to this region -- by the child
	// scope, and by any region nested inside it, since every scope records into this one
	// trace. The enclosing region (NO_REGION at function level) is restored afterwards.
	auto enclosingRegion = trace.setCurrentRegion(regionIndex);
	setActiveTracer(&child);
	try {
		child.runScope(regionFunction);
		// A body that only reaches its end in a direction that a constant ruled out never completes when it
		// runs. Tracing it has to complete all the same, as it does without constant branch folding: the
		// decisions of the body are given up and the directions they kept back are explored.
		while (trace.getBlock(exit).predecessors.empty() && trace.constantBranches.takeBackFrom(firstDecision)) {
			child.runScope(regionFunction);
		}
	} catch (...) {
		setActiveTracer(this);
		trace.setCurrentRegion(enclosingRegion);
		throw;
	}
	setActiveTracer(this);
	trace.setCurrentRegion(enclosingRegion);
	// The body is completely explored, so the branches it decided from constants stay decided.
	trace.constantBranches.seal(firstDecision);

	// The body may have released or re-keyed destructors this scope registered (a
	// move-assignment between two vals declared outside the region does both), and it
	// did so on the copy it was seeded with in resume(). Take that copy back so the calls
	// recorded after the region unwind what is actually live. Everything the body itself
	// registered is gone again by now: a val<T> created inside it cannot outlive it (see
	// traceScopeExit()), so only this scope's own, updated entries remain.
	activeDestructors = std::move(child.activeDestructors);

	if (trace.getBlock(exit).predecessors.empty()) {
		// No pass of the body ever ran to completion, so nothing reaches the block the
		// enclosing scope is about to continue in. Diagnose it here rather than let a
		// later phase fail on an unreachable block.
		throw RuntimeException("Invalid region() " + attributes.toString() + describeCurrentFunction() +
		                       ": no path through the region body reached its end, so the enclosing function cannot "
		                       "continue after it.");
	}

	child.state.reset();

	trace.setCurrentBlock(exit);
	regionState().regionMemo[key] = RegionRecord {entry, exit};
}

std::unique_ptr<ExecutionTrace> TraceContext::trace(std::function<void()>& traceFunction,
                                                    const engine::Options& options, Arena& arena) {
	log::debug("Initialize Tracing");
	auto rootAddress = __builtin_return_address(0);
	auto tr = tracing::TagRecorder((tracing::TagAddress) rootAddress, arena);

	// The ExecutionTrace borrows the caller-provided arena for all
	// allocations; the arena must outlive the returned trace.
	auto executionTrace = std::make_unique<ExecutionTrace>(arena);
	SymbolicExecutionContext symbolicExecutionContext;

	// Initialize TraceContext with references to our objects
	auto tc = initialize(tr, *executionTrace, symbolicExecutionContext, options);
	// Ensure the thread-local active tracer is cleared even if an exception
	// (e.g. RuntimeException from ExecutionTrace or from the traced function)
	// escapes the loop below - this variant has no try/catch by design.
	ActiveTracerGuard activeTracerGuard;

	// Symbolic execution loop: explore all execution paths.
	// No try/catch needed - the traced function always returns normally.
	if (tc->regionState_) {
		tc->regionState_->tagRecorders.clear();
		tc->regionState_->regionMemo.clear();
	}
	tc->entryBlock_ = 0;
	tc->parent_ = nullptr;
	tc->runScope(traceFunction);
	// A function that only returns in a direction that a constant ruled out is traced without a return. Its
	// trace has to have the one it has without constant branch folding, so the decisions are given up.
	while (executionTrace->returnRefs.empty() && executionTrace->constantBranches.takeBackFrom(0)) {
		tc->runScope(traceFunction);
	}
	executionTrace->materializeCopySites();

	// Clean up: reset state pointer. activeTracer is cleared by ActiveTracerGuard.
	tc->state.reset();
	// The trace is complete, so the branches that are still decided from a constant are folded, and the blocks
	// that only bounded region bodies or folded branches can go.
	executionTrace->foldDecidedBranches();
	executionTrace->collapseRegionSeams();
	resolveCalleeNames(*executionTrace, options);

	log::trace("Final trace: {}", *executionTrace);

	return executionTrace;
}

std::unique_ptr<TraceModule> TraceContext::Trace(std::list<compiler::CompilableFunction>& functions,
                                                 const engine::Options& options, Arena& arena) {
	return traceContext.startTrace(functions, options, arena);
}

std::unique_ptr<TraceModule> TraceContext::startTrace(std::list<compiler::CompilableFunction>& functions,
                                                      const engine::Options& options, Arena& arena) {
	log::debug("Initialize Tracing");
	auto traceModule = std::make_unique<TraceModule>();
	functionsToTrace = functions;
	registeredFunctions.clear();
	usedFunctionNames.clear();
	setActiveTracer(this);
	// Ensure the thread-local active tracer is cleared even if an exception
	// escapes the per-function loop below.
	ActiveTracerGuard activeTracerGuard;

	bool isFirstFunction = true;
	while (!functionsToTrace.empty()) {
		auto currentFunction = functionsToTrace.front();
		functionsToTrace.pop_front();
		if (traceModule->hasFunction(currentFunction.getName())) {
			// Already traced under this name -- typically a NautilusFunction
			// sharing a name with a module-registered entry function. Record
			// this identity against the existing body anyway: its call sites
			// mint a function-table entry keyed on it, and that entry has to
			// resolve to the same function as the body's own.
			traceModule->addFunctionDefinition(currentFunction.getName(), currentFunction.getDefinition());
			log::debug("Function '{}' already traced, skipping.", currentFunction.getName());
			continue;
		}

		auto& executionTrace = traceModule->addNewFunction(currentFunction.getName(), arena);
		// Tag the first popped function as the entry point. Everything else in
		// the queue was `invoke`d by some other traced function; that alone
		// cannot tell us host-vs-device side (a plain NautilusFunction may be
		// invoked from either), so non-entry classification is left to a
		// downstream call-graph pass. `kernel` rides through unchanged from
		// NautilusKernelFunction.
		auto attributes = currentFunction.getAttributes();
		if (isFirstFunction) {
			attributes["entry"] = "true";
			isFirstFunction = false;
		}
		traceModule->setFunctionAttributes(currentFunction.getName(), attributes);
		traceModule->setFunctionLocation(currentFunction.getName(), currentFunction.getLocation());
		// Carry the definition identity through to IR conversion, which uses it
		// to bind this body to the function-table id its call sites minted.
		traceModule->addFunctionDefinition(currentFunction.getName(), currentFunction.getDefinition());
		session_->currentFunctionName_ = currentFunction.getName();
		session_->currentFunctionLocation_ = currentFunction.getLocation();
		auto wrapperFunc = currentFunction.getFunction();

		auto rootAddress = __builtin_return_address(0);
		auto tr = tracing::TagRecorder((tracing::TagAddress) rootAddress, arena);
		SymbolicExecutionContext symbolicExecutionContext;
		state.emplace(tr, executionTrace, symbolicExecutionContext, options);

		// Region bookkeeping is scoped to one function trace: the recorders because the
		// Tag* they mint are only referenced by this function's trace, the memo because
		// its keys are those tags.
		if (regionState_) {
			regionState_->tagRecorders.clear();
			regionState_->regionMemo.clear();
		}
		entryBlock_ = 0;
		parent_ = nullptr;
		runScope(wrapperFunc);
		// See Trace(): a function that only returns in a direction that a constant ruled out.
		while (executionTrace.returnRefs.empty() && executionTrace.constantBranches.takeBackFrom(0)) {
			runScope(wrapperFunc);
		}
		executionTrace.materializeCopySites();

		state.reset();
		// The trace is complete, so the branches that are still decided from a constant are folded, and the
		// blocks that only bounded region bodies or folded branches can go.
		executionTrace.foldDecidedBranches();
		executionTrace.collapseRegionSeams();
		resolveCalleeNames(executionTrace, options);
		log::trace("Final trace: {}", executionTrace);
	}

	// activeTracer is cleared by ActiveTracerGuard.
	return traceModule;
}

void TraceContext::allocateValRef(ValueRef ref) {
	if (paused_) {
		return;
	}
	aliveVars.increment(ref);
}

void TraceContext::freeValRef(ValueRef ref) {
	if (paused_) {
		return;
	}
	if (parent_ != nullptr && !aliveVars.isAlive(ref)) {
		// A value created outside this region and released inside it (e.g. moved into a
		// region-local variable) is counted by the scope that allocated it. Walk out to
		// that scope rather than decrementing a count this one never took.
		for (auto* scope = parent_; scope != nullptr; scope = scope->parent_) {
			if (scope->aliveVars.isAlive(ref)) {
				scope->aliveVars.decrement(ref);
				return;
			}
		}
	}
	aliveVars.decrement(ref);
}

void TraceContext::pushStaticVal(void* valPtr, size_t size) {
	// Always maintain the static variable stack, even in passive mode.
	// Static variables may have been pushed before entering passive mode,
	// and their destructors will call popStaticVal after.
	staticVars.emplace_back(valPtr, size);
	if (!paused_ && log::options::getLogStaticVars()) {
		log::info("pushStaticVal: [{}]", formatStaticVars());
	}
}

void TraceContext::popStaticVal() {
	// Always maintain the static variable stack, even in passive mode.
	if (!paused_ && log::options::getLogStaticVars()) {
		log::info("popStaticVal: [{}] (popping last)", formatStaticVars());
	}
	staticVars.pop_back();
}

std::string TraceContext::formatStaticVars() const {
	std::string result;
	for (size_t i = 0; i < staticVars.size(); i++) {
		if (i > 0) {
			result += ", ";
		}
		result += std::to_string(getStaticVarValue(staticVars[i]));
	}
	return result;
}

std::string TraceContext::normalizedFunctionName(void* fnptr) {
	if (!state->normalizeFunctionNames) {
		return {};
	}
	auto [it, inserted] = state->normalizedFunctionNameCache.try_emplace(fnptr, state->nextNormalizedFunctionIndex);
	if (inserted) {
		state->nextNormalizedFunctionIndex++;
	}
	return "runtimeFunc" + std::to_string(it->second);
}

bool TraceContext::shouldResolveCalleeNames(const engine::Options& options) {
	// Names never affect the generated code's behaviour -- callees are identified by
	// address -- so they are only worth their dladdr cost when someone will read them: a
	// debugger or a profiler looking at the JIT-compiled code.
	const bool inspected = options.getOptionOrDefault("debug", false) || options.getOptionOrDefault("perf", false) ||
	                       options.getOptionOrDefault("perf.sample", false);
	return options.getOptionOrDefault("engine.resolveFunctionNames", inspected);
}

void TraceContext::resolveCalleeNames(ExecutionTrace& trace, const engine::Options& options) {
	if (!shouldResolveCalleeNames(options)) {
		return;
	}
	const bool demangleFunctionNames = options.getOptionOrDefault("engine.demangleFunctionNames", true);
	auto resolve = [&](void* fnptr, std::string& functionName, std::string& mangledName) {
		if (!mangledName.empty()) {
			return;
		}
		const auto& resolved = resolveFunctionName(fnptr);
		mangledName = resolved.mangled;
		// Already set when the name was normalized at trace time.
		if (functionName.empty()) {
			functionName = demangleFunctionNames ? resolved.demangled : resolved.mangled;
		}
	};
	auto resolveDestructors = [&](std::vector<FunctionCall::Destructor>& destructors) {
		for (auto& destructor : destructors) {
			resolve(destructor.ptr, destructor.functionName, destructor.mangledName);
		}
	};
	for (auto* block : trace.getBlocks()) {
		for (auto* operation : block->operations) {
			for (auto& input : operation->input) {
				if (auto** call = std::get_if<FunctionCall*>(&input); call != nullptr && *call != nullptr) {
					if ((*call)->kind == CalleeKind::External) {
						resolve((*call)->ptr, (*call)->functionName, (*call)->mangledName);
					}
					resolveDestructors((*call)->destructors);
				} else if (auto** indirect = std::get_if<IndirectFunctionCall*>(&input);
				           indirect != nullptr && *indirect != nullptr) {
					resolveDestructors((*indirect)->destructors);
				}
			}
		}
	}
}

constexpr size_t fnv_prime = 0x100000001b3;
constexpr size_t offset_basis = 0xcbf29ce484222325;

uint64_t hashStaticVector(const std::vector<StaticVarHolder>& data) {
	size_t hash = offset_basis;
	for (auto& entry : data) {
		uint64_t val = 0;
		std::memcpy(&val, entry.ptr, entry.size);
		hash ^= val;
		hash *= fnv_prime;
	}
	return hash;
}

Snapshot TraceContext::recordSnapshot() {
	return {state->tagRecorder.createTag(), hashStaticVector(staticVars) ^ aliveVars.hash()};
}

} // namespace nautilus::tracing

namespace nautilus::tracing {

static constexpr uint32_t MAX_VERIFIED_OPERATIONS = 10000;

void TraceContext::startMergeVerification(bool atBranch) {
	if (!state->verifyMerges) {
		return;
	}
	auto& trace = state->executionTrace;
	verification_ = MergeVerification {.active = true,
	                                   .block = trace.lastMergeBlock,
	                                   .index = 1,
	                                   .steps = 0,
	                                   .mergeBlock = trace.lastMergeBlock};
	if (atBranch) {
		/// The merge happened at a branch: in passive mode, traceBool returns false, so the path continues with the
		/// false target of the recorded branch.
		const auto& block = *trace.getBlocks()[trace.lastMergeBlock];
		if (block.operations.empty() || block.operations[0]->op != CMP) {
			verification_.active = false;
			return;
		}
		verification_.block = std::get<BlockRef*>(block.operations[0]->input[2])->block;
		verification_.index = 0;
	}
}

const TraceOperation* TraceContext::nextRecordedOperation() {
	const auto& blocks = state->executionTrace.getBlocks();
	for (uint32_t jumps = 0; jumps < MAX_VERIFIED_OPERATIONS; ++jumps) {
		const auto& block = *blocks[verification_.block];
		if (verification_.index >= block.operations.size()) {
			/// Not traced yet: symbolic execution explores this part of the recorded path in a later pass, so there
			/// is nothing to compare with.
			verification_.active = false;
			return nullptr;
		}
		const auto* operation = block.operations[verification_.index];
		if (operation->op == JMP) {
			verification_.block = std::get<BlockRef*>(operation->input[0])->block;
			verification_.index = 0;
			continue;
		}
		if (operation->op == ASSIGN) {
			++verification_.index;
			continue;
		}
		return operation;
	}
	return nullptr;
}

void TraceContext::verifyPausedOperation(Op op, Type type, const ConstantLiteral* literal, void* callee) {
	if (!verification_.active || op == ASSIGN) {
		return;
	}
	if (++verification_.steps > MAX_VERIFIED_OPERATIONS) {
		verification_.active = false;
		return;
	}
	const auto* expected = nextRecordedOperation();
	if (expected == nullptr) {
		return;
	}
	std::string difference;
	if (expected->op != op) {
		difference = std::string("the recorded path traces ") + toString(expected->op) + ", the merged path " + toString(op);
	} else if (type != Type::v && expected->resultType != type) {
		difference = std::string(toString(op)) + " with result type " + toString(expected->resultType) + " vs " +
		             toString(type);
	} else if (literal != nullptr && !expected->input.empty() &&
	           std::holds_alternative<ConstantLiteral>(expected->input[0]) &&
	           std::get<ConstantLiteral>(expected->input[0]) != *literal) {
		difference = "a constant differs";
	} else if (callee != nullptr) {
		for (const auto& input : expected->input) {
			if (std::holds_alternative<FunctionCall*>(input) && std::get<FunctionCall*>(input)->ptr != callee) {
				difference = "a different function is called";
			}
		}
	}
	if (!difference.empty()) {
		verification_.active = false;
		throw RuntimeException("Invalid trace (engine.verifyMerges)" + describeCurrentFunction() +
		                       ": two paths with the same snapshot merged, but they continue differently (" + difference +
		                       ", " + std::to_string(verification_.steps) +
		                       " operations after the merge). Plain C++ state that is not part of the trace (a bool, an "
		                       "int, a std::function, ...) differs between the paths.");
	}
	if (op == CMP) {
		verification_.block = std::get<BlockRef*>(expected->input[2])->block;
		verification_.index = 0;
	} else {
		++verification_.index;
	}
	if (op == RETURN) {
		verification_.active = false;
	}
}

} // namespace nautilus::tracing
