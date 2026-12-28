#pragma once

#include "TraceOperation.hpp"
#include "nautilus/tracing/Snapshot.hpp"
#include "nautilus/tracing/TypedValueRef.hpp"
#include "nautilus/tracing/Types.hpp"
#include <cstdint>
#include <optional>
#include <unordered_map>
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
 */
class ConstantBranches {
public:
	/// A branch whose direction was decided from a constant.
	struct Decision {
		/// The CMP the decision is about.
		const TraceOperation* branch;
		bool direction;
		Snapshot tag;
		/// The scope that explores the other direction if the decision is taken back. Null once that scope is
		/// done, which makes the decision final.
		SymbolicExecutionContext* explorer;
		bool takenBack = false;
	};

	/// Set from `engine.foldConstantBranches` when a function starts being traced.
	bool enabled = false;

	/// Records @p definition as the operation that creates @p ref.
	void define(ValueRef ref, const TraceOperation* definition) {
		if (ref >= definitions.size()) {
			definitions.resize(static_cast<size_t>(ref) * 2 + 16, nullptr);
			assigned.resize(definitions.size(), 0);
		}
		definitions[ref] = definition;
	}

	/// The operation that created @p ref, if it was recorded.
	[[nodiscard]] const TraceOperation* definitionOf(ValueRef ref) const {
		return ref < definitions.size() ? definitions[ref] : nullptr;
	}

	/// Records an assignment to the existing value @p ref, and takes back every decision that depends on it.
	void assign(ValueRef ref);

	/// Evaluates @p ref if it is a constant so far, appending every value it was computed from to @p support.
	[[nodiscard]] std::optional<ConstantValue> evaluate(ValueRef ref, std::vector<ValueRef>& support) const;

	/// Records that @p branch was decided to go @p direction because of the values in @p support.
	void decide(const TraceOperation* branch, bool direction, const Snapshot& tag, SymbolicExecutionContext& explorer,
	            const std::vector<ValueRef>& support);

	/// Makes the decisions of @p explorer final: its scope is done and cannot explore another direction.
	void seal(const SymbolicExecutionContext& explorer);

	[[nodiscard]] const std::vector<Decision>& getDecisions() const {
		return decisions;
	}

private:
	/// Indexed by ValueRef.
	std::vector<const TraceOperation*> definitions;
	std::vector<uint8_t> assigned;
	std::vector<Decision> decisions;
	/// The decisions that depend on a value, by value.
	std::unordered_map<ValueRef, std::vector<uint32_t>> dependents;
};

} // namespace nautilus::tracing
