#pragma once

namespace llvm {
class Module;
class PassInstrumentationCallbacks;
} // namespace llvm

namespace nautilus::compiler::mlir {

/// Keeps LLVM's IPSCCP and SCCP linear in the size of a loop, for the passes that run on @p module with @p callbacks.
///
/// The solver of both follows the range of a loop counter for a few iterations (0, [0,2), [0,3)) before it gives up on
/// it. In each of them every user of the counter changes on its own, and after each one the solver first visits all that
/// depends on it. For `sum += f1(i); sum += f2(i); ...` that is the rest of the chain of sums, once per term: a loop of
/// 1000 terms spent 90% of the optimizer in IPSCCP, and twice the terms took four times as long.
///
/// The solver ends at "any value" for such a counter. So the start value of the counters of large loops is hidden from
/// it by an opaque call while the pass runs, and the solver starts there. It still finds the constants that do not
/// depend on a counter and those that cross calls, and specializes functions.
void hideLoopCountersFromSCCP(llvm::Module& module, llvm::PassInstrumentationCallbacks& callbacks);

} // namespace nautilus::compiler::mlir
