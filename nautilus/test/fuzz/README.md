# Differential AST fuzzer

A coverage-guided (libFuzzer) fuzzer that looks for **miscompiles**: it generates
random, well-defined integer programs, realizes each one as a traced Nautilus
kernel, and checks that every backend — and the interpreter — produces exactly
the same result as an independent native C++ evaluation of the same program.

You cannot text-diff generated code across backends (LLVM IR vs C vs bytecode vs
asm are different formats), so equivalence is checked **behaviorally**: same
program + same inputs ⇒ same result everywhere. A disagreement is an unambiguous
bug because every generated program is fully defined by construction.

## Pieces

| File | Role |
|------|------|
| `Types.hpp`        | The `TypeId` domain (twelve root types), imm pack/unpack, type dispatch helpers, value formatting/equality. |
| `ByteReader.hpp`   | Deterministic `FuzzedDataProvider`-style view over the fuzzer buffer. |
| `Ast.hpp`          | Tagged AST, depth/node-budgeted generator (templated on the value type, plus a bespoke enum-domain generator), and a pretty printer. |
| `EvalNative.hpp`   | Independent C++ ground-truth interpreter (the oracle), templated on the value type, plus a bespoke enum-domain oracle. |
| `EvalNautilus.hpp` | Walks the same AST emitting `val<T>` ops for tracing/compilation; plus a bespoke enum-domain evaluator. |
| `Callees.hpp`      | The native functions and structs that the programs use. |
| `LibraryOps.hpp`, `EvalLibrary.hpp` | The functions of the `std` and `builtin` plugins in the extended grammar: the operations with their oracle, and the traced side. |
| `Harness.hpp`      | Shared differential check (`checkOne`/`runOne`) used by both drivers; dispatches each input to the right `T` and kernel signature shape (see "Kernel signature space"). |
| `Reproducer.hpp`, `Symbols.hpp` | The pre-SSA NIR image and the call of a finding, and the names of the callees in it (see "Reproducing in the playground"). |
| `FuzzMain.cpp`     | `LLVMFuzzerTestOneInput`: coverage-guided libFuzzer entry point. |
| `ReplayMain.cpp`   | Plain-`main` driver: replay saved inputs, smoke corpus, or `--survey`. |
| `SeedGen.cpp`      | `nautilus-fuzz-seedgen`: regenerates `corpus/`, or `--check`s it is current (see "Seed corpus and dictionary"). |
| `run-fuzz.sh`      | Runs a bounded, parallel libFuzzer session and triages its crashes into deduplicated, minimized findings (see "Running a fuzzing session"). |
| `dictionary`       | libFuzzer `-dict` file of boundary-constant byte patterns (see below). |
| `corpus/`          | Committed seed inputs exercising boundary constants and known bug shapes (see below). |
| `regressions/`     | Inputs of earlier findings, replayed by ctest (`fuzz-replay-regressions`) and the PR job (see "Regression inputs"). |

## Two drivers

* **`nautilus-fuzz`** — coverage-guided libFuzzer binary (Clang + libFuzzer
  runtime). Built with `-DENABLE_FUZZING=ON`. For anything longer than a quick
  try, drive it through `run-fuzz.sh` (see "Running a fuzzing session").
