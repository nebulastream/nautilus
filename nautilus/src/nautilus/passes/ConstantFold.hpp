#pragma once

#include "nautilus/passes/MutableFunction.hpp"
#include <cstdint>

namespace nautilus::passes {

/// What a fold did to a function.
struct FoldReport {
	uint64_t values = 0;         ///< instructions replaced by a constant or by one of their operands
	uint64_t branches = 0;       ///< conditional branches whose condition is known
	uint64_t blockArguments = 0; ///< block arguments that every remaining edge passes the same value for
	/// How much the fold decided: the branches and the `select`s it took one side of. It is what tells a constant that
	/// steers a function from one that is only data (`decisiveConstraints`).
	uint64_t decisions = 0;

	[[nodiscard]] bool changed() const {
		return values + branches + blockArguments != 0;
	}
	FoldReport& operator+=(const FoldReport& other) {
		values += other.values;
		branches += other.branches;
		blockArguments += other.blockArguments;
		decisions += other.decisions;
		return *this;
	}
};

/// Folds what the integer constants of @p fn decide (docs/plans/nautilus-0.4/20-function-tiering.md §5.3): an integer
/// or bool operation on constants becomes its result (`and` and `or` also with one constant operand), a `select` and a
/// `condbr` on a constant condition their one
/// side, the blocks that nothing reaches any more go, a block argument that has one value left becomes that value,
/// and a block that only its predecessor jumps to joins it. What nothing uses afterwards goes too, if it is pure.
///
/// It is what makes a function whose parameters were bound to constants (`sliceFunction`) cheaper on a backend that
/// does not optimize; it is not a pass of the manager and knows nothing but constants. Divisions, floats and
/// extension operations are left alone. @p out has the tables of the module and gets the new constants. Linear in the
/// function per round, and at most eight rounds: a round only follows one that folded a branch.
FoldReport foldConstants(MutableFunction& fn, nir::Module& out);

} // namespace nautilus::passes
