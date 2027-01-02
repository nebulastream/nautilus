#include "nautilus/tracing/nir/ExplicitTracer.hpp"
#include "nautilus/tracing/nir/TracedOperationsImpl.hpp"

namespace nautilus::tracing::nirtrace {

ExplicitTracer::ExplicitTracer() = default;
ExplicitTracer::~ExplicitTracer() = default;

void ExplicitTracer::recordFunction(TracingSession& session, FlatTrace& trace, std::function<void()>& body) {
	session_ = &session;
	TagRecorder tagRecorder(*session.arena, ++session.lastRecorder);
	scope_.emplace(Scope {ScopeKind::Function, tagRecorder, trace});
	const OnExit closeScope([&] { scope_.reset(); });
	setActiveTracer(this);
	runScope(body);
}

void ExplicitTracer::runScope(std::function<void()>& body) {
	auto& statistics = session_->statistics;
	const bool isFunction = parent_ == nullptr;
	scope_->tagRecorder.setRoot(__builtin_frame_address(0), __builtin_return_address(0));
	++statistics.iterations;
	scope_->trace.setCurrentBlock(scope_->entryBlock);
	resume();
	if (isFunction) {
		timer_.start(false);
	}
	try {
		body();
	} catch (const LeaveBody&) {
		unwindThrown_ = false;
	}
	swallowedLeaveBody();
	if (isFunction) {
		timer_.stop(statistics);
	} else if (!paused_ && scope_->kind != ScopeKind::LoopHeader) { // which ended in the branch on the condition
		requireNothingEscapes();
		jumpTo(scope_->exitBlock);
	}
	assert(staticVars_.empty() && "static variable stack not empty after tracing iteration");
	session_->noteScope(1, nullptr);
}

// ---- operations ----------------------------------------------------------------------------------------------------

template <typename Operands>
inline uint32_t ExplicitTracer::checkedOperands(Operands&& operands) const {
	return IMPLICIT_TRACING && session_->options.checkPaths ? operands() : 0;
}

template <typename Operands, typename OnCreation>
inline TypedValueRef& ExplicitTracer::traceOperation(Operands&& operands, OnCreation&& onCreation,
                                                     const OperandConstants&) {
	if (paused_) {
		return skipPaused();
	}
	Snapshot tag = untaggedSnapshot();
	const auto first = scope_->trace.nextId();
	auto& result = onCreation(tag);
	if (const auto hash = checkedOperands(operands); hash != 0 && first < scope_->trace.meta.size()) [[unlikely]] {
		scope_->trace.meta[first].operands = hash;
	}
	return result;
}

TypedValueRef& ExplicitTracer::traceConstant(Type type, const ConstantLiteral& value) {
	return paused_ ? skipPaused() : recordConstant(untaggedSnapshot(), type, value);
}

TypedValueRef ExplicitTracer::constantOperand(Type type, uint64_t bits) {
	return paused_ ? TypedValueRef(nir::makeConstRef(0), type) : internConstant(type, bits);
}

TypedValueRef& ExplicitTracer::traceCopy(TypedValueRef ref) {
	if (paused_) {
		return skipPaused();
	}
	noteCopy(std::exchange(nextCopyExplicit_, false));
	return record(untaggedSnapshot(), instruction(NOp::Var, typeInfo(ref.type).id, ref.ref), ref.type,
	              checkedOperands([&] { return operandsOf(ASSIGN, ref); }));
}

void ExplicitTracer::traceAssignment(TypedValueRef target, TypedValueRef source, Type) {
	if (paused_) {
		skipPaused();
		return;
	}
	++session_->statistics.copiesAssign;
	record(untaggedSnapshot(), instruction(NOp::Assign, TypeId::Void, target.ref, source.ref), Type::v,
	       checkedOperands([&] { return operandsOf(ASSIGN, target, source); }));
}

void ExplicitTracer::traceReturnOperation(Type resultType, TypedValueRef ref) {
	if (paused_) {
		skipPaused();
		return;
	}
	requireFunctionScope();
	noteSource(recordReturnOperation(untaggedSnapshot(), resultType, ref));
}

TypedValueRef& ExplicitTracer::traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right,
                                                    double probability) {
	if (paused_) {
		return skipPaused();
	}
	if (!session_->options.shortCircuit) {
		return traceBinaryOp(op, Type::b, marker, right);
	}
	return recordShortCircuitEnd(op, marker, right, probability,
	                             checkedOperands([&] { return operandsOf(op, marker, right); }));
}

#ifdef ENABLE_IMPLICIT_TRACING
bool ExplicitTracer::traceBool(TypedValueRef, double) {
	if (!paused_) {
		failNativeBranch();
	}
	++session_->statistics.pausedOperations;
	return pausedDirection();
}
#endif

template class TracedOperations<ExplicitTracer>;

} // namespace nautilus::tracing::nirtrace
