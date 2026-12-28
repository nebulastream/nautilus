#pragma once

#include "nautilus/nir/Module.hpp"
#include <cstdint>

/// The conversion from pre-SSA to SSA-level NIR (docs/plans/nautilus-0.4/03-conversion-and-passes.md §3).
namespace nautilus::conversion {

/// What a conversion produced, per module.
struct ConversionStatistics {
	uint32_t functions = 0;
	uint32_t blocks = 0;
	uint32_t landingPads = 0;
	/// Block parameters (phis) that survived trivial-phi removal.
	uint32_t phis = 0;
	/// Trivial phis folded away.
	uint32_t removedPhis = 0;
	uint32_t instructions = 0;
	/// Reducible loops and irreducible regions found.
	uint32_t loops = 0;
	uint32_t irreducibleRegions = 0;
	/// Loops that the trace gave several entries or back edges and that got one header and one back edge.
	uint32_t mergedLoopHeaders = 0;
	/// Instructions replaced by a constant or one of their operands on emission, and `div`/`rem` whose check was
	/// dropped.
	uint32_t folded = 0;
	uint32_t uncheckedDivisions = 0;
	/// Of those, the ones a range proof cleared (the divisor is not 0, and not -1 or the dividend not the minimum),
	/// and the divisions that always throw (a constant 0 divisor, or the minimum divided by -1), which no longer
	/// depend on their dividend, except in a module that takes the address of a function (it may be device code).
	uint32_t provenDivisions = 0;
	uint32_t throwingDivisions = 0;
	/// Blocks never emitted because no live edge entered them, and conditional branches that became jumps.
	uint32_t deadBlocks = 0;
	uint32_t foldedBranches = 0;
	/// Branches that only set a bool to their condition or its negation, replaced by that value.
	uint32_t boolDiamonds = 0;
	/// Instructions replaced by an equal value that a block that dominates them computed, and loads replaced by a value
	/// loaded or stored before.
	uint32_t cse = 0;
	/// Operations with a constant that took over the constant of the operation before: `(x + 1) + 2` is `x + 3`.
	uint32_t combinedConstants = 0;
	/// Blocks appended to the only block that enters them.
	uint32_t mergedBlocks = 0;
	/// Reads at a loop header of a variable the loop never assigns, answered from the entry block without a phi.
	uint32_t invariantHeaderReads = 0;
	/// Sweeps over the emitted instructions that fold what trivial phis left foldable, and the instructions they
	/// folded.
	uint32_t refoldSweeps = 0;
	uint32_t refoldedInsts = 0;
	/// Instructions and block parameters the dead-value sweep removed.
	uint32_t deadValues = 0;
	/// The attribute pre-pass: internal functions it derived attributes for, those in a cycle of the call graph, and
	/// the number that kept `noUnwind` and `willReturn`.
	uint32_t inferredFunctions = 0;
	uint32_t cyclicFunctions = 0;
	uint32_t inferredNoUnwind = 0;
	uint32_t inferredWillReturn = 0;
	/// Internal functions whose attributes a declaration gave, so that nothing was derived for them.
	uint32_t declaredFunctions = 0;
	/// Calls that lost their unwind entry because the callee cannot throw.
	uint32_t droppedUnwinds = 0;
	/// The exception handling of the call sites (06 §3.2, §6), counted as the instructions are emitted: `call` and
	/// `call.indirect` instructions that stayed, those that may unwind, those with a landing pad, the ones a backend
	/// without unwind tables makes through a capture thunk (external callees, intrinsics, indirect calls), the ones
	/// MLIR makes through the frame thunk of an import, and the checked divisions. What the
	/// trace recorded (what 0.3 emitted) is the count plus the unwind entries that the conversion dropped.
	uint32_t callSites = 0;
	uint32_t mayUnwindCallSites = 0;
	uint32_t cleanupCallSites = 0;
	uint32_t captureThunks = 0;
	uint32_t mlirThunks = 0;
	uint32_t checkedDivisions = 0;
	/// The capture thunks of the calls whose unwind entry was dropped; the recorded count of thunks is `captureThunks`
	/// plus this.
	uint32_t droppedCaptureThunks = 0;
};

struct ConversionOptions {
	/// Fold and simplify on emission, fold constant branches, drop dead blocks and values. Off, the conversion only
	/// builds SSA (the tests compare the two).
	bool optimize = true;
	/// Derive the attributes of the internal functions before converting (the attribute pre-pass); off, the callee
	/// records keep what the trace recorded.
	bool inferAttributes = true;
	/// Count the exception handling of the emitted call sites (`ConversionStatistics::callSites` and the others of its
	/// group). Off by default: the default compile does not pay for what only a report reads.
	bool countExceptionHandling = false;
	/// Believe the traits of the extension operations. Off, every one of them is kept where it was recorded: a
	/// difference between the two shows an operation that is registered with a trait it does not have (04 §6).
	bool useExtensionTraits = true;
};

/// Converts every function of a pre-SSA module to SSA. The result shares the module-level tables (constants, callees,
/// pointers, bindings, names, data) with the input and has its own `insts`, `blocks`, `extra`, `allocas` and
/// `functions`. Throws std::runtime_error for a function that is not a valid pre-SSA function (verify first).
nir::Module convert(const nir::Module& preSSA, const ConversionOptions& options = {},
                    ConversionStatistics* statistics = nullptr);
/// The same for an input that nobody needs afterwards: the result takes its module-level tables instead of copying
/// them.
nir::Module convert(nir::Module&& preSSA, const ConversionOptions& options = {},
                    ConversionStatistics* statistics = nullptr);

} // namespace nautilus::conversion
