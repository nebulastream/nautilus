# Tracing in Nautilus

<!-- examples: given engine::Options& options, val<int32_t> x, val<int32_t> threshold, val<int32_t> sum, val<int32_t> count, val<const int32_t*> data -->

## Overview

Nautilus uses a tracing-based approach to JIT compilation. Instead of parsing source code or analyzing an abstract syntax tree, Nautilus executes user functions once with special `val<T>` wrapper types that record every operation performed during that execution. The resulting execution trace -- a complete record of all arithmetic, comparison, memory, and control-flow operations -- is then converted to an intermediate representation (IR), optimized through several passes, and compiled to native machine code.

This approach has a key advantage: users write ordinary C++ functions. There is no separate language, no special syntax, and no external compiler toolchain to invoke at build time. The same function can run interpreted (for debugging) or compiled (for performance), with no changes to the source code.

## How Tracing Works

Tracing proceeds through the following steps:

1. **The user writes a function using `val<T>` types.** Instead of `int64_t x`, the function parameter is `val<int64_t> x`. The `val<T>` template wraps the underlying value and overloads all relevant operators.

2. **The user registers the function with the engine.** When `engine.registerFunction()` is called, Nautilus prepares to trace the function by creating symbolic arguments -- `val<T>` instances that carry tracing state rather than meaningful runtime values.

3. **Nautilus executes the function once with symbolic arguments.** Each `val<T>` operation (addition, comparison, memory load, etc.) records itself in a global execution trace managed by the `ExecutionContext`. The function runs to completion, producing a linear sequence of recorded operations.

4. **Control flow is traced by exploring all branches.** When a `val<bool>` is converted to `bool` inside an `if` statement, the tracer records the branch and uses symbolic execution to explore both the true and false paths. Loops are detected by identifying repeated states (snapshot hashes) in the trace.

5. **The complete trace represents the full behavior of the function.** After tracing finishes, the execution trace contains every operation, every branch, and every loop that the function can perform. This trace is the input to the compilation pipeline.

## The Compilation Pipeline

The trace passes through several transformation stages before becoming executable code:

```
User Function (C++ with val<T>)
    |
Tracing (symbolic execution, records all operations)
    |
Execution Trace (recorded operations, grouped into blocks)
    |
IR Generation (Control Flow Graph in SSA form)
    |
Optimization Phases
    |-- Constant Propagation
    |-- Dead Code Elimination
    |-- Loop Analysis
    \-- Control Flow Analysis
    |
Backend Code Generation
    |-- MLIR -> LLVM -> Native Code
    |-- C++ Source Code
    \-- Bytecode Interpreter
    |
Executable Function
```

**Tracing** executes the user function with symbolic `val<T>` arguments and captures every operation.

