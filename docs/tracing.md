# Tracing in Nautilus

<!-- examples: given engine::Options& options, val<int32_t> x, val<int32_t> threshold, val<int32_t> sum, val<int32_t> count, val<const int32_t*> data -->

## Overview

Nautilus uses a tracing-based approach to JIT compilation. Instead of parsing source code or analyzing an abstract syntax tree, Nautilus executes user functions once with special `val<T>` wrapper types that record every operation performed during that execution. The resulting execution trace -- a complete record of all arithmetic, comparison, memory, and control-flow operations -- is then converted to an intermediate representation (IR), simplified on the way, and compiled to native machine code.

This approach has a key advantage: users write ordinary C++ functions. There is no separate language, no special syntax, and no external compiler toolchain to invoke at build time. The same function can run interpreted (for debugging) or compiled (for performance), with no changes to the source code.

## How Tracing Works

Tracing proceeds through the following steps:

1. **The user writes a function using `val<T>` types.** Instead of `int64_t x`, the function parameter is `val<int64_t> x`. The `val<T>` template wraps the underlying value and overloads all relevant operators.

2. **The user registers the function with the engine.** When `engine.registerFunction()` is called, Nautilus prepares to trace the function by creating symbolic arguments -- `val<T>` instances that carry tracing state rather than meaningful runtime values.

3. **Nautilus executes the function once with symbolic arguments.** Each `val<T>` operation (addition, comparison, memory load, etc.) records itself in the trace of the function. The function runs to completion, producing a linear sequence of recorded operations.

4. **Control flow is traced by exploring all branches.** When a `val<bool>` is converted to `bool` inside an `if` statement, the tracer records the branch and uses symbolic execution to explore both the true and false paths. Loops are detected by identifying repeated states (snapshot hashes) in the trace.

5. **The complete trace represents the full behavior of the function.** After tracing finishes, the execution trace contains every operation, every branch, and every loop that the function can perform. This trace is the input to the compilation pipeline.

## The Compilation Pipeline

The trace passes through several transformation stages before becoming executable code:

```
User Function (C++ with val<T>)
    |
Tracing (runs the function once per unexplored path, records all operations)
    |
Trace (recorded operations, grouped into blocks: pre-SSA NIR)
    |
Conversion (control flow graph in SSA form: SSA NIR)
    |-- Constant folding and algebraic simplification
    |-- Constant branches, empty blocks
    \-- Unused values and block arguments
    |
Optional Passes (loop-invariant code motion, strength reduction, inlining, ...)
    |
Backend Code Generation
    |-- MLIR -> LLVM -> Native Code
    |-- C++ Source Code
    |-- Machine code from AsmJit
    \-- Bytecode, interpreted or stitched
    |
Executable Function
```

**Tracing** executes the user function with symbolic `val<T>` arguments and captures every operation.

