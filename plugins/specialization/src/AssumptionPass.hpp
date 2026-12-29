#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/options.hpp"
#include "nautilus/passes/FunctionSlice.hpp"
#include <cstdint>
#include <optional>
#include <span>

namespace nautilus::specialization {

/// What the pass did, for the statistics of the compile (`specialization.*`) and the tests.
struct AssumptionReport {
	uint64_t assumptions = 0;     ///< assume calls removed
	uint64_t foldedValues = 0;    ///< instructions replaced by a constant or another value
	uint64_t foldedBranches = 0;  ///< conditional branches with a known direction
	uint64_t uncheckedDivs = 0;   ///< `div`/`rem` that no longer test the divisor
	uint64_t reducedDivs = 0;     ///< `div`/`rem` turned into a shift, a mask or their unsigned form
	uint64_t foldingRejected = 0; ///< functions with too many instructions to analyse (only stripped)
};

/// Consumes the `nautilus_assume_*` calls of an SSA module for a backend that has no optimizer of its own: each
/// assumption becomes facts about values (constants, signed and unsigned ranges, trailing zeros, relations) that hold
/// in the code its call dominates; the facts fold values and branches and drop the divisor checks they decide; then
/// the calls go, together with the computation of their conditions. With the option `specialization.foldAssumptions`
/// off the calls only go. Specialized code (`profile.hpp`) is folded the same way: its guards are branches that say
/// what the fast path may rely on. Nothing if the module has neither, or nothing changed.
std::optional<nir::Module> consumeAssumptions(const nir::Module& in, const engine::Options& options,
                                              AssumptionReport& report);

/// Folds what signed ranges of the parameters of @p root decide, with the facts of `consumeAssumptions`: what the
/// engine asks for a specialized variant of a hot function (`passes::RangeFolder`,
/// docs/plans/nautilus-0.4/20-function-tiering.md §5.4). The caller checks the ranges before it runs the code.
passes::FoldReport foldParameterRanges(passes::MutableFunction& root, nir::Module& out,
                                       std::span<const passes::ParameterConstraint> ranges);

/// Registers `consumeAssumptions` as the required `BeforeLowering` pass `specialization.assume`, once. Both the hints
/// and the profiles call it from a static initializer: a program that links the static library may use only one of
/// them. It also makes `foldParameterRanges` the range fold of the engine.
void registerAssumptionPass();

} // namespace nautilus::specialization
