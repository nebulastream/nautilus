#pragma once

#include "nautilus/passes/Pass.hpp"
#include "vector/VectorTarget.hpp"
#include <memory>

namespace nautilus::simd {

struct VectorizeConfig {
	VectorTarget target;
	/// Every loop is a candidate (`simd.vectorize`). Without it only the loops whose author asked for vector code are
	/// (`loop(vectorize)`, 13 §4.3.1).
	bool everyLoop = true;
	/// The promise of the caller that no two accesses of a loop that are written differently touch the same bytes
	/// (`simd.vectorize.noOverlap`): no overlap checks.
	bool noOverlap = false;
	/// Vectorize loops that update memory at computed addresses, the groups of an aggregation
	/// (`simd.vectorize.groupUpdates`). Needs `noOverlap`.
	bool groupUpdates = false;
};

/// Puts a loop over vectors of rows in front of the counted loops over columns that profit from it
/// (`simd.vectorize`): filters, appends, sums, lookups. The original loop stays and does the rows that are left, or all
/// of them when the memory ranges overlap. Runs once, on the module of one backend and CPU.
///
/// The attributes of a loop (13 §4.3.1) decide for that loop: `novectorize` leaves it alone, `vectorize` makes it a
/// candidate without `everyLoop`, and `nooverlap` is `noOverlap` for it. A loop that got its vector loop keeps the
/// promise and loses the hints, which were about the loop as it was written.
std::unique_ptr<passes::Pass> makeVectorizePass(VectorizeConfig config);

/// Expands the vector operations that `target` does not lower to scalar instructions. Changes nothing in a module
/// without vectors.
std::unique_ptr<passes::Pass> makeLegalizeVectorsPass(VectorTarget target);

} // namespace nautilus::simd