**The conversion** builds a control flow graph (CFG) in Static Single Assignment form from the trace: every value is defined exactly once, and where control flow merges different values of a variable, the merge block takes them as block arguments (the IR's phis). It simplifies while it emits: operations on known constants are computed, branches on constants disappear with the code they skip, and operations whose results nobody uses are not emitted.

**Optional passes** transform the SSA form further if an option asks for them or a plugin needs them ([options.md](options.md), `ir.*`). By default none runs, so that a compile stays fast; the tiered compiler can run them for the second tier.

**Backend Code Generation** converts the IR into executable form. The `mlir` backend lowers it through MLIR dialects to LLVM IR, then compiles to optimized machine code. `asmjit` emits machine code directly, which takes microseconds. `tbc` produces bytecode for an interpreter, or stitches machine code from prebuilt pieces. The `cpp` backend emits C++ source code, which is useful for debugging.

## Dual-Mode Execution

Every `val<T>` type supports two modes of operation, controlled by the `engine.compilation` option:

**Tracing mode** (default, when compilation is enabled): The first time a registered function is called, Nautilus traces it, compiles the trace, and caches the resulting executable. All subsequent calls execute the compiled native code directly, with no tracing overhead.

**Direct mode** (when compilation is disabled): `val<T>` acts as a thin wrapper around the raw value. No tracing occurs, and the function executes as ordinary C++ code. This mode is useful for debugging, since you can set breakpoints, step through the function, and inspect values normally.

<!-- example-context
val<int32_t> myFunc(val<int32_t> x);
-->

```cpp
// Tracing mode (default):
// 1. First call: function is traced, compiled, and cached
// 2. Subsequent calls: execute compiled native code
engine::NautilusEngine engine;
auto f = engine.registerFunction(myFunc);
f(42);  // Traces, compiles, then executes
f(99);  // Executes compiled code directly

// Direct mode:
engine::Options options;
options.setOption("engine.compilation", false);
engine::NautilusEngine directEngine(options);
auto g = directEngine.registerFunction(myFunc);
g(42);  // Executes myFunc directly as C++ -- no tracing, no compilation
```

## The val&lt;T&gt; Object in Tracing Context

A `val<T>` object stores two pieces of information:

- **`value`** (type `T`): the actual runtime value. This field is always present, in both tracing and direct mode. It ensures that the function produces a correct result even during the tracing execution.

- **`state`** (type `tracing::StaticValueRefHolder`): a reference into the execution trace, 4 bytes; the type of the value is that of the `val<T>`. This field is only present when the `ENABLE_TRACING` preprocessor macro is defined. It identifies this value's position in the trace graph.

When an operation like `x + y` is performed on two `val<T>` objects, two things happen simultaneously:

1. The runtime values are added, producing the correct numeric result.
2. The tracer records an ADD operation that references the trace states of `x` and `y`, producing a new trace state for the result.

This dual tracking means the function always computes the right answer (through the `value` fields), while the tracer builds a complete record of the computation (through the `state` fields). After tracing completes, the runtime values are discarded -- only the trace matters for compilation.

## static_val&lt;T&gt; in Tracing

`static_val<T>` is a special type for loop induction variables that should be unrolled at trace time rather than compiled as runtime loops. It contrasts with `val<T>` in a fundamental way:

- **`val<T>`** creates trace entries for its operations. A loop controlled by `val<T>` produces a loop in the compiled code.
- **`static_val<T>`** does NOT create trace entries for its own value. Instead, it modifies the trace snapshot hash -- the fingerprint the tracer uses to detect repeated states. Each iteration produces a distinct hash, so the tracer never detects a cycle and never identifies a loop. The result is that the loop body is unrolled into straight-line code in the IR.

The mechanism works through the constructor and destructor of `static_val<T>`. The constructor calls `tracing::pushStaticVal()`, which registers the variable's memory address on a tracing stack. The destructor calls `tracing::popStaticVal()`. While a `static_val` is on the stack, its current value is included in every snapshot hash computation, making each iteration appear as a unique program state.

```cpp
// Loop with val<T> -- compiles to a loop in the generated code:
val<int32_t> sum = 0;
for (val<int32_t> i = 0; i < count; i = i + 1) {
    sum = sum + data[i];
}

// Loop with static_val<T> -- fully unrolled at trace time:
sum = 0;
for (static_val<int32_t> i = 0; i < 4; i++) {
    sum = sum + data[i];  // Produces 4 separate add operations in the IR
}
```

The iteration count of a `static_val` loop must be determinable at trace time, since the tracer must be able to execute every iteration during the single tracing pass.

Nautilus also provides `static_iterable` and `static_enumerable` wrappers for unrolling range-based for loops over containers:

```cpp
int32_t coefficients[] = {1, 2, 3, 4};

// Fully unrolled -- each iteration becomes straight-line code:
for (auto& coeff : static_iterable(coefficients)) {
    sum = sum + val<int32_t>(coeff);
}
```

## Branch Probability Hints

`val<bool>` supports probability hints that inform the compiler about expected branch behavior. When a `val<bool>` is converted to `bool` for use in a conditional, the probability is passed to the tracer via `traceBool()`, and the backend can use it for branch prediction optimization in the generated code.

```cpp
val<bool> condition = (x > threshold);
condition.setIsTrueProbability(0.95);  // Tell compiler: 95% likely true
if (condition) {
    // Hot path -- compiler optimizes layout for this case
} else {
    // Cold path
}
```

The probability is a `double` in the range [0.0, 1.0], where 0.5 (the default) indicates no prediction. Values closer to 1.0 tell the compiler the true branch is more likely; values closer to 0.0 indicate the false branch is more likely.

| Probability | Meaning |
|-------------|---------|
| 0.0 - 0.2 | Very unlikely to be true (error paths, exceptional cases) |
| 0.2 - 0.4 | Unlikely to be true |
| 0.4 - 0.6 | Unknown / no hint (default is 0.5) |
| 0.6 - 0.8 | Likely to be true |
| 0.8 - 1.0 | Very likely to be true (normal execution paths) |

Setting accurate probabilities can improve generated code quality by reducing branch misprediction penalties and enabling better instruction cache utilization. Inaccurate probabilities may produce suboptimal branch ordering.

## Debugging the Trace

Nautilus provides extensive dump options for inspecting intermediate results at each stage of the compilation pipeline. These are set through `engine::Options` before creating the engine.

### Enabling Dump Output

```cpp
engine::Options options;

// Output destination:
options.setOption("dump.console", true);  // Print to console (default: false)
options.setOption("dump.file", true);     // Write to temp folder (default: true)

// Individual compilation stages:
options.setOption("dump.after_nir_tracing", true);      // The trace
options.setOption("dump.after_nir_conversion", true);   // The IR: its SSA form (control flow graph)
options.setOption("dump.after_mlir_generation", true);  // MLIR output (MLIR backend only)
options.setOption("dump.after_llvm_generation", true);  // LLVM IR output (MLIR backend only)
options.setOption("dump.after_cpp_generation", true);   // Generated C++ (C++ backend only)
options.setOption("dump.after_tbc_generation", true);   // Generated bytecode (tbc backend only)

// Or dump everything at once:
options.setOption("dump.all", true);
```

### Graph Visualization

Nautilus can generate visual representations of the IR as either Graphviz or Mermaid diagrams:

```cpp
options.setOption("dump.graph", true);
options.setOption("dump.graph.type", "mermaid");   // Or "graphviz" (default)
options.setOption("dump.graph.full", true);         // Include data flow edges (default: false)
```

When `dump.graph.full` is false, only the control-flow graph is shown (block-to-block edges). When true, the graph includes all IR nodes and their data dependencies within each block.

See [graphs.md](graphs.md) for visualization examples.

## Re-runs, Paused Passes and Diagnostics

The tracer runs a scope (the function, a `region()` body) until both sides of every native branch are recorded. (A function
with [explicit control flow](control-flow.md#explicit-control-flow) has no such branches and is run once.) The first pass takes the true side of each branch. A later pass replays the path to a branch whose
false side is missing, and records that side until it reaches an operation that is already recorded (a control-flow
merge). There the call stack, the static values and the live `val`s are those of the recording, so the pass follows the
recording from there to the next branch with a missing side, and records that as well. A chain of N branches takes two
passes, and a loop ends in the pass that ran its body.

A `&&` or `||` of two `val`s is no branch in this sense. Both of its operands are recorded by the pass that reaches it.
With the option `tracing.shortCircuit`, where the compiled code has to skip the right one, the tracer puts it under a
branch that no pass has to decide
(`tracing.shortCircuits` counts them, [val-type.md](val-type.md#short-circuit-evaluation)).

A pass is finished at a merge with no missing side left, or when it leaves the function: a chain of
`if (x == i) return ...` still takes a pass per branch, because each one ends in its `return`. After a last merge the C++
body still runs to its end on a *paused* path. The branches of a paused path go the way that the recording takes to the
end, which leads the C++ code out of its loops: `while (true) { if (c) break; }` ends only if the tracer answers `true`.
A loop that no traced branch ends is left by a private exception. `engine.logStatistics=true` shows what that costs:
`tracing.iterations`, `tracing.replayedOperations` (operations a re-run stepped over), `tracing.pausedOperations`
(operations the paused tails ran), `tracing.rerun.{follow,record,paused}.ms`, `tracing.rerun.share` (the part of the pass time that went into re-runs)
and `tracing.copies.{construct,assign,explicit}`.

* What the arms of a branch do to host state has to be tracked (`static_val`) or not matter behind the branch. A pass
  that goes on after a merge brings the state of another arm along. If it then leaves the recording, the compilation
  fails: at an operation with other operands with `NAUT-T006`, and at another operation, another constant, a branch, a
  `region()` or the end of the function with `NAUT-T007`. This does not find everything: state that decides what a branch
  records for the first time after a merge, or that an explicit construct or a `region()` changes, goes unnoticed.
  `tracing.checkPaths=true` finds that too: it runs the function again on whole paths through the finished trace and
  compares every step. Switch it on in the tests of traced code. The check `nautilus-untraced-state-in-traced-branch` of
  the [lint plugin](../plugins/lint/README.md) finds most of it while compiling. `checkPaths` takes a few times as long as tracing for a small
  function and up to several hundred times for one with hundreds of branches, about a second at most.
  `tracing.continueAfterMerge=false` ends every pass at its first merge.
* While a pass is paused, a `val<T>` operation does one flag check and no bookkeeping.
* `tracing.unwindPausedPasses=true` ends a finished pass at once with a private exception that its scope catches, so
  `tracing.pausedOperations` is about 0. User code that swallows it with `catch (...)` is detected
  (`tracing.unwindFallbacks`); a `noexcept` function or a destructor between the traced code and its scope would terminate
  the process, which is why the option is off by default. The tail it skips is C++ code too: a body that keeps host-side
  bookkeeping (a stack that is pushed before an operation and popped after it) is left in the state of the first
  skipped statement, so the option is only for traced code that is free of such state.
* A `region()` in a re-run is found by the block the recorded path enters, without a snapshot of its call site.
* Many re-runs of one scope are the cost to attack: wrap the independent branches in `region()`, or write the function with
  the explicit constructs of [control-flow.md](control-flow.md#explicit-control-flow), which is then run once.

## Compiler Flags

The tracer identifies an operation by its call stack and the `static_val`s. Without flags, an optimizing compiler turns
the same call on both sides of a branch into one, whose arguments differ:

```cpp
void addUpTo(val<int>& x, int n) {
    for (val<int> i = 0; i < n; i = i + 1) {
        x = x + i;
    }
}
void f(val<int>& c, val<int>& x) {
    if (c > 0) {
        addUpTo(x, 2);
    } else {
        addUpTo(x, 5);   // one call for both: the trace had `n = 2` on both paths
    }
}
```

The operations of both calls then have the same call stack, and the trace that of the first path only. The CMake target
`nautilus::nautilus` therefore gives these flags to what links it. Code that is built in another way needs them too:

| Compiler | Flags |
|---|---|
| all | `-fno-omit-frame-pointer -fno-optimize-sibling-calls` |
| GCC | `-fno-crossjumping` |
| Clang | `-mllvm -enable-tail-merge=false -mllvm -simplifycfg-sink-common=false` |

With link-time optimization (`-flto`), the linker generates the code and does not see the flags of the compiler. With
Clang and LLD, give it the two options, too, next to the flags above:

```text
-Wl,-mllvm,-enable-tail-merge=false -Wl,-mllvm,-simplifycfg-sink-common=false
```

With another linker or GCC, do not use it for traced code. A C++ argument that is kept in a `static_val` in the called function (`static_val<int> bound = n;`) is safe
with any flags.

## Limitations and Considerations

**Functions must be deterministic with respect to control flow.** The tracer executes the function exactly once with symbolic arguments. All branches must be reachable through this symbolic execution. If a branch depends on external state (e.g., the current time), the tracer will only see the path taken during the tracing run.

**Side effects occur during tracing.** Any side effects in the traced function -- printing to the console, writing to files, modifying global state -- will happen during the tracing execution. For external function calls that should happen at runtime (not trace time), use `invoke()` to register them as opaque runtime calls in the trace.

**`val<T>` values should not escape the traced function scope.** The tracing state references are valid only within the tracing context. Storing a `val<T>` in a global variable or returning it outside the traced function leads to undefined behavior.

**Only overloaded operations are traced.** The tracing system relies on C++ operator overloading. Operations that `val<T>` does not overload (such as certain standard library functions) will not appear in the trace. Use the Nautilus standard library wrappers in `nautilus::std` or `invoke()` for operations that need to be captured.

**`static_val` loops must have deterministic iteration counts.** Since `static_val` causes full unrolling at trace time, the loop bound must be known when the function is traced. A `static_val` loop that depends on a `val<T>` for its termination condition cannot be unrolled and will cause incorrect tracing behavior.
