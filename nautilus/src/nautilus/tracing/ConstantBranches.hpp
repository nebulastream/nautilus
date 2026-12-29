#pragma once

#include "TraceOperation.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/tracing/TypedValueRef.hpp"
#include "nautilus/tracing/Types.hpp"
#include "symbolic_execution/SymbolicExecutionPath.hpp"
#include <cstdint>
#include <optional>
#include <span>
#include <vector>

namespace nautilus::tracing {

class SymbolicExecutionContext;

/// The value of a traced integer or bool the trace defines as a constant. `bits` holds the value truncated to the
/// width of `type`.
struct ConstantValue {
	Type type;
	uint64_t bits;
};

/**
 * @brief Decides branches on constant conditions while a function is traced (`engine.foldConstantBranches`).
 *
 * A traced value is a constant if the trace defines it exactly once, as a literal or as an operation over
 * constants. Whether a value is defined exactly once is only known when the whole function is traced, so a branch on
 * a value that is a constant so far is decided provisionally: the tracer records the CMP as usual, explores only the
 * direction the constant selects, and keeps the other one back. If any value the condition was computed from is
 * assigned later, on any path, the decision is taken back and the other direction is explored like that of any
 * other branch. The decisions that are left when tracing ends are final, and ExecutionTrace::foldDecidedBranches
 * replaces their CMPs by jumps.
 *
 * The trace itself is recorded unchanged: every operation on a constant is still traced, and only the exploration of
 * a branch is skipped. A path that merges into code traced after a decision is therefore covered by it as well: the
 * decision holds for every path, or it is taken back.
 *
 * Everything is kept in the arena of the trace, and what is done for an operation that is recorded is one store:
 * tracing a function without constant branches should cost close to nothing more with the option on.
 */
class ConstantBranches {
public:
	/// A branch whose direction was decided from a constant.
	struct Decision {
		/// The CMP the decision is about.
		const TraceOperation* branch;
		/// The scope that explores the other direction if the decision is taken back. Null once that scope is
		/// done, which makes the decision final.
		SymbolicExecutionContext* explorer;
		/// The path to the direction that was not explored, as the explorer keeps it back.
		HeldBackPath heldBack;
		bool direction;
		bool takenBack;
	};

	/// Set from `engine.foldConstantBranches` when a function starts being traced.
	bool enabled = false;
	/// Whether `enabled` was set: the scopes that trace the regions of a function share its trace, and only the
	/// first one has to look the option up.
	bool configured = false;

	explicit ConstantBranches(common::Arena& arena) : arena(&arena) {
	}

	/// Records @p definition as the operation that creates @p ref.
	void define(ValueRef ref, const TraceOperation* definition) {
		if (ref >= valueCapacity) [[unlikely]] {
			growValues(ref);
		}
		values[ref].definition = definition;
	}

	/// Records an assignment to the existing value @p ref, and takes back every decision that depends on it.
	void assign(ValueRef ref) {
		if (ref >= valueCapacity) {
			// A value without a recorded definition is not a constant to begin with.
			return;
		}
		auto& value = values[ref];
		value.definition = nullptr;
		if (value.watchers != nullptr) [[unlikely]] {
			takeBack(value);
		}
	}

	/// Evaluates @p ref if it is a constant so far, appending every value it was computed from to @p support.
	[[nodiscard]] std::optional<ConstantValue> evaluate(ValueRef ref, std::vector<ValueRef>& support) const;

	/// Records that @p branch was decided to go @p direction because of the values in @p support, and that
	/// @p explorer keeps @p heldBack back for it.
	void decide(const TraceOperation* branch, bool direction, SymbolicExecutionContext& explorer, HeldBackPath heldBack,
	            const std::vector<ValueRef>& support);

	/// Makes the decisions from @p firstDecision on final: the scope that took them is done and cannot explore
	/// another direction.
	void seal(uint32_t firstDecision) {
		for (auto index = firstDecision; index < decisionCount; ++index) {
			decisions[index].explorer = nullptr;
		}
	}

	/// Takes back every decision from @p firstDecision on that still can be, and returns whether there was one.
	bool takeBackFrom(uint32_t firstDecision);

	[[nodiscard]] uint32_t getDecisionCount() const {
		return decisionCount;
	}

	[[nodiscard]] std::span<const Decision> getDecisions() const {
		return {decisions, decisionCount};
	}

private:
	/// An entry in the list of decisions that depend on a value.
	struct Watcher {
		uint32_t decision;
		Watcher* next;
	};

	/// What is known about a value, indexed by ValueRef. All zero for a value nothing is known about.
	struct Value {
		/// The operation that creates the value. Null if it was not recorded, or once the value is assigned: in
		/// both cases the value is not a constant.
		const TraceOperation* definition;
		Watcher* watchers;
	};

	void growValues(ValueRef ref);
	void takeBack(Value& value);

	common::Arena* arena;
	Value* values = nullptr;
	uint32_t valueCapacity = 0;
	Decision* decisions = nullptr;
	uint32_t decisionCount = 0;
	uint32_t decisionCapacity = 0;
};

} // namespace nautilus::tracing