**IR Generation** builds a control flow graph (CFG) in Static Single Assignment form from the trace: every value is defined exactly once, and where control flow merges different values of a variable, the merge block takes them as block arguments (the IR's phis). The IR consists of basic blocks connected by branch and jump edges. Each block contains a sequence of IR operations (arithmetic, comparisons, loads, stores, function calls).

**Optimization Phases** transform the IR to produce more efficient code. Constant propagation evaluates operations on known constants at compile time. Dead code elimination removes operations whose results are never used. Loop analysis identifies loop structures and their properties. Control flow analysis simplifies branch structures and removes unreachable blocks.

**Backend Code Generation** converts the optimized IR into executable form. The MLIR backend (the primary backend) lowers the IR through MLIR dialects to LLVM IR, then compiles to native machine code. The C++ backend emits compilable C++ source code, which is useful for debugging. The bytecode backend produces bytecode for an interpreter, which has minimal dependencies and fast compilation.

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

- **`state`** (type `tracing::TypedValueRefHolder`): a reference into the execution trace. This field is only present when the `ENABLE_TRACING` preprocessor macro is defined. It identifies this value's position in the trace graph.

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
options.setOption("dump.after_tracing", true);         // Raw execution trace
options.setOption("dump.after_ir_creation", true);      // Nautilus IR (control flow graph)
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

The tracer runs a scope (the function, a `region()` body, an arm of an explicit construct) until both sides of every
branch are recorded. The first pass takes the true side of each branch. A later pass replays the path to a branch whose
false side is missing, and records that side until it reaches an operation that is already recorded (a control-flow
merge). There the call stack, the static values and the live `val`s are those of the recording, so the pass follows the
recording from there to the next branch with a missing side, and records that as well. A chain of N branches takes two
passes, and a loop ends in the pass that ran its body.

A pass is finished at a merge with no missing side left, or when it leaves the function: a chain of
`if (x == i) return ...` still takes a pass per branch, because each one ends in its `return`. After a last merge the C++
body still runs to its end on a *paused* path. `engine.logStatistics=true` shows what that costs: `tracing.iterations`,
`tracing.replayedOperations` (operations a re-run stepped over), `tracing.pausedOperations` (operations the paused tails
ran), `tracing.rerun.{follow,record,paused}.ms`, `tracing.rerun.share` (the part of the pass time that went into re-runs)
and `tracing.copies.{construct,assign,explicit}`.

* What the arms of a branch do to host state has to be tracked (`static_val`) or not matter behind the branch. A pass
  that goes on after a merge brings the state of another arm along. Before it records
  a missing side, the tracer compares the state with the one the branch was recorded in, and if they differ it ends the
  pass and replays the branch from the start. If it reaches a recorded operation with other operands, the compilation fails
  (`NAUT-T006`); other differences of host state go unnoticed. `tracing.continueAfterMerge=false` ends every pass at its first merge.
* While a pass is paused, a `val<T>` operation does one flag check and no bookkeeping.
* `tracing.unwindPausedPasses=true` ends a finished pass at once with a private exception that its scope catches, so
  `tracing.pausedOperations` is about 0. User code that swallows it with `catch (...)` is detected
  (`tracing.unwindFallbacks`); a `noexcept` function or a destructor between the traced code and its scope would terminate
  the process, which is why the option is off by default. The tail it skips is C++ code too: a body that keeps host-side
  bookkeeping (a stack that is pushed before an operation and popped after it) is left in the state of the first
  skipped statement, so the option is only for traced code that is free of such state.
* A `region()` in a re-run is found by the block the recorded path enters, without a snapshot of its call site.
* Many re-runs of one scope are the cost to attack: wrap the independent branches in `region()` or write them with the
  explicit constructs of [control-flow.md](control-flow.md#explicit-control-flow).

## Limitations and Considerations

**Functions must be deterministic with respect to control flow.** The tracer executes the function exactly once with symbolic arguments. All branches must be reachable through this symbolic execution. If a branch depends on external state (e.g., the current time), the tracer will only see the path taken during the tracing run.

**Side effects occur during tracing.** Any side effects in the traced function -- printing to the console, writing to files, modifying global state -- will happen during the tracing execution. For external function calls that should happen at runtime (not trace time), use `invoke()` to register them as opaque runtime calls in the trace.

**`val<T>` values should not escape the traced function scope.** The tracing state references are valid only within the tracing context. Storing a `val<T>` in a global variable or returning it outside the traced function leads to undefined behavior.

**Only overloaded operations are traced.** The tracing system relies on C++ operator overloading. Operations that `val<T>` does not overload (such as certain standard library functions) will not appear in the trace. Use the Nautilus standard library wrappers in `nautilus::std` or `invoke()` for operations that need to be captured.

**`static_val` loops must have deterministic iteration counts.** Since `static_val` causes full unrolling at trace time, the loop bound must be known when the function is traced. A `static_val` loop that depends on a `val<T>` for its termination condition cannot be unrolled and will cause incorrect tracing behavior.
