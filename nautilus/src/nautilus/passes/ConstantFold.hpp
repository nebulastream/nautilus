#pragma once

#include "nautilus/passes/MutableFunction.hpp"
#include <cstdint>

namespace nautilus::passes {

/// What `foldConstants` did to a function.
struct FoldReport {
	uint64_t values = 0;         ///< instructions replaced by a constant or by one of their operands
	uint64_t branches = 0;       ///< conditional branches whose condition is a constant
	uint64_t blockArguments = 0; ///< block arguments that every remaining edge passes the same value for

	[[nodiscard]] bool changed() const {
		return values + branches + blockArguments != 0;
	}
};

/// Folds what the integer constants of @p fn decide (docs/plans/nautilus-0.4/20-function-tiering.md §5.3): an integer
/// or bool operation on constants becomes its result, a `select` and a `condbr` on a constant condition their one
/// side, the blocks that nothing reaches any more go, a block argument that has one value left becomes that value,
/// and a block that only its predecessor jumps to joins it. What nothing uses afterwards goes too, if it is pure.
///
/// It is what makes a function whose parameters were bound to constants (`sliceFunction`) cheaper on a backend that
/// does not optimize; it is not a pass of the manager and knows nothing but constants. Divisions, floats and
/// extension operations are left alone. @p out has the tables of the module and gets the new constants. Linear in the
/// function per round, and at most eight rounds: a round only follows one that folded a branch.
FoldReport foldConstants(MutableFunction& fn, nir::Module& out);

} // namespace nautilus::passes
