#pragma once

#include "nautilus/tracing/nir/TracedOperations.hpp"

namespace nautilus::tracing::nirtrace {

/**
 * @brief The tracer of functions whose control flow is explicit: If, While and For of `nautilus/control_flow.hpp`.
 *
 * It runs every scope once, and what the scope does is what is recorded. There is no other path to replay or to merge
 * with, so an operation costs its record: no frame walk, no snapshot, no look-up. It records the functions of the C API
 * (`FunctionRecorder`), those with `tracing.requireExplicitControlFlow`, and the bodies of all constructs. In a build
 * without ENABLE_IMPLICIT_TRACING it is the only tracer.
 */
class ExplicitTracer final : public TracedOperations<ExplicitTracer> {
public:
	ExplicitTracer();
	~ExplicitTracer() override;

	TypedValueRef& traceConstant(Type type, const ConstantLiteral& value) override;
	TypedValueRef constantOperand(Type type, uint64_t bits) override;
	TypedValueRef& traceCopy(TypedValueRef ref) override;
	void traceAssignment(TypedValueRef target, TypedValueRef source, Type resultType) override;
	void traceReturnOperation(Type type, TypedValueRef ref) override;
	TypedValueRef& traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right, double probability) override;
#ifdef ENABLE_IMPLICIT_TRACING
	/// There is no native branch here: fails (NAUT-T010), unless the pass is over.
	bool traceBool(TypedValueRef value, double probability) override;
#endif

	/// Records the function @p body into @p trace.
	void recordFunction(TracingSession& session, FlatTrace& trace, std::function<void()>& body);

private:
	friend class ScopeTracer;
	friend class TracedOperations<ExplicitTracer>;

	template <typename Operands, typename OnCreation>
	__attribute__((always_inline)) inline TypedValueRef& traceOperation(Operands&& operands, OnCreation&& onCreation,
	                                                                    const OperandConstants& constants = {});
	void enteredShortCircuit() {
	}
	/// The hash of the operands that @p operands returns, if `tracing.checkPaths` is going to compare it.
	template <typename Operands>
	__attribute__((always_inline)) inline uint32_t checkedOperands(Operands&& operands) const;
	void runScope(std::function<void()>& body);
};

extern template class TracedOperations<ExplicitTracer>;

} // namespace nautilus::tracing::nirtrace
