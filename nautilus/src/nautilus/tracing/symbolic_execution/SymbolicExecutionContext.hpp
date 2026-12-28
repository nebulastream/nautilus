#pragma once

#include "SymbolicExecutionPath.hpp"
#include "nautilus/tracing/ExecutionTrace.hpp"
#include "nautilus/tracing/tag/Tag.hpp"
#include <list>
#include <unordered_map>

namespace nautilus::tracing {
class TraceContext;

/**
 * @brief Result of recording or following a branch during symbolic execution.
 * shouldTerminate signals that the current path reached an already fully explored branch,
 * after which the trace context enters passive mode.
 */
struct RecordResult {
	bool branchDirection;
	bool shouldTerminate;
};

/**
 * @brief The symbolic execution context supports the symbolic execution of functions.
 * In general it executes a function with dummy parameters and explores all possible execution paths.
 */
class SymbolicExecutionContext {
public:
	/**
	 * @brief Creates an exploration context sized for @p expectedTags branch tags.
	 *
	 * A whole function typically has many branches; the body of a single region
	 * (docs/region.md) has a handful, and one is constructed per region scope, so
	 * the default bucket count would be allocated once per region.
	 */
	explicit SymbolicExecutionContext(size_t expectedTags = 128);

	/**
	 * @brief Returns this context to its initial state, retaining the tag map's
	 * bucket allocation so a pooled scope does not pay for it again.
	 */
	void reset();

	// The number of iterations we want to spend maximally to explore executions.
	static const uint64_t MAX_ITERATIONS = 100000;

	enum class MODE : uint8_t { FOLLOW, RECORD };

	/**
	 * @brief Check if we should continue the symbolic execution or if we evaluated all possible execution passes.
	 * @return false if all execution passes through a function have been evaluated.
	 */
	bool shouldContinue();

	/**
	 * @brief Initializes the next iteration of the symbolic execution.
	 */
	void next();

	/**
	 * @brief Returns the number of iterations of symbolic execution.
	 * @return uint64_t
	 */
	uint64_t getIterations() const;

	MODE getCurrentMode() const;

	/**
	 * @brief Records a new cmp operation.
	 * @param tag The snapshot tag for this branch
	 * @return RecordResult with branch direction and termination signal
	 */
	RecordResult record(const Snapshot& tag);

	/**
	 * @brief Follows the next branch decision of the current execution path.
	 * @return RecordResult with branch direction and termination signal
	 */
	RecordResult follow();

	/**
	 * @brief Records a new cmp operation whose direction a constant condition selects (see ConstantBranches).
	 * Only @p direction is explored; the path to the other one is kept back until takeBack().
	 * @param tag The snapshot tag for this branch
	 * @param direction The direction to take
	 * @return RecordResult with @p direction as the branch direction
	 */
	RecordResult decide(const Snapshot& tag, bool direction);

	/**
	 * @brief Takes the decision recorded for @p tag back: the direction that was not explored is queued like that of
	 * any other branch.
	 */
	void takeBack(const Snapshot& tag);

private:
	friend TraceContext;
	/**
	 * @brief Symbolic execution mode.
	 * That identifies if, we follow a previously recorded execution or if we record a new one.
	 */

	/**
	 * @brief Tag state
	 * This indicates if we visited a specific tag one or two times.
	 * If we already visited it two times, we can skip any further executions at this point.
	 */
	enum class TagState : int8_t {
		FirstVisit,
		SecondVisit,
		/// Like FirstVisit, for a branch that took the false direction first: the visit that completes it takes
		/// the true one.
		FirstVisitFalse,
		/// Decided from a constant: one direction was taken and the other one is not queued.
		Decided
	};
	std::unordered_map<Snapshot, TagState> tagMap;
	/// The paths to the decided branches, which takeBack() queues.
	std::unordered_map<Snapshot, SymbolicExecutionPath> decidedPaths;
	std::list<SymbolicExecutionPath> inflightExecutionPaths;
	MODE currentMode = MODE::RECORD;
	SymbolicExecutionPath currentExecutionPath = SymbolicExecutionPath();
	uint64_t currentOperation = 0;
	uint64_t iterations = 0;
};

} // namespace nautilus::tracing