* **`nautilus-fuzz-replay`** — libFuzzer-free; runs on any compiler. Built with
  `-DENABLE_FUZZER_REPLAY=ON` (also built by `-DENABLE_FUZZING=ON`). Modes:
  * `nautilus-fuzz-replay` — deterministic built-in smoke corpus (aborts on the
    first finding, like libFuzzer).
  * `nautilus-fuzz-replay <path> ...` — replay specific saved inputs; a
    directory replays every file in it (e.g. `corpus/`). A path that does not
    exist is an error (exit 2), never a silently-passing empty input.
  * `nautilus-fuzz-replay --survey [N [SEED]]` — run N inputs (others for another
    `SEED`) **without** aborting and
    print findings bucketed by `(backend, config, type, shape, kind)`, to triage
    how many distinct bug classes exist (e.g. an `i8`-only bug breaks out from an
    `f64`-only one instead of merging into one bucket; an option-gated miscompile
    breaks out from a plain backend bug — see [Config sweep](#config-sweep)).

## GPU mode

`nautilus-gpu-fuzz-replay` (and `nautilus-gpu-fuzz` with `-DENABLE_FUZZING=ON`) are the same drivers with another check,
`plugins/gpu/test/fuzz/GpuHarness.hpp`. They belong to a build with `-DENABLE_GPU_PLUGIN=ON`. Every thread of a launch
evaluates the generated program on its own slice of the buffer; the threads of a block may then exchange their results
through shared memory, shuffle and vote within the warp, and combine them with atomics. The oracle is the one of this
directory, run once per thread. What device code does not have is replaced before the program is used: calls, the
address of the buffer, and `f64` outside programs over `f64`.

- **Peers:** the interpreter, `cpu` with every host backend, `emulator`, `cuda` and `metal`. The last two are the
  hardware if there is any, otherwise the generated source compiled for the host (Clang only). The first line of the
  output says which, and whether NVRTC also compiled every CUDA source.
- `NAUTILUS_FUZZ_EDGE_ARITH=1` compares unguarded divisions with the values of D19 instead of expecting exceptions.
- `NAUTILUS_FUZZ_BACKENDS` takes the names of the devices (`cpu,metal`).
- A Metal device may flush denormal floats, so there an `f32` program whose result changes with that is not compared.
- ctest runs `gpu-fuzz-smoke` and `gpu-fuzz-smoke-edge-arith` in every CI leg with the plugin. The corpus is small
  because two compiler processes run per program.

## Explicit and implicit control flow

The traced kernel writes the `If`, `Loop` and `While` nodes either with native control flow or with the explicit
constructs of `nautilus/control_flow.hpp` (`If`, `For`, `While`, `Break`; docs/plans/nautilus-0.4/01-tracing-frontend.md §5).
The choice is made per program from its shape (`TracedEvalContext::explicitMode`): none, all, or the nodes with an odd
index, so explicit and native nodes nest in each other. The oracle is unchanged, and the `force-construct-restarts` peer starts every construct scope over once
(`tracing.forceConstructRestarts`), which exercises the rollback of optimistic recording in every program.

## Internal functions

`Kind::Call` calls native helpers. Calls between the functions of a module come from `OutlinedFunctions`
(`EvalNautilus.hpp`): in about half of the programs, up to four subtrees that use no loop outside of them become
`NautilusFunction`s, which the kernel and each other call, and the kernel is evaluated in place otherwise. Which ones
follows from the program, not from extra input bytes, so the same input gives every peer the same functions, and the
oracle does not know about them. This is what `ir.inline` and `asmjit.enableInlining` work on.

## Loops over memory

A `Loop` node counts in 32 or in 64 bits, by the index of the node (`TracedEvalContext::wideCounter`). A pointer
`mem + LoopIndex` adds the counter itself instead of the clamped offset of the other pointer nodes: no loop makes more
trips than the buffer has elements, so the clamp would not change the value, only hide the counted access from the loop
optimizations (LICM, strength reduction, counter widening). Random programs contain the shape rarely; the
`array-*` seeds always do.

## Scope: twelve value domains

Each generated program is monomorphic in one of twelve types, picked from the
first byte of the fuzzer input: `int8_t/16/32/64_t`, `uint8/16/32/64_t`,
`float`, `double`, `bool`, and a small fixed `enum class FuzzEnum` (`TypeId` in
`Types.hpp`, via `ROOT_TYPES`). The rest of the input (AST shape, constants,
parameters) is generated and evaluated entirely in that one type, mirroring
how the original `uint64_t`-only fuzzer worked. The upper half of the values
of that byte (`EXTENDED_GRAMMAR`, 0x80) selects the same types with the
[extended grammar](#extended-grammar). For every domain except enum,
the second byte of the input separately picks the kernel *signature* shape
the AST is compiled into -- see "Kernel signature space" below -- independent
of this type selection; the enum domain keeps its own fixed shape (see
`checkOneEnum` in Harness.hpp).

* **Integer domain** (8 widths/signs): arithmetic (`+ - * / %`), bitwise
  (`& | ^ << >> ~`), unary negate, comparisons, logical ops, `Select`/`If`,
  `Loop`/`While` (with conditional `LoopBreak`/`LoopContinue`), and `Cast`
  (round-trips the value through another type, e.g. `(T)(To)v`, exercising
  sign/zero-extension/truncation codegen *and* int<->float boundary
  conversion).
* **Float domain** (`float`, `double`): arithmetic (`+ - * /`), unary
  negate, comparisons, logical ops, `Select`/`If`, `Loop`/`While` (with
  conditional `LoopBreak`/`LoopContinue`), and `Cast` (round-trips through
  another integer *or* float type).
* **Logical ops** (`LAnd`/`LOr`/`LNot`, both domains): each operand becomes a
  `val<bool>` via `!= 0`, the bools are combined with the real
  `val<bool>` `&&`/`||`/`!` operator under test, and the result is selected
  back to 0/1 as `T` (the comparisons' convention). Operands are evaluated
  *before* the bool op on both sides, so even a short-circuiting `&&`
  lowering (`ENABLE_SHORT_CIRCUIT_BOOL`) cannot skip a `Store` side effect.
* **Runtime calls** (`Call`, both domains): a real `nautilus::invoke()` of a
  pure native helper, selected by the node's imm from a small typed registry
  of nine callees (`Callees.hpp`). The native oracle calls the *identical
  instantiation* directly, so the two legs execute the same native code and
  the differential surface is exclusively the backend's call lowering:
  argument/return marshalling, narrow-integer ABI extension, float register
  passing. Each callee has its own `CallDescriptor` (arity, and whether it
  also takes a pointer-domain kid) consulted identically by the generator
  (`Ast.hpp`) and both evaluators (`EvalNative.hpp`/`EvalNautilus.hpp`) so the
  three can never disagree about a callee's kid layout. The registry spans:
  arity 0 (`calleeConstSeven`, pure return-value plumbing through the ABI, no
  argument registers at all), arity 1 (`calleeUnary`), arity 2 same-type
  (`calleeMix`/`calleeMin`, the original pair), arity 3 (`calleeSum3`,
  argument-register exhaustion on some ABIs), a mixed-fundamental-type
  signature (`calleeMixedTypes`: `T` plus a fixed cross-domain type -- `double`
  for integer `T`, `int32_t` for floating-point `T` -- exercising
  integer/floating-point register-class interleaving), a narrower-than-`T`
  return (`calleeNarrowReturn`, the return-extension-direction ABI bug class),
  a void return (`calleeVoidNoop`, invoked purely for the call itself -- the
  node's value falls back to its first argument, mirroring how `Kind::Store`
  evaluates to the value it wrote), and a pointer argument with an observable
  side effect (`calleePtrSwap`, reads/writes through the shared buffer pointer
  already threaded through every kernel, so call *ordering* relative to
  surrounding `Load`/`Store` is under test, not just the return value).
* **`StaticLoop`** (both domains): the trace-time counterpart of `Loop`. The
  trip count is a generation-time constant (imm, in `[0, LOOP_MAX_TRIPS]`),
  and the loop control is a plain C++ `for` over a `static_val<int64_t>`
  counter -- the tracer unrolls the body once per trip, each iteration
  seeing its `LoopIndex` as a constant, exercising `static_val`'s
  snapshot-hash machinery and trace-time unrolling instead of loop
  lowering (the `static-loop-tests` feature).
* **`Cast` across the int/float domain boundary**: `(T)(To)v` still always
  produces a `T` result, exactly like a same-domain cast -- only the
  intermediate type's domain changes. Whichever leg of the round trip is
  float->int (the only UB-prone direction; int->float is precision loss
  only, never UB) is range-clamped instead of invoking C++'s float-to-int
  UB: `NaN -> 0`, out-of-range -> the target type's min/max. The clamp
  compares against a power-of-two boundary rather than
  `static_cast<From>(numeric_limits<To>::max())`, since for wide integer
  types the latter is not exactly representable in `float`/`double` and
  rounds *up* past the true max (e.g. `(double)INT64_MAX` rounds to `2^63`).
  See `hiLimitExclusive`/`loLimitInclusive` in `Types.hpp`, shared verbatim
  by the native oracle (`EvalNative.hpp`) and the traced kernel
  (`EvalNautilus.hpp`) so the boundary math can't drift between the two.
* **`Loop`**: a bounded, data-dependent fold -- `kid[0]` = trip-count
  expression (clamped to `[0, LOOP_MAX_TRIPS]` via the same
  reinterpret-to-unsigned-then-modulo on both sides), `kid[1]` = initial
  accumulator, `kid[2]` = body, re-evaluated `trips` times with `LoopIndex`/
  `LoopAcc` leaves bound to the current iteration (nesting uses simple
  innermost-wins shadowing, no De Bruijn indices). Lowered to a real traced
  `for` loop with a mutated accumulator on the Nautilus side -- the same
  pattern used by `test/common/LoopFunctions.hpp` -- so loop lowering itself
  is under test, not an unrolled approximation. Trip count is bounded but
  the loop body is traced exactly once regardless of how many times the
  compiled loop executes it at runtime, so this doesn't blow up compile
  time.
* **`While`**: the runtime-computed, unclamped-condition counterpart of
  `Loop` -- `kid[0]` = init, `kid[1]` = a loop-carried exit condition
  re-evaluated every iteration (`LoopIndex`/`LoopAcc` bound, same as
  `Loop`'s body), `kid[2]` = body. Unlike `Loop`, whose trip count is a
  single expression clamped *once* up front, the number of iterations here
  is discovered incrementally from `cond`, which can itself depend on values
  computed inside the loop -- a guard-plus-latch loop CFG rather than
  `Loop`'s counted `for`. Still provably terminating: both sides bound the
  loop to `LOOP_MAX_TRIPS` iterations regardless of what `cond` evaluates to,
  so the hard cap -- not the data-dependent condition -- is what guarantees
  termination. Lowered to a real traced, capped `for` with an internal
  data-dependent conditional exit; never unrolled.
* **`LoopBreak`/`LoopContinue`**: conditional early-exit/skip constructs,
  legal only while generating inside a `Loop`/`While` body (never a
  `StaticLoop` body -- its trip count is fixed at generation time and fully
  unrolled at trace time regardless of runtime data, so there is no
  per-iteration branch to hook a data-dependent break/continue into).
  `kid[0]` = cond, `kid[1]` = value: `value` is always evaluated (the same
  unconditional-both-operands convention `Select` uses, so a `Store` inside
  either arm is never silently skipped) and becomes this node's own
  contribution to the surrounding expression; additionally, if `cond` is
  nonzero, the innermost enclosing `Loop`/`While` is signalled to stop
  (`LoopBreak`) or move on to its next iteration (`LoopContinue`) once the
  current iteration's body finishes evaluating. The signal is carried by a
  real `val<bool>` per enclosing breakable loop (a small signal stack,
  mirroring the existing `LoopIndex`/`LoopAcc` stack, so a signal generated
  inside a nested loop can never leak into an outer loop's own check), and
  the enclosing loop reacts to it with a real traced `if (signal) { break;
  }` / `if (signal) { continue; }` immediately after the body -- the same
  proven pattern as `test/common/LoopFunctions.hpp`'s `whileBreak`/
  `whileContinue`. This exercises the exit-edge / loop-live-out merge
  (`LoopBreak`) and the back-edge-from-mid-body merge (`LoopContinue`) that
  a run-to-completion loop never forms. If both signals end up set for the
  same iteration (e.g. two independent conditions both fire), break takes
  priority over continue, identically on both sides.

### Bool domain

`val<bool>` (`val_bool.hpp`) is a much smaller specialization than the
integer/float domains -- no arithmetic, no shifts, no real bitwise
complement -- so it reuses `generateNode<T>`'s shared machinery with its own
restricted `BOOL_KINDS` array (`Ast.hpp`) instead of `INT_KINDS`/`FLOAT_KINDS`:
`And`/`Or`/`Xor` (`&`/`|`/`^`, well-defined bitwise-as-logical over a 0/1
domain), `Not` (special-cased to mean logical negation `!`, not the integer
domain's bitwise `~` -- see the `Kind::Not` handling in
`EvalNative.hpp`/`EvalNautilus.hpp`), `Eq`/`Ne`, `Select`/`If`, `LAnd`/`LOr`/
`LNot`, `Call`, and `Load`/`Store` through a `val<bool*>` buffer. `Cast`,
`Loop`/`StaticLoop`, `Neg`, `PtrToInt`, and the six `Ptr*` comparisons are
excluded -- some because `val<bool>`/`val<bool*>` has no such operator at all
(confirmed by attempting to compile them: several are outright missing, and a
few more are latent ambiguity/compile bugs this work fixed, see below), some
(`PtrToInt`) because `val_ptr.hpp`'s pointer -> integer cast operator
explicitly excludes bool. Every `bool`-domain pointer node is forced to the
buffer's base slot (`generatePtrNode`'s `if constexpr (std::is_same_v<T,
bool>)` branch) since there is no arithmetic to build a `PtrAdd`/`PtrSub`
offset from.

On some generated `If`/`Select` nodes, `EvalNautilus.hpp`'s
`applyProbabilityHint` calls `val<bool>::setIsTrueProbability()` with a value
packed into the (otherwise-unused, for these kinds) `Node::imm` field. This is
a codegen hint only -- the native oracle never reads it -- so the existing
differential check against the oracle is exactly what verifies a hint never
changes the computed result.

`checkOneTyped<T>`'s kernel-signature-space menu (see below) restricts bool
to the `arity{1,2,3,4}`/`voidReturn` shapes -- `mixed` and `narrowReturn` both
convert across a type boundary via a real traced `Cast` (`convertClamped` /
`convertClampedTraced`), and bc/tbc's `Cast` lowering only ever supported the
original ten numeric types as a source or target, the same reason `Kind::Cast`
itself is excluded from `BOOL_KINDS`.

Implementing this domain surfaced several genuine, previously-latent bugs in
`val<bool>`'s supporting machinery (unexercised because bool was never
generated as a top-level, "any operator might get used" domain before):
`convertible_to_integral` (`val_concepts.hpp`) didn't exclude already-wrapped
`val<>` types, so `val<bool> & val<bool>` (satisfying both `is_integral_val`
and, via `operator bool()`'s implicit int promotion, `convertible_to_integral`)
resolved to an ambiguous overload; and the bc/tbc backends' bitwise
AND/OR/XOR lowering (`BCLoweringProvider.cpp`/`TBCLoweringProvider.cpp`) had
no `Type::b` case at all, since no domain had ever generated a bitwise op
stamped bool before. All three are fixed (see git history for this change).

### Enum domain

A small, fixed `enum class FuzzEnum : int32_t` (`Types.hpp`) with a *fixed*
underlying type, so every bit pattern of that underlying type is already a
valid `FuzzEnum` value ([dcl.enum]) -- Const/Param leaves can draw raw bytes
exactly like every other domain, with no need to clamp to the named
enumerators. An enum has no arithmetic, bitwise or pointer-offset operator,
so this domain is **not** an instantiation of `generateNode<T>`/
`evalNativeGeneric<T>`/`evalNautilusGeneric<T>`: it has its own, much smaller
generator (`generateEnumAst`/`detail::generateEnumNode` in `Ast.hpp`),
evaluators (`evalNativeEnum`/`evalNautilusEnum`), and check (`checkOneEnum` in
`Harness.hpp`, always with three parameters).

In the original grammar the domain has exactly `Const`, `Param`, `Eq`, `Ne`,
`Load` and `Store`. The buffer is of the *underlying* integer type: `Load`
constructs a `val<enum>` from a `val<underlying_type_t>`, `Store` converts the
other way, and a comparison materializes its 0/1 with a branch.

In the [extended grammar](#extended-grammar) a byte in the place of the
signature shape picks one of three enums, whose underlying types are
`int32_t`, `uint8_t` and `int64_t`. The buffer is of the enum itself, so `Load`
and `Store` dereference a `val<enum*>`. The domain also has the four ordered
comparisons, all six comparisons with an element (`MemBinary`), `Select`
(also for the 0/1 of a comparison), `If`, casts to every integer type and back
(`EnumCast`), and variables that are assigned, moved and swapped.

Implementing this domain surfaced two genuine, previously-latent bugs in
`val<enum>` (unexercised because nothing had ever round-tripped a traced
`val<enum>` through Load/Store or an assignment before): the `val<enum> ->
val<underlying_type_t>` conversion operator tried to construct the target
`val<underlying_type_t>` directly from the source's `TypedValueRefHolder`
`state`, which doesn't compile against `val<underlying_type_t>`'s
trace-state constructor (it wants a non-const `TypedValueRef&`) -- fixed by
routing through a real `traceUnaryOp(CAST, ...)` the way `val_arith.hpp`'s
analogous cast operator already does; and `operator=` assigned through a
`const T value` member, which cannot compile for any assignment at all --
fixed by dropping the `const`.

## Memory and pointer domain

Every generated program is additionally handed a pointer (`val<T*>`) to a
shared, `BUFFER_ELEMS`-element buffer of `T` (`Ast.hpp`), so `val<T*>`
arithmetic, comparisons, casts, and loads/stores are fuzzed identically to
the rest of the value domain -- following the same well-defined-by-construction
principle as everything else here.

There is one buffer of one element type `T`. The other surfaces that
nebulastream/nautilus#357 names are covered: compounding pointer arithmetic
below, and accesses of another type and width, and ranges that overlap, by
`LoadAs`/`StoreAs`, `MemMove` and `ColumnLoop` of the
[extended grammar](#extended-grammar). Pointers into two different buffers are
not generated.

* **`Load`/`Store`**: `kid[0]` (both) is a *pointer-domain* node (see below),
  `kid[1]` (`Store` only) is a value-domain node. `Load` yields `*ptr`; `Store`
  writes through the pointer and yields the stored value, i.e. the value of
  the C++ assignment expression `*ptr = v`.
* **`PtrToInt`**: `(T)(uintptr_t)ptr`, the same pointer -> arithmetic
  conversion `base_ptr_val` already exposes (`val_ptr.hpp`). Because the
  harness reuses one buffer object -- reset, not reallocated, between the
  native-oracle run and every backend run (see below) -- its address is
  identical across every leg of the differential check, so this is directly
  comparable rather than merely "equivalent."
* **`PtrEq`/`PtrNe`/`PtrLt`/`PtrLe`/`PtrGt`/`PtrGe`**: both kids are
  pointer-domain nodes; yields 0/1 as `T`, the same convention as the
  value-domain comparisons.
* **Pointer-domain nodes** (`PtrBase`/`PtrAdd`/`PtrSub`, `generatePtrNode` in
  `Ast.hpp`): never chosen as the AST root or by the value-domain generator
  directly -- only ever a kid of one of the nodes above. `PtrAdd`/`PtrSub`
  each take two kids: `kid[0]` is a *nested pointer-domain* node (either the
  `PtrBase` leaf, or -- up to `PTR_MAX_HOPS` deep -- another `PtrAdd`/
  `PtrSub`), `kid[1]` is the value-domain offset expression. When `kid[0]` is
  the bare `PtrBase` leaf (the common, single-hop shape), this reduces to
  exactly `base + clampBufferIndex(x)` or `end - clampBufferIndex(x)` as
  before, via `clampBufferIndex`/`clampBufferIndexTraced` (the same
  reinterpret-to-unsigned-then-modulo recipe as `Loop`'s trip count, just
  modulo `BUFFER_ELEMS`).

  When `kid[0]` is itself a nested `PtrAdd`/`PtrSub` (**compounding pointer
  arithmetic**, e.g. `(base + i) - j`), the outer hop's offset is instead
  reduced modulo however much room is *actually left* between the inner
  pointer's index and the relevant buffer edge --
  `clampIndexMod`/`clampIndexModTraced` (`EvalNative.hpp`/`EvalNautilus.hpp`),
  the generalization of `clampBufferIndex`/`clampBufferIndexTraced` to a
  caller-supplied (possibly runtime-computed) modulus instead of the fixed
  `BUFFER_ELEMS`. Concretely: `PtrAdd` on a nested pointer whose index is
  already known (by induction) to be in `[0, BUFFER_ELEMS)` computes
  `capacity = BUFFER_ELEMS - innerIndex` and adds `offset mod capacity`, so
  the result stays `<= BUFFER_ELEMS - 1`; `PtrSub` mirrors this with
  `capacity = innerIndex + 1` and subtracts, so the result stays `>= 0`.
  Because `capacity` is derived from the *actual* (data-dependent) inner
  index rather than a per-hop generation-time bound, the in-bounds invariant
  holds inductively for a chain of *any* length -- `PTR_MAX_HOPS` (currently
  2, i.e. one level of nesting beyond the original single hop) only bounds
  generation cost/tree size, not soundness. On the traced side, each hop's
  index is threaded alongside its `val<T*>` (`PtrEvalResult<T>` in
  `EvalNautilus.hpp`) purely so an outer hop can compute its own capacity
  from a value that does not depend on the pointer operations under test;
  the pointer itself is built by chaining real `val<T*>::operator+`/
  `operator-` calls, one per hop, so a nested pointer genuinely exercises
  pointer arithmetic applied to the *result* of a prior pointer operation,
  not just a recomputed final index.
* **Buffer lifecycle**: the harness declares the buffer once per
  `checkOneTyped<T>` call and resets its contents (not its storage) to the
  same initial values before the native-oracle run and before each backend
  run, so Store side effects from one run never leak into the next, while
  `PtrToInt` still observes one stable address throughout.
* **Comparison**: every signature shape compares the whole buffer after the
  run besides the result, so a store that the program does not read again is
  checked too.
* **`Select` and memory side effects**: `Select`'s traced form
  (`select(cond, t, f)`) is a data mux -- both `t` and `f` are always
  evaluated/lowered, unlike a real C++ ternary or `If`. Once `Store` could
  appear inside a `Select` branch, the native oracle's original ternary
  short-circuit (evaluating only the taken branch) would silently skip a
  memory write that the traced kernel still performs. The oracle's `Select`
  case now evaluates both branches unconditionally, matching the traced
  kernel exactly; `If` needed no change since its native/traced forms
  already evaluate the else-branch unconditionally and the then-branch only
  when taken (see the `Kind::If` comment in `EvalNative.hpp`).

## Extended grammar

The programs above are pure expressions: every `val` in them is a temporary
that nothing assigns to. The extended grammar (`Ast::extended`, the kinds from
`Kind::Seq` on in `Ast.hpp`) adds variables, and the operators that only
variables and elements have. An input selects it with a first byte of
`EXTENDED_GRAMMAR` (0x80) or more. An input with a smaller first byte decodes
to exactly the program it had before the extended grammar existed, so older
crash inputs and seeds keep their meaning; keep that when you add a
production, by adding it to the `EXT_*` tables only. Adding to those changes
the meaning of the inputs of the extended grammar, as for any other table.

A program has three value variables `v0`..`v2`, which start as its arguments,
and two pointer variables: `q0` starts at the first element and `q1` at the
last. What the variables hold at the end is written to the buffer (elements 3
and 4 take `*q0` and `*q1`, 5 to 7 the value variables), which the harness
compares, so a wrong value in a variable that the program does not read again
is found too.

* **Variables**: `VarGet`, `VarSet` (`v = x`), `VarMove`
  (`auto y = std::move(v); v = x;`, which yields `y`), `VarSwap`
  (`std::swap(v, w)`), `VarStep` (`++v`, `v++`, `--v`, `v--`; not for bool),
  `Seq` (`(a, b)`). A moved-from `val` stays a variable that can be assigned,
  which must not change the value that was moved out of it.
* **Compound assignment**: `VarAssign` (`v op= x`), `VarAssignMem`
  (`v op= *p`), `MemAssign` (`*p op= x`), `MemAssignMem` (`*p op= *q`), with every
  operator the type has.
* **Elements as operands**: `MemStep` (`++`/`--` of an element), `MemBinary`
  (`*p op x` or `x op *p` with every binary and logical operator and every
  comparison). The element is not loaded into a `val` first. It is written as `*p`,
  `p[0]` or `base[index]`, depending on the index of the node.
* **Truth values of numbers**: `TruthNot` (`!x`), `TruthAnd`/`TruthOr`
  (`x && y`, `x || y`), `TruthIf` (`if (x)`). Both operands of the logical
  operators are evaluated, by the oracle too, as with every `val`.
* **`SelectMixed`**: `select()` with a value of `T` and one of another type.
* **Pointer variables**: `PtrVarSet`, `PtrVarMove`, `PtrVarSwap`,
  `PtrVarStep` (`++`/`--`, only where the pointer stays in the buffer),
  `PtrVarMoveBy` (`q += n`, `q -= n`), and `PtrVarCast`, which casts `q` to
  `char*` or `const T*`, advances the result and casts it back: `q` must not
  move. `PtrDiff` is `p - q`.
* **`IndexedLoad`/`IndexedAssign`**: `p[*q]` and `p[*q] op= x`, where the index
  is an element that the program sets to a value in bounds right before.
* **Memory as another type**: `LoadAs` and `StoreAs` access an element through a
  `U*`, for every `U` that is not larger than `T`, at each `U` that fits into the
  element. A float element that is NaN reads as 0: which NaN an operation returns
  is not defined, so its bytes may differ between backends. For the same reason
  there is no `MemCompare` over floats.
* **Memory as bytes**: `MemMove` (`memmove`, or `memcpy` with a length that keeps
  the ranges apart), `MemFill` (`memset`), `MemCompare` (the sign of `memcmp`) of
  `val_memcpy.hpp`. Lengths are computed at runtime and may be 0.
* **Calls**: `CallIndirect` calls through a `val<R(*)(Args...)>` that a branch
  assigned, of a type with or without `noexcept`. `CallMayThrow` calls a function
  that throws `CalleeException` for some arguments. The oracle then ends with the
  exception, every peer has to throw the same one, and the buffer has to hold the
  stores that were done until then.
* **Objects on the stack**: `LocalStruct` writes, copies and passes a
  `val<Struct>`. `Scoped` evaluates its last kid in the scope of a `val` of a
  struct whose destructor stores into the buffer, so the harness sees whether it
  ran, how often and in which order, also when a call threw.
* **Library functions**: `LibUnary`, `LibBinary` and `LibTernary` are the bit and
  math functions of `val_std` that are exact (no `sin` or `pow`), `Overflow` the
  checked arithmetic of the `builtin` plugin. MLIR replaces them with intrinsics, the
  other backends call them. Without the plugins they are calls of the oracle.
* **Shapes for the optimizer**: `ShiftRotate` writes a rotation with two shifts.
  `ColumnLoop` is a loop over the elements with a 64-bit counter and no early
  exit, in the forms that the vectorizer, strength reduction and the factored
  selects of `asmjit` look for (update, transform, filtered sums, append). A
  `Kind::Loop` tests its break signal in every iteration, so it is none of them.

The guards of the [soundness model](#soundness-model) apply to all of these:
divisors and shift amounts are the same as those of the binary operators, and
the oracle steps signed variables with wraparound.

The kernel keeps no `val` in a container that grows inside a region: moving a
`val` records a copy, so the elements that a growing `std::vector` moves would be
values of the body in progress, and an explicit region (`If`, `For`, ...)
rejects them after it (NAUT-T004).

The GPU mode draws only programs of the original grammar.

## Kernel signature space

Every generated program's internal AST evaluation is monomorphic in one type
`T`, as above -- what additionally varies, per input, is the shape of the
`registerFunction` signature the AST is compiled into. The original harness
wired every kernel to exactly three `T`-typed parameters and a `T`-typed
return; `Harness.hpp` now draws a second byte from the input (right after the
type-select byte) and reduces it modulo `NUM_SIGNATURE_SHAPES` to pick one of
a small, bounded menu of concrete shapes, each a distinct `registerFunction`
instantiation:

* **`arity{1,2,3,4}`**: `N` `T`-typed parameters, `T`-typed return, for `N` in
  `{1, 2, 3, 4}` -- `arity3` is the original fixed shape. Covers parameter-count
  variation: empty/near-empty prologues, argument-register exhaustion, and
  (on `arity4`) stack-passed arguments, exercising `registerFunction`'s
  prologue/epilogue and argument marshalling independent of the AST itself.
* **`mixed`**: 3 logical `T` parameters, but the kernel's first *declared*
  parameter is a secondary type cross-domain from `T` (a 32-bit int when `T`
  is a float type, a `double` when `T` is an integer type -- see
  `MixedSecondaryType` in `Harness.hpp`), converted to `T` immediately at the
  boundary (both natively and traced) before joining the AST's `T`-only
  argument domain. Exercises the register-class interleaving between integer
  and floating-point kernel parameters (SysV/AAPCS64 classification), never
  reached when every declared parameter is uniformly `T`.
* **`narrowReturn`**: 3 `T`-typed parameters, but the kernel returns a fixed
  narrow integer type (`int8_t`) instead of `T`. The AST still evaluates in
  `T`; only the final result is cast down at the return boundary, on both the
  native and traced side. Exercises the same narrow-integer-return
  extension/truncation direction that previously produced real
  `Call`/`IndirectCall` ABI bugs for `Call` (see "Known findings"), this
  time at the kernel's own return rather than an internal helper call.
* **`voidReturn`**: 3 `T`-typed parameters, `void` return -- a Store-only
  kernel. A `void`-returning kernel has no return-value ABI to compare, so
  the AST's computed root value is instead explicitly written to the shared
  buffer's first slot on both the native and traced side (in addition to
  whatever `Store` side effects the AST itself performs), and the whole
  buffer is diffed elementwise afterward instead of a scalar return.

All conversions across a type boundary (`mixed`'s incoming parameter,
`narrowReturn`'s outgoing return) go through the same NaN/out-of-range-safe
recipe already used for `Kind::Cast` (`Types.hpp::convertClamped` /
`EvalNautilus.hpp::convertClampedTraced`), applied once more at the ABI
boundary instead of inside the AST, so every boundary conversion stays
well-defined for all input bytes and native/traced parity is guaranteed by
construction.

This is the kernel-boundary twin of the `invoke()`-callee coverage fuzzed by
`Kind::Call` (`Callees.hpp`): both marshal arguments/returns, but through
different code paths (`registerFunction` entry vs. `Call`), so both are
worth fuzzing independently.

## Soundness model

Within the integer domain, unsigned arithmetic uses plain operators (defined
wraparound). Signed arithmetic (`Add`/`Sub`/`Mul`/`Neg`) is computed by
promoting to the type's unsigned counterpart, operating there (defined
wraparound), and converting back (well-defined modulo 2^n) -- plain signed
overflow is still undefined behavior in C++20 even though two's-complement
representation is mandated, so the oracle avoids it explicitly while still
producing the same bit pattern every backend's two's-complement codegen
actually computes. Division/modulo divisors are forced non-zero (`| T(1)`),
and for signed types additionally forced away from `-1` -- the one divisor
value for which `TYPE_MIN / divisor` overflows (and traps via `idiv` on
x86) -- and shift amounts are masked to `[0, bit-width(T))`.

The float domain needs none of this: IEEE 754 arithmetic (including division
by zero, which produces `+-inf`/`NaN` rather than trapping) is fully defined,
so `+ - * /` and comparisons are generated unconstrained. Oracle-vs-backend
equality is NaN-aware (`a == b || (isnan(a) && isnan(b))`), since a generated
program routinely producing `NaN` on both sides is expected behavior, not a
mismatch.

This is what makes the native oracle (`EvalNative.hpp`) a valid reference for
every one of the ten domains.

## Config sweep

The differential oracle is **optimization-level-independent**: the *result* of
a well-defined program must never depend on which IR passes ran or how a value
was lowered. So beyond running each program on every backend and every
[signature shape](#kernel-signature-space), the harness runs it under several
**compiler-option permutations per backend** — each one a free extra
differential peer. The same program under two option sets must produce the same
answer, and both must match the native oracle; a disagreement is a miscompile
that a single default build would never surface.

`configs()` in `Harness.hpp` returns a list of `(backend, label, OptionsTweak)`
`Config`s. The menu is deliberately **curated and bounded** — a small set of
high-value toggles, not a cartesian product (this is a slow, soundness-oriented
fuzzer). Each compiling backend runs:

| Config label | Tweak | Why |
|--------------|-------|-----|
| `default`              | *(none)* | the backend's shipping defaults, on the NIR pipeline — the baseline peer |
| `nir-passes`           | `ir.inline`, `ir.enableLICM`, `ir.enableStrengthReduction` and `simd.vectorize` `=true` | the optional passes of the NIR pipeline, all default-**off**, flipped **on** |
| `force-construct-restarts` | `tracing.forceConstructRestarts=true` | the rollback of the NIR tracer (see "Explicit and implicit control flow") |
| `one-branch-per-pass`  | `tracing.continueAfterMerge=false` | the recording may not depend on how many branches a pass explores |

Some backends run more:

- `mlir`: `no-intrinsics` (`mlir.enableIntrinsics=false`).
- `tbc`: the optional NIR passes one by one (`nir-inline`, `nir-licm`, `nir-strength-reduction`, and `nir-vectorize`
  with the vector loop expanded to scalar code), which names the pass at fault when a `nir-passes` peer disagrees.
- `asmjit`: every default-on optimization of the lowering flipped off (`no-inlining`, `no-load-folding`,
  `no-if-conversion`, …; one per `asmjit.enable*` option except the intrinsics), `nir-vectorize-avx2` (`nir-vectorize-neon` on AArch64).
- `tiered` (`default`, `nir-passes`): promotion forced; the kernel runs on tier 0 and again on tier 1.

`nautilus-fuzz-replay` ends with a line `optimizations applied:` that sums the statistics counters of these passes over
the programs it compiled. A 0 there means that the peer for the pass compared two equal
compiles. `asmjit.lowering.rotations` and `factoredSelects`, and `simd.vectorize`, were 0 in 20,000 programs until the
extended grammar had `ShiftRotate` and `ColumnLoop`.

The interpreter runs uncompiled (`engine.Compilation=false`), so the IR pipeline
never runs for it and it contributes a single `default` peer.

A finding records **which** permutation disagreed (the `config` field on
`Finding`, printed by the harness and part of the `--survey` bucket key), so an
option-gated bug is distinguished from a plain backend bug.

### Targeting a not-yet-default pass for a soak

The IR-pass milestone (`docs/design/ir-pass-improvements.md`, #343 and siblings)
gates flipping a pass default-on on "an extended differential-fuzzer soak before
the default flips … any finding → fix or revert the rule". This sweep is that
gate. To soak a pass that is still default-off, set its option in `nirPasses` in
`configs()` (`Harness.hpp`), which every backend runs as `nir-passes`, and add a
peer of its own on `tbc` next to `nir-licm`. Check that its counter in the
`optimizations applied:` line is not 0, then run a long soak:

```bash
./nautilus/test/fuzz/nautilus-fuzz -max_total_time=3600     # coverage-guided
./nautilus/test/fuzz/nautilus-fuzz-replay --survey 20000    # or a triage survey
```

Any finding under that config's label is an option-gated miscompile: fix the
pass (or revert the default-flip), then **pin** the minimized reproducer as a
`PROGRAM_TEST` with the option applied (`PROGRAM_TEST_WITH(name, ({.tweak = ...}),
fn)` — see `test/README.md`), and note
it under [Known findings](#known-findings).

## Build & run

Requires Clang (libFuzzer). Opt-in via `-DENABLE_FUZZING=ON`; the target is kept
out of the default `ctest` run.

```bash
cmake -DENABLE_FUZZING=ON -DCMAKE_CXX_COMPILER=clang++-21 -DCMAKE_BUILD_TYPE=Release ..
cmake --build . --target nautilus-fuzz
./nautilus/test/fuzz/nautilus-fuzz -dict=../nautilus/test/fuzz/dictionary \
    -max_total_time=120 ../nautilus/test/fuzz/corpus        # or -runs=100000
```

`nautilus-fuzz` needs `-fsanitize=fuzzer` support, so it specifically needs a
recent Clang; `clang++-21` is the project default but any reasonably-recent
Clang works. `nautilus-fuzz-replay` (`-DENABLE_FUZZER_REPLAY=ON`) has no
libFuzzer dependency and builds with any C++20 compiler.

Passing `-dict=.../dictionary` and the `corpus/` directory is optional (the
fuzzer runs without them) but strongly recommended — see "Seed corpus and
dictionary" below for why libFuzzer's own mutation can almost never reach
these bytes on its own. libFuzzer treats the trailing path argument as a
corpus directory to seed from *and* write newly-discovered inputs into, so
point it at a scratch copy of `corpus/` for a long unattended run if you don't
want the committed seeds to pick up libFuzzer's own mutations:
`cp -r ../nautilus/test/fuzz/corpus /tmp/fuzz-corpus && ./nautilus-fuzz -dict=... /tmp/fuzz-corpus`.

Add memory/UB checking by also configuring with `-DENABLE_ADDRESS_SANITIZER=ON`
(or `-DENABLE_UB_SANITIZER=ON`); those flags are applied globally and compose
with the libFuzzer instrumentation. If Nautilus reports benign leaks during a
run, set `ASAN_OPTIONS=detect_leaks=0`.

Because compiling each random program through the JIT is slow, expect far lower
exec/s than a typical libFuzzer target — this is a soundness fuzzer, not a
throughput one. The AST size bounds in `Ast.hpp` (`MAX_DEPTH`, `MAX_NODES`) keep
each program tractable.

## Running a fuzzing session

`run-fuzz.sh` is the supported way to run `nautilus-fuzz` for real, both in CI
(the weekly sweep calls it) and locally:

```bash
../nautilus/test/fuzz/run-fuzz.sh --fuzzer ./nautilus/test/fuzz/nautilus-fuzz \
    --work /tmp/fuzz-work --time 3600 --jobs 8
```

It:

1. **Checks the crash pipeline first** (the *canary*): with
   `NAUTILUS_FUZZ_SELFTEST=1` the fuzzer reports a synthetic finding for its
   first input, and the session only goes ahead if that produced a crash
   artifact whose replay prints the expected `signature:` line. `--selftest`
   runs just this check (the PR gate does).
2. **Fuzzes in parallel** in libFuzzer's fork mode (`-fork=<jobs>` with
   `-ignore_crashes/-ignore_timeouts/-ignore_ooms`): each worker is a
   short-lived process, so a finding does not end the session and slow memory
   growth in a long-lived process cannot either. The session seeds from the
   committed `corpus/` (copied, never fuzzed in place) plus any `--corpus DIR`,
   uses the `dictionary`, and grows `<work>/corpus`.
3. **Merges the corpus** into a coverage-minimal `<work>/corpus-min` (skip with
   `--no-merge`); the weekly sweep caches this between runs.
4. **Triages every crash artifact**: each is replayed (up to three times, for
   address-dependent findings) and bucketed by its *signature* — the
   `signature:` line of the harness report (see below), else a normalized
   sanitizer `SUMMARY:` line, else timeout/OOM/deadly signal. The smallest
   input per signature is kept in `<work>/findings/<n>/` together with its
   report, an occurrence count and, if `--minimize` (default 120s) shrank it
   without changing the signature, a `minimized` reproducer.
5. Writes `<work>/summary.md` and exits **0** (no reproducible findings),
   **1** (findings), or **2** (usage/setup error, failed canary).

`--timeout` (per input, default 300s) and `--rss-limit` (per worker, default
4096 MB; a worker typically peaks around 100 MB) bound pathological inputs.
Under a sanitizer build it defaults `ASAN_OPTIONS`/`UBSAN_OPTIONS` to abort on
the first error without leak checking (known JIT-infrastructure leaks, see
`lsan_suppressions.txt`); set them yourself to override. The script needs
bash 4+.

### Finding signatures

Every harness report ends with a `signature:` line, e.g.

```
signature: bc|default|i16|arity2|mismatch
signature: cpp|default|i32|mixed|exception: Key $N does not exists in frame.
```

It is `backend|config|type|shape|kind`, where an exception's message is cut at
its first newline (`RuntimeException` appends a stack trace) and every run of
digits is collapsed to `N` (SSA ids, register numbers). It deliberately
excludes the program, arguments and addresses, so two inputs hitting the same
bug class share a signature. `run-fuzz.sh` triage, the weekly sweep's issue
titles, and `nautilus-fuzz-replay --survey` buckets all use it.

### Environment variables

| Variable | Effect |
|----------|--------|
| `NAUTILUS_FUZZ_SAVE_LOAD=1` | Save/load mode (M5.5): the kernel of every config on the default pipeline, in every signature shape, is also compiled as a module, saved with `saveModule`, loaded on a fresh engine of the same config with `loadModule` and run against the same oracle; a disagreement is a finding of the config `<label>+save-load`. The promoting `tiered` peers are left out: their tiers are peers of their own. Compiles each kernel twice, so it is off by default (ctest and the `fuzz-replay-smoke` job run the smoke corpus with it on every backend but `cpp`, and the weekly sweep has a variant for it with all of them). |
| `NAUTILUS_FUZZ_AOT=1` | Ahead-of-time mode (`docs/plans/nautilus-0.4/21-aot.md` §6.1), on Linux: the kernel of every config of `mlir` is also emitted as an object, and that of every config of `cpp` as C++ source; the system compiler links it into a library, and its code runs against the same oracle. A disagreement is a finding of the config `<label>+aot`. A kernel that depends on the process, or that calls an intrinsic without a link name, is left out. Off by default because of the time for linking; ctest runs 100 programs of the smoke corpus with it (`fuzz-replay-smoke-aot`). |
| `NAUTILUS_FUZZ_CACHE=1` | Cache mode (M5.7), in builds with `ENABLE_CACHE_PLUGIN=ON`: every arity kernel of every NIR config is also compiled through the cache plugin four times: cold, again on the same engine (must hit L0), on a fresh engine under the same key (must hit L1) and, for `mlir`, under another key (must hit L2). Each result runs against the same oracle; a disagreement is a finding of the config `<label>+cache-…`, a missing hit is an error. ctest and the `fuzz-replay-smoke` job run 500 programs of the smoke corpus with it (`fuzz-replay-smoke-cache`) on every backend but `cpp`. |
| `NAUTILUS_FUZZ_EDGE_ARITH=1` | Edge-arithmetic mode (D10/D11, `docs/plans/nautilus-0.4/06-semantics.md` §4): the programs use the integer operators as `val<T>` defines them instead of steering around their edge cases. Divisors are not forced away from 0 and -1, shift amounts are not masked by the program, and a float is cast to an integer directly. The oracle computes the defined result (the shift amount masked to the promoted width, the cast saturating with NaN as 0) and throws where D10 does: a division or remainder by zero, or of the minimum by -1. Every peer then has to throw `nautilus::ArithmeticException`; one that returns a value, or throws where the oracle has one, is a finding. The interpreter (it runs the C++ operators on the host) is left out, which is why this is a mode beside the default sweep and not a replacement of it. `nautilus-fuzz-replay` reports how many programs threw. ctest runs the smoke corpus with it as `fuzz-replay-smoke-edge-arith`, and so does the `fuzz-replay-smoke` job. |
| `NAUTILUS_FUZZ_EXTENSIONS=1` | Extension mode (`docs/plans/nautilus-0.4/04-extensions.md` §5): the operators, comparisons and selects of the programs run on `val<vec<T>>` (float, double, int32_t, int64_t) or `val<__int128>` (every integer type), and the merged value of an `if` and the accumulator of a loop are kept in that type. The oracle is unchanged. Every compiling backend gets two more configs: the native fallbacks alone, and the traits of the operations ignored. Needs the `simd` and `builtin` plugins in the build. ctest runs 500 programs of the smoke corpus with it as `fuzz-replay-smoke-extensions`, and so does the `fuzz-replay-smoke` job, both with `NAUTILUS_IR_VERIFY=1`. |
| `NAUTILUS_FUZZ_BACKENDS=a,b` | Restrict the differential peers to these backends (e.g. `interpreter,tbc`); an empty selection is a startup error. |
| `NAUTILUS_FUZZ_STRICT=1` | Stop tolerating [known findings](#known-findings) (to reproduce or minimize one, or check it is fixed). |
| `NAUTILUS_FUZZ_DUMP=1` | Dump every compilation stage to the console (triage a replayed finding). |
| `NAUTILUS_FUZZ_LOG=1` | Keep the engine's info-level logging in `nautilus-fuzz` (silenced to warnings by default). |
| `NAUTILUS_FUZZ_REPRODUCER=<prefix>` | A finding leaves `<prefix>.nirimg` and `<prefix>.json` ([Reproducing in the playground](#reproducing-in-the-playground)). Traces every kernel twice, so it is for replays; `run-fuzz.sh` sets it in its triage. |
| `NAUTILUS_FUZZ_INJECT_FAULT=1` | Tests only: every traced kernel computes its result plus one (`bool`: the negation), so every compiling peer has a finding whose fault is in the trace. |
| `NAUTILUS_FUZZ_SELFTEST=1` | `nautilus-fuzz` only: turn every input into a synthetic finding (the crash-pipeline canary). |
| `NAUTILUS_FUZZ_ITERATIONS=N` | `nautilus-fuzz-replay` only: size of the built-in smoke corpus (default 2000). |
| `NAUTILUS_IR_VERIFY=1` | Run the IR verifier after every pass, and the NIR verifier on the recorded and the converted module, and fail on errors. ctest runs the smoke corpus with it as `fuzz-replay-smoke-verify`, without `cpp`. |

## Seed corpus and dictionary

`ByteReader.hpp` decodes every constant, argument, and buffer value straight
out of raw fuzzer bytes (`ByteReader::consume<T>()`), so semantically
interesting values — `INT_MIN`, `INT_MAX`, `-1`, powers of two, `NaN`,
`+-inf`, `+-0.0`, subnormals, epsilons — are only ever reached by chance: for
a `T` as wide as `i64`/`f64`, drawing the exact right 8 bytes at random is
effectively never. The "Known findings" section documents a concrete
consequence: the signed-zero negation bug was unreachable by the fuzzer until
an unrelated change made `0.0` common as a *side effect* of buffer-exhaustion
zero-padding, not because the fuzzer was ever deliberately generating it.

Two standard levers close this gap:

* **`dictionary`** (libFuzzer `-dict` format): the little-endian byte
  encoding of each boundary value, one entry per `(TypeId, value)` pair,
  covering every width in `Types.hpp::ALL_TYPES`. libFuzzer's mutator splices
  dictionary tokens into inputs at essentially any offset, so a token landing
  inside a `Kind::Const` leaf's `reader.consume<T>()` window reproduces one
  of these constants directly — see the file's own header comment for the
  derivation (plain `std::numeric_limits<T>` memcpy'd little-endian; stable,
  no regeneration needed).
* **`corpus/`**: a committed seed corpus whose inputs decode — via the exact
  `ByteReader` layout `Ast.hpp`'s generator consumes — to small programs that
  already exercise those boundary constants directly (e.g. a bare
  `Kind::Const` leaf holding `INT64_MIN`) and a handful of the specific bug
  shapes from "Known findings" below: `Neg(MIN)` (integer two's-complement
  negation overflow, the integer twin of the float signed-zero bug),
  `Div(MIN, -1)` (exercises `safeDivisor`'s steer-away-from-`-1` branch),
  `Add(MAX, 1)` and `Eq(Add(MAX, 1), 0)` (narrow-int wrap-then-compare),
  `Div(0.0, 0.0)`/`Div(+-1.0, 0.0)` (IEEE-754 division-by-zero results), and
  narrowing/`NaN`/`inf` casts at `hiLimitExclusive`/`loLimitInclusive`'s clamp
  boundary (`Types.hpp`). The `seed-*-ext-*` inputs have one program per production of
  the extended grammar that has its own implementation in the library.

  Hand-encoding a `ByteReader`-decodable byte stream is error-prone to do by
  hand and silently drifts out of sync if `Ast.hpp`'s generator ever changes,
  so `corpus/` is generated by `SeedGen.cpp` (built as
  `nautilus-fuzz-seedgen`, same opt-in as `nautilus-fuzz-replay` — no
  libFuzzer dependency): an encode-only mirror of `ByteReader`/`generateNode`
  that replays the generator's own leaf/internal-node/kind-table decisions in
  reverse, looking up every `Kind`/`TypeId` table index by *value* against
  `Ast.hpp`'s real `INT_KINDS`/`FLOAT_KINDS`/`BOOL_KINDS`/`Types.hpp`'s
  `ALL_TYPES`/`ROOT_TYPES` (never a hand-copied index), so a reordering or
  resizing of those tables is picked up automatically the next time the
  corpus is regenerated:

  ```bash
  cmake -DENABLE_FUZZER_REPLAY=ON ..
  cmake --build . --target nautilus-fuzz-seedgen
  ./nautilus/test/fuzz/nautilus-fuzz-seedgen ../nautilus/test/fuzz/corpus
  ```

  `nautilus-fuzz-seedgen --check ../nautilus/test/fuzz/corpus` verifies the
  committed corpus is exactly what the generator would write today (no seed
  missing, changed, or stale) and is part of the PR gate. To regenerate,
  delete the old `seed-*.bin` files and rerun the generator.

  Regenerate whenever `Ast.hpp`'s `Kind`/generation logic changes in a way
  that could shift byte offsets (a new `Kind`, a reordered table, a changed
  `sel` bit layout in `generateNode`); `SeedGen.cpp`'s own header comment has
  the full reasoning. Every committed seed is replayable and self-checking
  like any other saved input — `nautilus-fuzz-replay
  ../nautilus/test/fuzz/corpus/seed-*.bin` should always exit 0 (mismatches
  would mean either a real regression or that the corpus is stale relative to
  the generator and needs regenerating).

`ReplayMain.cpp`'s libFuzzer-free built-in smoke corpus (`nautilus-fuzz-replay`,
no args) has no `-dict`/seed-corpus equivalent to plug into, since it draws
uniformly random bytes directly rather than going through libFuzzer's
mutation engine. `randomBuffer()` instead deterministically splices a handful
of the same boundary-constant byte patterns into a fraction of its generated
buffers (`boundaryPatterns()`/the injection block in `ReplayMain.cpp`),
reproducing the same "make edge-case constants reachable" effect without
touching this driver's reproducibility guarantee (same fixed xorshift seed,
so the same `NAUTILUS_FUZZ_ITERATIONS` value always produces the exact same
sequence of inputs) or its byte budget (constants are spliced in-place,
never inserted, so buffer lengths are unaffected).

## Continuous fuzzing (CI)

- **PR gate** (`.github/workflows/pr.yml`):
  - job `fuzz-replay-smoke` builds `nautilus-fuzz-replay` and
    `nautilus-fuzz-seedgen` (no libFuzzer dependency), checks the committed
    seed corpus is current (`--check`), replays it, and runs the deterministic
    2000-input built-in corpus, then again in the edge-arithmetic mode and,
    without `cpp`, in the save/load mode. Any genuine backend disagreement fails the
    build with the `Finding` report in the log (see "Known findings" below for
    the exceptions every driver tolerates). The iteration count is
    configurable via `NAUTILUS_FUZZ_ITERATIONS`.
  - job `fuzz-libfuzzer-smoke` builds the coverage-guided `nautilus-fuzz`
    (so the binary the weekly sweep depends on cannot bit-rot unnoticed),
    runs the crash-pipeline canary (`run-fuzz.sh --selftest`), and executes
    the seed corpus through libFuzzer with the dictionary (`-runs=0`: seeds
    only, no mutation, so the gate stays deterministic).
- **Weekly sweep** (`.github/workflows/fuzz-weekly.yml`): every Monday (plus
  on-demand via `workflow_dispatch`, with a configurable time budget), six
  variants — plain, AddressSanitizer, UndefinedBehaviorSanitizer, and the plain
  build in the edge-arithmetic mode (`NAUTILUS_FUZZ_EDGE_ARITH=1`), the
  extension mode (`NAUTILUS_FUZZ_EXTENSIONS=1`) and the save/load mode
  (`NAUTILUS_FUZZ_SAVE_LOAD=1`) — each run `run-fuzz.sh` for 2h (default) on
  all runner cores. The minimized corpus
  is cached between runs (shared by all variants), so coverage accumulates
  week over week instead of restarting from the seeds. Each variant's
  `summary.md` goes to the run's job summary; findings (reproducers, reports)
  are uploaded as `fuzz-weekly-findings-<variant>-<run>` artifacts. A final
  job collects the findings of all variants, groups them by signature, and
  files one GitHub issue (labeled `fuzzer-finding`) per signature, or comments
  on the open issue with the same title if it recurs.

## Reproducing and pinning a finding

A crash input is a self-contained reproducer (from `run-fuzz.sh`, prefer
`findings/<n>/minimized` when present):

```bash
./nautilus/test/fuzz/nautilus-fuzz crash-<hash>            # replays the exact case
./nautilus/test/fuzz/nautilus-fuzz-replay crash-<hash>     # same, without libFuzzer
./nautilus/test/fuzz/nautilus-fuzz -minimize_crash=1 -runs=10000 crash-<hash>
```

Minimization keeps *any* crash, so check the minimized input still prints the
same `signature:` line (`run-fuzz.sh` does this for you). To work on a
[known finding](#known-findings), set `NAUTILUS_FUZZ_STRICT=1` — otherwise the
drivers tolerate it and the input replays as "OK".

On a mismatch the harness prints the offending **backend**, the **config**
(option permutation, see [Config sweep](#config-sweep)), the pretty-printed
**program**, the **args**, and the expected/actual values. Drop the printed
program + args into a `PROGRAM_TEST` under
`test/program-tests/` so the bug stays covered after it is fixed. When the
`config` is anything other than `default`, the bug is **option-gated**: pass the
same tweak to `makeEngine(backend, tweak)` (e.g.
`[](engine::Options& o) { o.setOption("ir.enableStrengthReduction", true); }`)
in the regression test, or it will not reproduce.

### Reproducing in the playground

With `NAUTILUS_FUZZ_REPRODUCER=<prefix>` a finding also leaves its kernel as a
**pre-SSA NIR image**, what tracing recorded before any pass or backend saw it:

- `<prefix>.nirimg`: the image, with the native callees named (`Symbols.hpp`),
  so another process can load it;
- `<prefix>.json`: the backend and the options of the peer that disagreed, the
  arguments and buffer it was called with, and what the oracle expects.

`run-fuzz.sh` stores the pair of every finding as
`findings/<n>/reproducer.{json,nirimg}`. The playground's MCP server takes the
JSON as the `reproducer` argument of its tools (`tools/playground/README.md`):
`run` repeats the call and reports the mismatch, `run` with other `backends`
tells a wrong trace (all of them disagree) from a wrong backend (one does), and
`stages` shows where the value goes wrong.

The files are written before a peer compiles the kernel, so a peer that kills
the process leaves them as well. A finding of the interpreter has no NIR; the JSON says so in `unavailable`. For a
program that computes with the address of its buffer (`Kind::PtrToInt`) the
expected value holds in the fuzzer's process only; its JSON has a `note` that
says so. The runner has the functions of `Symbols.hpp` only. It refuses the
image of a program that also calls others, such as `memcpy` or the destructor
of `Kind::Scoped`; replay the input of such a finding instead.

### Regression inputs

A finding that only shows in a whole program (a hang of a backend's optimizer,
say) is pinned as its input in `regressions/`, which ctest
(`fuzz-replay-regressions`) and the PR job replay on every backend. The bytes
decode against the generator's layout, so a change of the generator can turn an
input into a different program; `SeedGen.cpp` does not regenerate these. Compare
the program before and after such a change, and re-encode the input if it moved.

| Input | Finding |
|---|---|
| `mlir-canonicalizer-dead-loop.bin` | MLIR's canonicalizer did not terminate on a loop it had made unreachable; the inliner's canonicalizer now has a rewrite bound (`MLIRPassManager.cpp`). |
| `interpreted-break-loop-frame.bin` | Not a bug of the library: `Break()` unwinds an interpreted loop body, and the evaluator left the frame of an explicit `While` on its stack, so the enclosing loop read the wrong index and accumulator (`LoopFrameScope` in `EvalNautilus.hpp`). |

## Known findings

On its first run this fuzzer reproduces a real bug: the IR constant-folding pass
folds unsigned integer comparison/division/modulo/right-shift with **signed**
semantics, so all compiled backends disagree with the interpreter for
constant-foldable `ui64` operands above `INT64_MAX`. Tracked in
nebulastream/nautilus#312. `--survey` confirms every finding reduces to this one
root cause.

The `Loop`/cross-domain-`Cast` extension surfaced a second, pre-existing bug,
**not specific to `Loop` or `Cast`** (confirmed by reproducing it with a
minimal, hand-built AST containing no `Loop`, no `Params`, no runtime input
at all) -- now fixed:

```
-4.8245185693378968e-132 / (-(0.0 + 0.0))          // f64
```

Every native-C++/IEEE-754-faithful evaluation gives `+inf` (`0.0 + 0.0` is
`+0.0`; negating it gives the exactly-defined `-0.0`; `negative / -0.0` is
`+inf`). Nautilus's interpreter silently returned `-inf` instead -- a
signed-zero handling bug reachable purely through IR interpretation, with no
backend codegen involved.

Root cause: `val<T>::operator-()` (`include/nautilus/val_arith.hpp`)
implemented unary negation as `(ValueType)0 - *this`. For floats this is not
IEEE-754 negation: subtracting two exactly-equal-magnitude operands rounds to
`+0.0` in the default round-to-nearest mode, so `0.0 - 0.0` is `+0.0`, not
the `-0.0` that negating `+0.0` must produce. This wasn't limited to the
interpreter -- the shared `ConstantFoldingAndCopyPropagationPass`'s `SubOp`
fold (plain `l - r`) reproduces the identical `+0.0` for the same reason,
so the wrong sign was already baked into the IR as a folded constant before
any backend-specific lowering ran. Fixed by negating floats via
multiplication by `-1` instead (`(ValueType)-1 * *this`): IEEE-754
multiplication's sign is always the XOR of its operands' signs, so it
flips the sign bit correctly for zero (and everything else) without going
through cancellation. Integer negation is untouched (`0 - x` is exact
two's-complement negation, no signed-zero concept applies).

This was never hit by the fuzzer before this change because generating a
literal `0.0` used to require an exact 64-bit-zero random draw (vanishingly
unlikely); `ByteReader` returns zero once its buffer is exhausted (see
`ByteReader.hpp`), and the wider/deeper trees this extension generates make
running out of buffer -- and thus landing on an exact `0.0` constant -- far
more common. `Loop` merely made this easy to *stumble into* via survey
(a `Loop` with a zero trip count folds to its `init`, which is often exactly
`0.0` for the same reason); the minimal repro above proves the bug itself
predated and was independent of `Loop`/`Cast`.

Hardening the libFuzzer driver for production use surfaced a harness
infrastructure bug -- now fixed -- that silently discarded **every** finding of
the coverage-guided binary: with `ENABLE_STACKTRACE` (on by default), libnautilus
installs backward-cpp's deadly-signal handlers from a static initializer
(`exceptions/Stacktrace.cpp`), and libFuzzer deliberately never replaces a
handler that is already installed. Each finding is an `abort()`, so
backward-cpp printed its trace and killed the process before libFuzzer could
write the crash input -- the weekly sweep could not have uploaded a single
reproducer. `LLVMFuzzerInitialize` (`FuzzMain.cpp`) now hands those signals back
to `SIG_DFL` before libFuzzer installs its own handlers, and the crash-pipeline
canary (see "Running a fuzzing session") guards against a recurrence on every
PR and at the start of every session.

The same hardening moved the known-finding filter from the smoke corpus into
`Harness.hpp` (`isKnownFinding`), shared by every driver: the libFuzzer driver
used to abort on known finding 1 below like on any other, so a long session
would keep stopping at (and re-filing) the same tracked bug instead of finding
new ones. (That finding has since stopped reproducing and was removed from the
filter, which currently has no open entries; the mechanism stays for the next
tracked bug.)

Running the harness with the AsmJit backend enabled on ARM (it is off in the
default CI configuration) surfaced a third bug -- now fixed: the A64 lowering
kept every integer in a 64-bit register and re-established the "narrow values
stay sign/zero-extended to 64 bits" invariant only at function entry and
casts, never after arithmetic. A u32 subtraction that wraps (e.g. `p0 -
4279714710u`) left the un-wrapped negative difference in the full X register,
and the next 64-bit `cmp` answered for that value instead of the wrapped
32-bit one -- so `asmjit|u8/u16/u32` (and the signed narrow widths, via left
shift and multiply overflow) could disagree with every other backend on any
comparison, division, modulo, right shift, or int->float conversion fed by
narrow-width wraparound. Fixed by mirroring the x64 provider's
`narrowToStamp` re-normalization after add/sub/mul/shift/bitwise-not (and at
returns); pinned by `u32WrapSubThenCompare` in
`test/common/ExpressionFunctions.hpp`.

The `Call` extension immediately surfaced the same invariant's fourth hole,
in **both** AsmJit providers -- now fixed: narrow integer return values of
`Call`/`IndirectCall` were bound without re-extension, but the ABI
(AAPCS64 and SysV alike) leaves the upper bits of a sub-register-width
return unspecified. An `i16` helper returning a wrapped-negative value came
back with its positive 32-bit intermediate still in the register, and the
next comparison answered for that instead. Pinned by
`i16NarrowCallReturnCompare` in `test/common/RunctimeCallFunctions.hpp`.

The same `Call` extension then caught the argument-direction twin of that
bug in the **MLIR backend** -- now fixed: `insertExternalFunction` declared
external callees without `llvm.signext`/`llvm.zeroext` argument attributes,
but several C ABIs (Darwin AArch64, x86-64 SysV) require the *caller* to
extend sub-32-bit integer arguments, and the natively compiled callee
assumes it happened. LLVM, seeing no attribute, folded the truncation away
and passed an `i16` argument with live upper register bits (in the fuzzed
case, bits of a `PtrToInt`-derived address -- which also made the mismatch
address-dependent and only reproducible ~5 out of 6 runs). Survey mode's
saved `fuzz-finding-<n>.bin` inputs plus `NAUTILUS_FUZZ_DUMP=1` were added
during this hunt precisely to make such address-dependent findings
replayable and inspectable. Pinned by `i16NarrowCallArgCompare` in
`test/common/RunctimeCallFunctions.hpp` (the truncation-folding shape LLVM
optimizes into the failing form deterministically).

A larger survey with the `StaticLoop` extension then hit the BC backend's
variant of the issue #321 merged-value bug -- now fixed: the merge block's
parameter reuses the SSA identifier that one arm re-defines, the other arm's
earlier-emitted edge binds that identifier to a fresh register first, and the
BC translator's emplace-only `Frame::setValue` silently dropped the later
definition -- so a constant folded after the merge read a register nobody
ever wrote (zero), e.g. `if(...) - 5808310683196811127` returned the merged
value unmodified. The AsmJit backends got `bindResult` for this in #322; the
BC translator now routes result registers through `getResultRegister`, which
returns the already-bound merge-parameter register so definitions write
straight into it. Minimized with plain input-file truncation + byte zeroing
(the saved `fuzz-finding-<n>.bin` shrank from 234 bytes to a 3-block
program); pinned by `zeroTripLoopMergeThenAddConstant` in
`test/common/ControlFlowFunctions.hpp`, verified to fail on the pre-fix
translator.

(An early investigation of this bug also observed every compiling backend
segfaulting on the same minimal kernel; that turned out to be an artifact of
the ad hoc standalone reproduction harness's own call-stack depth tripping
`TagRecorder`'s `__builtin_return_address`-based frame walk
(`src/nautilus/tracing/tag/TagRecorder.cpp`), not a defect introduced by this
PR -- a trivial `a + b` kernel crashes the same way through that harness, and
`--survey` never observed it through the real fuzz harness across 5000+
runs. Worth a maintainer's attention separately, since `__builtin_return_address(N)`
for `N > 0` is documented as unreliable beyond very small `N` by both GCC and
Clang, but out of scope here.)

Expanding `Callees.hpp` from two arity-2 same-type callees into the nine-entry
registry described above (arity 0-3, mixed argument types, a narrower-than-`T`
return, a void return, a pointer argument with a side effect) reshuffles the
byte-stream enough that the fixed-seed smoke corpus (`nautilus-fuzz-replay`,
no arguments) now reaches the *exact* call-stack-depth artifact predicted
above -- this time through the **real** fuzz harness, not an ad hoc one --
plus two further pre-existing defects, on a combined ~6.5% of the 2000-input
corpus (129 findings via `--survey 2000`). These were in shared tracer/IR
infrastructure well outside `Kind::Call`'s own lowering (the actual subject
of this expansion); the smoke corpus tolerated their diagnosed exception
strings (see `isKnownFinding`, now in `Harness.hpp`) without
treating them as pass/fail signal, while any other exception, or any value
mismatch, still aborted the smoke corpus immediately, and `--survey` kept
every occurrence individually visible (bucketed by backend/type/exact
exception text, not merged into one backend/type bucket) for future
investigation. The last of them, listed below, no longer reproduces (a second, "no Return
operation was recorded", was fixed in nebulastream/nautilus#382, and a third,
the Tag/Snapshot collision described next, was fixed in
nebulastream/nautilus#381; neither is tolerated or tracked here anymore).

**Tag/Snapshot collision** (`"Invalid trace. This is maybe caused by a
constant loop."`, ~126 of the 129 findings) -- **now fixed**
(nebulastream/nautilus#381): the exact fragility the paragraph above already
predicted, confirmed reachable through the real fuzz harness rather than
merely a standalone reproduction script. Tag identity is a raw
`__builtin_return_address` chain (`TagRecorder::createReferenceTagBuildin`,
`TagRecorder.cpp`) that depends only on the *sequence of recursive call
sites* a tracing evaluator (here: this fuzzer's own `evalNautilusGeneric`)
takes to reach an `if` or a call -- not on which logical AST node it is. Two
unrelated `Kind::Call` nodes reached via the same shape of recursive descent
through the evaluator (i.e. through `evalCall`'s single, shared
`nautilus::invoke()` dispatch, regardless of which of the nine callees got
selected) can therefore collide onto the same Tag and falsely read as "this
exact operation was already traced in the current block," which
`ExecutionTrace::processControlFlowMerge` treats as an unconditional fatal
error (`ExecutionTrace.cpp`). Confirmed empirically: forcing every
`Kind::Call` selection back to the original arity-2 same-type shape (i.e.
`imm % NUM_CALLEES` always landing on `calleeMix`/`calleeMin`, with the rest
of the new registry unreachable) keeps the 2000-input smoke corpus perfectly
clean, while any of the wider shapes being reachable reintroduces the
collision on unrelated trees elsewhere in the corpus -- i.e. the byte-stream
*shift* from having more `Kind::Call` diversity is what surfaces it, not
anything specific to a given new callee's own marshalling.

Root cause: `evalNautilusCall`'s own argument-evaluation loop
(`EvalNautilus.hpp`) --

```cpp
for (int i = 0; i < callDesc.arity; ++i) {
    v[i] = evalNautilusGeneric<T>(ast, n.kid[vStart + i], args, ctx);
}
```

-- used a plain `int` counter to drive repeated `evalNautilusGeneric()` (and
transitively `invoke()`) calls through one shared, non-inlined call site for
each of a `Kind::Call` node's own arguments, including same-shaped sibling
`Kind::Const` leaves and nested `Kind::Call` arguments targeting different
callees. Nautilus's only two sanctioned trace-time-loop constructs are
`val<T>` (a real runtime loop) and `static_val<T>`/`static_iterable`
(trace-time unrolled, folding the loop counter into the tracer's Snapshot
hash on every step *specifically* to keep repeated call sites
distinguishable -- see `docs/loops.md`/`docs/static-val.md`); this loop used
neither, so two same-shaped arguments were traced through an identical
call-stack shape the tracer cannot tell apart. This is not a core-tracer
defect: the identical class of Tag collision was already fixed twice before
in shared tracer code, for `traceConstant`/`traceCopy` (issue #95) and
`traceAssignment` (issue #382), precisely because *those* call sites have no
static_val-equivalent recourse (they are reached through the tracer's own
internal bookkeeping, not a loop counter a caller controls) -- but
`evalNautilusCall`'s loop is ordinary caller-controlled code with a
documented, already-in-use-elsewhere-in-this-file fix available. Fixed by
switching the loop counter to `static_val<int>`, matching every other
trace-time-unrolled loop already in this evaluator (e.g. the `StaticLoop`
handling a few cases up); the smoke corpus no longer tolerates this
exception.

1. **Merged-value Frame lookup miss** (`"Key $N does not exists in frame."`):
   a `Frame<K,V>` (`compiler/Frame.hpp`, shared by the cpp/bc/asmjit lowering
   providers) lookup miss for an SSA value merged across two `Kind::If` arms,
   reachable with a `Kind::If` nested inside a `Kind::Call` argument (e.g.
   `if(p0 != 0, sum3(p1, if(...) ^ (...), p0), p2)`). This looks like the same
   *class* of merged-value bookkeeping bug as the `zeroTripLoopMergeThenAddConstant`
   BC/AsmJit fix above, just a control-flow shape neither `getResultRegister`
   nor `bindResult` covers -- worth a maintainer's attention alongside it, but
   root-causing and fixing the shared `Frame<K,V>` lookup path is out of
   scope for this Call-coverage expansion.

   **No longer reproduces** on current `main`, and is no longer tolerated:
   with the tolerance disabled, the 2000-input smoke corpus, a 2000-input
   `--survey` and a 15-minute strict coverage-guided session (~4500 inputs)
   found no occurrence, and hand-written kernels of the reported shape agree
   with the interpreter on every backend. It was most likely closed as a side
   effect of later merge-block/tracing changes; the shallow history available
   when this was checked did not allow pinning the fixing commit. The shape is
   pinned on every backend by `ifMergedValueAsCallArg` and
   `twoIfMergedValuesAsCallArgs` (`test/common/RunctimeCallFunctions.hpp`), and
   the smoke corpus now aborts on any recurrence.

Adding `val<bool>`/`val<enum>` as generated domains (see "Bool domain"/"Enum
domain" above) immediately surfaced four more latent bugs, all fixed by this
change, none specific to a particular generated program (every bool/enum
kernel using the affected path failed deterministically, so these were
`--survey`'s very first findings, not rare edge cases):

* `convertible_to_integral` (`val_concepts.hpp`) didn't exclude
  already-`val<>`-wrapped types the way its sibling `convertible_to_fundamental`
  does, so `val<bool> & val<bool>` matched two overloads of
  `DEFINE_ARITHMETIC_OPERATOR`'s "integral" category simultaneously (ambiguous
  call) purely because `val<bool>::operator bool()` makes `val<bool>`
  convertible to `int` too.
* The bc and tbc backends' bitwise AND/OR/XOR lowering had no `Type::b` case
  (`BCLoweringProvider.cpp`'s `visitBinaryComp`, `TBCLoweringProvider.cpp`'s
  `visitBinaryComp`) -- both throw `NotImplementedException` for any bool-typed
  `&`/`|`/`^`, since no domain had ever generated one before.
* `val<enum>`'s `operator val<underlying_type_t>()` (`val_enum.hpp`) tried to
  construct the target directly from the source's `TypedValueRefHolder`
  `state`, which doesn't compile (the target's trace-state constructor wants a
  non-const `TypedValueRef&`) -- unexercised because nothing had ever converted
  a *traced* `val<enum>` back to its underlying integer before.
* `val<enum>::operator=` (`val_enum.hpp`) assigned through a `const T value`
  member, which cannot compile for any assignment at all -- unexercised
  because nothing had ever assigned to a `val<enum>` before.

Rebasing this change onto the `Call`-coverage expansion above (which also
restricted bool to a smaller shape menu, since `mixed`/`narrowReturn` need a
Cast neither backend supports for bool -- see "Bool domain") reshuffled the
byte-stream once more and surfaced a third pre-existing, `bool`/`enum`-
unrelated defect (confirmed via a bisection against a clean checkout of the
pre-rebase `main`: the exact same finding reproduces there too, through a
different i64 program of its own, once that checkout's own copy of the
tolerance-filter bug below is worked around):

3. **Wrong-alternative variant access** (`"std::get: wrong index for
   variant"`) -- **now fixed** (nebulastream/nautilus#384): an internal
   `std::variant` accessed through the wrong alternative somewhere in the cpp
   backend's lowering of a `voidReturn`-shaped `i64` kernel (issue #355/#363)
   whose AST mixes `Kind::If`, a `StaticLoop`, and a `Kind::Call`. In a Debug
   build (asserts compiled in) the same underlying inconsistency instead
   tripped an earlier `assert(currentOperation.op == op)` in
   `TraceContext::follow` (`TraceContext.cpp`) before this exception
   was ever thrown; CI built Release (`NDEBUG` defined, `pr.yml`), where only
   this catchable exception was observable, so it never blocked CI.

   Root cause, confirmed with a minimized reproducer (`f32|arity2`):

   ```
   (((((i16)(((p0 > ((p0 >= (1.6652564597907199e-37f32 / 3.1431495184364167e-09f32)) ? 1 : 0)) ? 1 : 0)) >= ((loop(count=mix(((mem == mem) ? 1 : 0), ((mem != mem) ? 1 : 0)), init=(f32)((-5.8244682405710905e+27f32 / p1)), body=(0f32 + 0f32)) <= 0f32) ? 1 : 0)) ? 1 : 0) == 0f32) ? 1 : 0)
   ```

   `traceConstant`/`traceCopy` (`TraceContext.cpp`) each have a
   globalTagMap-collision branch (added for issue #95) that records a
   *reconciliation* `ASSIGN` immediately after the primary operation, sharing
   its exact tag, so that a stale value ref from an earlier,
   structurally-identical call site is patched to the freshly recorded value
   -- folding **two** recorded operations into a **single** `traceConstant()`/
   `traceCopy()` call. Here, evaluating the two bare `mem` leaves of
   `mem == mem` and `mem != mem` -- both reached via the tracer's generic
   pointer-domain evaluator (`evalNautilusPtr`, a single shared call site for
   every `Kind::PtrBase` leaf anywhere in the AST) -- collided onto the same
   Tag/Snapshot, since both hit the identical call-stack shape with an
   identical alive-variable footprint. `TraceContext::follow()`, used to
   replay that call site on the second symbolic-execution iteration
   (triggered by the outer `If`), only ever consumed **one** recorded
   operation per call, so it silently drifted one entry behind the recorded
   operation stream as soon as it stepped over that reconciliation pair --
   corrupting every subsequent `follow()` in the block. Fixed by having
   `follow()` recognize a reconciliation operation by its shared tag and
   transparently skip it, keeping the replay cursor aligned with what was
   actually recorded. Pinned by `issue384_traceFollowDesync` in
   `ControlFlowFunctions.hpp`; the smoke corpus no longer tolerates this
   exception.

Wiring the deterministic corpus into CI for the first time (`fuzz-replay-smoke`,
nebulastream/nautilus#376) immediately surfaced a fourth pre-existing finding on
the very first CI run -- confirmed independent of that PR (reproduces from a
clean `main` checkout the same way):

4. **MLIR module verification failure** (`"verification of MLIR module
   failed!"`) -- **now fixed** (nebulastream/nautilus#377): a `u16`/`mixed`-shape
   kernel --
   ```
   ((((((mem + idx(39420u16)) + idx((i64)(if(p1 != 0, p1, p2)))) <= (mem + idx((uintptr_t)((mem + idx(60247u16)))))) ? 1 : 0) * ((((mem < mem) ? 1 : 0) == p0) ? 1 : 0)) - ((mem <= (mem - idx((while(init=(p1 << 3044u16), cond=cont(cond=3715u16, value=29463u16), body=(*(mem) = p2)) ^ 11218u16)))) ? 1 : 0))
   ```
   -- reached `MLIRLoweringProvider`'s `cf.cond_br` emission
   (`resolveOperand(ifOp->getValue(), frame)`) with an `i32` operand where MLIR
   requires `i1`, so MLIR's own verifier rejected the module before LLVM
   lowering ever ran (`'cf.cond_br' op operand #0 must be 1-bit signless
   integer, but got 'i32'`). Root cause: `val<bool>`'s **default constructor**
   (`include/nautilus/val_bool.hpp`) seeded its initial `false` state via an
   `int` literal -- `tracing::traceConstant(0)` deduces `T = int`, so the
   constant was stamped `Type::i32` rather than `Type::b`, giving every
   default-constructed `val<bool>` an `i32` trace state. The `while` body's
   `cont` (`Kind::LoopContinue`) drives the enclosing loop's default-constructed
   `val<bool>` break/continue signal (`TracedLoopSignal` in `EvalNautilus.hpp`),
   so the `if (signal)` post-body check branched on that mis-stamped `i32`.
   Fixed by seeding the default state with a `bool` literal
   (`tracing::traceConstant(false)`), matching how `val(bool)` and
   `val_arith.hpp`'s `traceConstant<raw_type>(0)` already stamp their constants.
   Pinned by `defaultConstructedBoolBranch` in `test/common/BoolOperations.hpp`
   (exercised across every backend by `BoolTest.cpp`), and the smoke
   corpus no longer tolerates this exception.

Investigating finding 3 above also caught the tolerance filter itself in
`ReplayMain.cpp`'s `isKnownPreExistingFinding` (since moved to `Harness.hpp` as
`isKnownFinding`) failing silently: it compared
`Finding::what` against findings 1-3's bare messages with exact (`==`)
equality, but `RuntimeException` (`exceptions/RuntimeException.cpp`)
unconditionally appends a full stack trace to its message, so none of the
three could ever actually match once `ENABLE_STACKTRACE` resolves real
symbols (as it always did while developing this change) -- the smoke corpus
aborted on the very first pre-existing finding it hit instead of tolerating
it. Fixed by switching to prefix matching (`std::string::starts_with`),
consistent with how the "Key $" case already worked.

A one-hour libFuzzer soak found a constant-folding bug in the f32 domain --
now fixed (nebulastream/nautilus#542): `ConstantFoldingAndCopyPropagationPass`
folded f32 `+ - * /` in `double` and stored the result in `ConstFloatOperation`
(which holds a `double` for both float stamps) without rounding it back to
`float`. A folded f32 constant could therefore keep precision and range f32
does not have, and every later fold saw the unrounded value:

```
(9.1834094859526887e-41f32 * 2.9427267750821158e-44f32) != 0               // expected false
((-2.5353030138451882e+30f32 * 7.5557863725914323e+22f32) * 9.0033426332869497e-41f32)  // expected -inf
```

The first product underflows to `0` in f32 but is about `2.7e-84` in `double`;
the inner product of the second overflows to `-inf` in f32 but stays finite in
`double`, so scaling it back down gave `-17246990630912`. Every compiling
backend inherited the miscompile; the interpreter, which runs no IR passes,
was correct. Fixed by computing f32 folds in `float`, and by rounding every
f32 constant the pass creates (`makeFloatConst`). Pinned by
`f32ConstProductUnderflowIsNonZero`, `f32ConstQuotientUnderflowIsNonZero` and
`f32ConstProductOverflowThenScale` in `test/common/ExpressionFunctions.hpp`,
and seeded by `mul-underflow-then-compare-f32` / `mul-overflow-then-scale-f32`
in `corpus/`.
