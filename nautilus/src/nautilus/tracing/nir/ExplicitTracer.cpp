#include "nautilus/tracing/nir/ExplicitTracer.hpp"
#include "nautilus/tracing/nir/TracedOperationsImpl.hpp"
#include <chrono>

namespace nautilus::tracing::nirtrace {

ExplicitTracer::ExplicitTracer() = default;
ExplicitTracer::~ExplicitTracer() = default;

void ExplicitTracer::recordFunction(TracingSession& session, FlatTrace& trace, std::function<void()>& body) {
	const FunctionScope function(*this, session, trace);
	const auto start = std::chrono::steady_clock::now();
	runScope(body);
	session.statistics.firstRunMs +=
	    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
}

void ExplicitTracer::runScope(std::function<void()>& body) {
	scope_->tagRecorder.setRoot(__builtin_frame_address(0), __builtin_return_address(0));
	++session_->statistics.iterations;
	scope_->trace.setCurrentBlock(scope_->entryBlock);
	resume();
	try {
		body();
	} catch (const LeaveBody&) {
		unwindThrown_ = false;
	}
	swallowedLeaveBody();
	// a function ends in its returns, and the header of a loop in the branch on the condition
	if (!paused_ && scope_->kind != ScopeKind::Function && scope_->kind != ScopeKind::LoopHeader) {
		requireNothingEscapes();
		jumpTo(scope_->exitBlock);
	}
	assert(staticVars_.empty() && "static variable stack not empty after tracing iteration");
	session_->noteScope(1, nullptr);
}

// ---- operations ----------------------------------------------------------------------------------------------------

template <typename Operands, typename OnCreation>
inline TypedValueRef& ExplicitTracer::traceOperation(Operands&& operands, OnCreation&& onCreation,
                                                     const OperandConstants&) {
	if (paused_) {
		return skipPaused();
	}
	const Snapshot tag = untaggedSnapshot();
	[[maybe_unused]] const auto first = scope_->trace.nextId();
	auto& result = onCreation(tag);
	if constexpr (IMPLICIT_TRACING) {
		// an `ImplicitTracer` runs the recording again and compares them
		if (session_->options.checkPaths && first < scope_->trace.meta.size()) [[unlikely]] {
			scope_->trace.meta[first].operands = operands();
		}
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
	return traceOperation([&] { return operandsOf(ASSIGN, ref); },
	                      [&](const Snapshot& tag) -> TypedValueRef& {
		                      noteCopy(std::exchange(nextCopyExplicit_, false));
		                      return record(tag, instruction(NOp::Var, typeInfo(ref.type).id, ref.ref), ref.type);
	                      });
}

void ExplicitTracer::traceAssignment(TypedValueRef target, TypedValueRef source, Type) {
	traceOperation([&] { return operandsOf(ASSIGN, target, source); },
	               [&](const Snapshot& tag) -> TypedValueRef& {
		               ++session_->statistics.copiesAssign;
		               return record(tag, instruction(NOp::Assign, TypeId::Void, target.ref, source.ref), Type::v);
	               });
}

void ExplicitTracer::traceReturnOperation(Type resultType, TypedValueRef ref) {
	if (paused_) {
		skipPaused();
		return;
	}
	requireFunctionScope();
	noteSource(recordReturnOperation(untaggedSnapshot(), resultType, ref));
}

template class TracedOperations<ExplicitTracer>;

} // namespace nautilus::tracing::nirtrace
