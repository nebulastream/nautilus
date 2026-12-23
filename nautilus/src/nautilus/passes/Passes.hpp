#pragma once

#include "nautilus/passes/Pass.hpp"
#include "nautilus/passes/VectorTarget.hpp"

namespace nautilus::passes {

/// Moves loop-invariant instructions that have no effect, cannot throw and read no memory into the preheader of their
/// loop (`ir.enableLICM`). Loads, stores and calls with effects stay.
std::unique_ptr<Pass> makeLicmPass();

/// Replaces `base + iv * stride` in a counted loop with a pointer the back edge advances
/// (`ir.enableStrengthReduction`).
std::unique_ptr<Pass> makeStrengthReductionPass();

struct InlineConfig {
	/// The largest callee, in instructions, that is inlined (`ir.inline.maxInsts`).
	uint32_t maxInsts = 64;
	/// A caller does not grow beyond this many instructions by inlining.
	uint32_t maxCallerInsts = 4096;
	/// Inline the body of an imported callee whose exporter is known (13 §4.4.3).
	bool crossModule = true;
};

/// Replaces calls of internal callees (and, across modules, of imported ones) by their bodies (`ir.inline`), callees
/// first, and removes the internal functions nothing refers to afterwards.
std::unique_ptr<Pass> makeInlinePass(InlineConfig config);

struct VectorizeConfig {
	VectorTarget target;
	/// The promise of the caller that no two accesses of a loop that are written differently touch the same bytes
	/// (`ir.vectorize.noOverlap`): no overlap checks.
	bool noOverlap = false;
	/// Vectorize loops that update memory at computed addresses, the groups of an aggregation
	/// (`ir.vectorize.groupUpdates`). Needs `noOverlap`.
	bool groupUpdates = false;
};

/// Puts a loop over vectors of rows in front of the counted loops over columns that profit from it
/// (`ir.vectorize`): filters, appends, sums, lookups. The original loop stays and does the rows that are left, or all
/// of them when the memory ranges overlap. Runs once, on the module of one backend and CPU.
std::unique_ptr<Pass> makeVectorizePass(VectorizeConfig config);

/// Expands the vector operations that `target` does not lower to scalar instructions. Changes nothing in a module
/// without vectors.
std::unique_ptr<Pass> makeLegalizeVectorsPass(VectorTarget target);

/// The options of the optional passes of `options`: which core passes are enabled.
struct OptionalPasses {
	bool inlining = false;
	bool licm = false;
	bool strengthReduction = false;
	bool vectorize = false;
	InlineConfig inlineConfig;
	size_t maxIterations = 2;

	[[nodiscard]] bool any() const {
		return inlining || licm || strengthReduction || vectorize;
	}
};
OptionalPasses optionalPassesOf(const engine::Options& options);

/// Adds the enabled core optional passes to `manager`: inlining, vectorization for `backend`, then LICM and strength
/// reduction. The vectorizer runs once, before strength reduction turns its addresses into pointers that advance.
void addOptionalPasses(PassManager& manager, const OptionalPasses& which, std::string_view backend,
                       const engine::Options& options);

} // namespace nautilus::passes
