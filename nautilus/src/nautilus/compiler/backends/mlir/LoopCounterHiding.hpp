#pragma once

namespace llvm {
class Module;
class PassInstrumentationCallbacks;
} // namespace llvm

namespace nautilus::compiler::mlir {

/// Keeps LLVM's IPSCCP and SCCP from being quadratic in the size of a loop, for the passes that run on @p module with
/// @p callbacks.
///
/// The solver of both follows the range of a loop counter for a few iterations (0, [0,2), [0,3)) before it gives up on
/// it. In each of them every user of the counter changes on its own, and after each one the solver first visits all
/// that depends on it. For `sum += f1(i); sum += f2(i); ...` that is the rest of the chain of sums, once per term: a
/// loop of 1000 terms spent 90% of the optimizer in IPSCCP, and twice the terms took four times as long.
///
/// The solver ends at "any value" for such a counter. So an opaque call hides the step of the counters of large loops
/// from it while the pass runs, and the solver goes from the start value to there at once. It still finds loops that
/// never run or never repeat, constants that do not depend on a counter and those that cross calls, and specializes
/// functions.
///
/// Terms that are bounded for any counter (`sum += i % 100`) remain quadratic: the solver follows the range of their
/// sum once. Hiding the start value too would avoid that, but then the solver no longer finds loops that never run.
void hideLoopCountersFromSCCP(llvm::Module& module, llvm::PassInstrumentationCallbacks& callbacks);

} // namespace nautilus::compiler::mlir
