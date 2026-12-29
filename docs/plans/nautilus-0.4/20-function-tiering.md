# Component: Function Tiering and Specialized Variants

Part of the [Nautilus 0.4 design](README.md) · Builds on
[11 Tiered compilation](11-tiered-compilation.md) (the promotion service),
[03](03-conversion-and-passes.md) (`MutableFunction`), the specialization
plugin (`docs/specialization.md`)

## 1. Purpose

[11](11-tiered-compilation.md) promotes a **module**: one job compiles all of
its functions with the tier-1 backend, as soon as the module is compiled
(`eager`) or when the embedder says so (`manual`). That has two costs:

- **Tier 1 for code that does not run.** A module is often many functions
  (the pipelines of a query, a library of helpers) of which few are called
  often. All of them pay the tier-1 compile, and a module that is called
  twice pays it for nothing.
- **Tier 1 knows nothing about the calls.** The compile is the same whatever
  the function is called with, although the engine sees every call.

This document makes the **function** the unit of tiering: a function is
promoted alone, when it is hot, and gets **specialized variants** for the
arguments it is called with. It replaces the decision of 11 §4.4 ("no
call-count policy in 0.4", D8) on request: the cost that decision named, a
counter on the call path, is paid only by functions that still run tier 0.

Out of scope, as in 11 §9: more than two tiers, on-stack replacement, and
feeding profiles into LLVM.

## 2. Policy and options

`engine.tiered.promotion` gets a third value, which is the new default:

| Value | Behavior |
|---|---|
| `hot` (default) | A function is promoted alone once its handles counted `engine.tiered.hotThreshold` calls. `promote()` still promotes the whole module in one compile, `promote(name)` one function |
| `eager` | As before: the module, right after conversion (11 §4.5). Functions are not counted |
| `manual` | Nothing is counted; `promote()` and `promote(name)` decide |

| Option | Default | |
|---|---|---|
| `engine.tiered.hotThreshold` | 32 | Calls through handles that make a function hot; at least 1. Also the number of calls in a row that miss every variant with the same arguments before those get a variant (§5.5) |
| `engine.tiered.specialize` | true | Whether a hot function gets specialized variants (§5) |
| `engine.tiered.maxVariants` | 2 | Variants per function; 0 is `specialize=false` |

- **Why `hot` is the default.** A module that is used once costs no tier-1
  compile at all; one that is used often has its hot functions on tier 1
  after 32 calls each, compiled from a smaller unit. A caller that wants
  every function optimized before the first call sets `eager`, or calls
  `promote()`.
- **What changes for existing callers.** `waitForPromotion()` after
  `compile()` returns at once under `hot` (nothing is pending), and the
  module stays `tier0` until its functions are called. Tests and benchmarks
  that measure tier-1 code set `eager` or `engine.backend`.
- A single-tier engine (`engine.backend`, both tiers the same backend) is
  not affected: it has nothing to promote to.

## 3. The function table

`details::FunctionTable` (`Module.hpp`) has one `FunctionState` per
**exported** function of the module's NIR. The compiler makes it for a
two-tier module whose policy is not `eager` and stores it in
`ModuleState::functions`; modules that share code through the cache share the
table (§6). An internal function is promoted with the functions that call it.

A `FunctionState` holds:

- the call counter and the threshold (`calls`, `hotAt`, `hot`);
- the argument profile: for each of the first eight parameters that is an
  integer or a bool, whether it had one value so far, that value, and the
  least and greatest value (§5.1);
- the tier, the promotion status, and the **code**: an immutable
  `FunctionCode` snapshot with the promoted executable and the variants,
  replaced as a whole by an installation.

**The handle.** `ModuleFunction` resolves an implementation per function as
before (two atomic loads and an indirect call on the hot path, 11 §4.3). What
it resolves to depends on the function's state:

| State | Implementation | Extra cost per call |
|---|---|---|
| tier 0, counted (`hot`) | a wrapper that counts, records the integer arguments, then calls tier 0 | one relaxed increment, a few stores per integer argument |
| tier 0, not counted (`manual`, `eager`) | as before | none |
| promoted, no variant | as before, into the function's own code | none |
| promoted, with variants | tests the guards of the variants in order, calls the first that accepts, else the promoted code | one comparison per bound argument, two per range |

- Everything a handle writes is a relaxed atomic. Two threads may lose a
  count or mix two observations; the cost is a later promotion or a variant
  whose guard fails, never a wrong result, because a variant is only entered
  through its guard.
- The call that reaches the threshold wins an exchange on `hot` and tells the
  module's promotion control, once. It only queues work.
- Only calls through handles count. Calls between functions of a module and
  calls through import slots do not: a function that is hot only as a callee
  is promoted with its caller (§4.2), and an exporter is promoted by its own
  handles or `promote(name)`.

**Locks.** `FunctionTable::mutex` guards the `code` pointers only and is a
leaf. The promotion status of a function is guarded by the `promotionMutex`
of the state that owns the table, like that of the module. The order is the
state's `mutex`, then the table's; an installation takes the table's mutex
alone and then the state's alone to bump the version.

## 4. Promoting a function

### 4.1 Jobs

A hot function, or `promote(name)`, submits a `PromotionJob` with a
`FunctionTarget` to the engine's promotion service. It is an ordinary job of
11 §4.2: queued, cancelled with its module, counted by
`maxQueuedPromotions`, reported by `waitForPromotion()`. It is never parked
and not repeated.

What the jobs compile from (the unit, the options, the pipeline, the table)
is one `FunctionTiering` object, which the module's control holds for as long
as the module lives: a function can get a variant long after it was promoted
(§5.5). It adds little memory: the module keeps its NIR and its options for
`explain()` and `saveModule` anyway. A module that outlives its engine simply
stops promoting: its control finds no promotion service.

**A module with one exported function** is promoted by the module's own job
when that function is hot. The slice would be the module, and the module's
job does what belongs to a module: the executable and the statistics that
`getExecutable()` and `getStatistics()` return, the step of 11 §4.4.1, the
cache. This is the case of `NautilusEngine::registerFunction`.

### 4.2 The slice

The job compiles a **slice** of the module (`passes::sliceFunction`): a copy
that has the function, every internal function it reaches, and the module's
tables. The other functions are dropped by `removeUnreachableFunctions`, so
tier 1 compiles what the function needs and nothing else.

- The root keeps its name and signature: the code is found under the same
  name as in the module's executable.
- A module of one function is its own slice and is not copied.
- A module with debug sections keeps all its functions, because those
  sections refer to functions by index. The compile is then as large as the
  module's.
- Imports work as in the module: the slice has the module's import link.

### 4.3 Installation

The worker publishes a new `FunctionCode` in the table and bumps
`ModuleState::version` under the state's mutex. That is the one signal the
rest of the engine already follows:

- every handle resolves again and finds the function's own code;
- the module registry republishes the import slots of the importers, with
  `ModuleState::executableOf(function)`: an importer calls the promoted code
  of the function it imports.

The module's executable stays what it is for the other functions. Superseded
code lives as long as the handles that resolved it, as in 11.

### 4.4 The module as a whole

`promote()` submits the module's own job, which compiles every function in
one unit as in 11 and installs the executable. In the table every function
becomes tier 1 and gives up the code of its own promotion: it runs the
module's code, and nothing is counted any more. A function keeps its
variants, which are tier-1 code for some of its calls as before, and can
still get further ones. A function job that finishes later still installs
for its function; that is the same tier and at worst a duplicate.

Code that is installed from outside (`setExecutable`) drops the table
instead: the engine's promotions must not shadow the caller's executable.

`tier()` is `tier1` once every function of the table is. `promotionStatus()`
is the module's own status if its job ran, else what the functions add up to:
`running` or `queued` while any of them is compiled, `done` when all are
promoted, the status of the first one that failed, and `none` while the
others are simply not hot.

## 5. Specialized variants

### 5.1 The profile

While a function runs tier 0 under `hot`, its handles record each integer
argument as a 64-bit word (sign-extended for signed types): the first value,
whether a later call had another one, and the least and greatest value.
Pointers and floats are not recorded: a pointer value says nothing about the
next call, and a float is rarely a decision.

### 5.2 What a variant is for

When the function becomes hot, the engine proposes one constraint per
profiled parameter:

- **a constant**, if the parameter had one value on every counted call;
- **a sign**, if it had several and a range fold is registered (§5.4).

A parameter that was constant while it was profiled is not necessarily worth
a variant. `scale(mode, x)` that was called with `x == 5` thirty-two times
would get a variant that requires `x == 5`, and miss it for every other `x`,
although `x` is only data. The job therefore keeps the constraints that
**steer** the function (`passes::decisiveConstraints`): it folds the function
with all proposed constraints and once without each of them, and a
constraint stays if the fold decides fewer branches and `select`s without
it. Leaving one out, and not trying one alone, also keeps two parameters that
decide a branch only together. If nothing steers the function there is no
variant, and no compile.

The probe decodes and folds the root once per constraint on the worker; it
never runs on the caller's thread.

### 5.3 Trace constants

A constraint with `low == high` binds the parameter: in the slice, every use
of the entry argument is replaced by the constant, as if the function had
been traced with it. `passes::foldConstants` then folds what the constants
decide:

- integer and bool operations on constants, `and`/`or` with one constant
  operand, casts between integers, `select` on a constant condition;
- `condbr` on a constant condition, the blocks that nothing reaches any
  more, block arguments that have one value left, straight lines of blocks;
- the pure instructions nothing uses afterwards.

It is deliberately small: constants only, no divisions (they can throw), no
floats, no extension operations. A backend that optimizes (MLIR) does the
rest itself; one that does not (`asmjit`, `tbc`) gets code without the
branches. The parameter stays in the signature, so a variant is called like
the function.

A root whose entry block is the target of a branch is not specialized: its
arguments are then the values of a loop. Neither is a root that calls
itself, directly or through the functions it reaches, or whose address one
of them takes: the slice has one copy of the root, and those calls would
enter the specialized code without passing a guard.

### 5.4 Assumptions

A constraint with `low < high` is a range. The core cannot fold ranges; the
**specialization plugin** can, with the facts of its assumption pass
(`consumeAssumptions`: signed and unsigned ranges, non-zero, relations). The
core has a hook for it, `passes::setRangeFolder`, which the plugin registers
when it is linked. The fold treats the constraint as `nautilus_assume_range`
at the entry of the root: comparisons that the range decides fold, with their
branches, and a `div`/`rem` whose divisor cannot be zero loses its check.

The engine proposes a **sign class**, not the range that was seen: positive
(`[1, max]`), not negative (`[0, max]`) or negative (`[min, -1]`). The range
of 32 calls is left by the next one; the sign of a length, a count or a
divisor is not. A value of an unsigned C++ type that the NIR type does not
hold as a signed value gets no class.

Without the plugin, variants bind constants only.

### 5.5 Guards and further variants

A variant is installed with its constraints. The handle checks them before
every call (`FunctionCode::Variant::accepts`) and calls the unspecialized,
promoted code if none accepts. The variant never sees an argument outside
its constraints, so what it folded away (a branch, a divisor check) cannot
be missed: the exception of a division by zero comes from the unspecialized
code.

A call that no variant accepts is counted (`guardFailures`). If the
parameters that the first variant bound to constants have the same values
on `hotThreshold` such calls in a row, those values get a variant of their
own, until `engine.tiered.maxVariants` is reached. Arguments that alternate
get none. A variant is never retired, and one whose compile failed is not
tried again.

## 6. Caches

The cache plugin lets equal modules share code (08 §5, L0). They share the
function table too: a function is counted and promoted once for all of them,
and the status of each module is read from the state that owns the
promotion. A module whose tier-1 payload comes from an artifact has no tier
0 and no table. Function slices and variants are not stored: they are cheap
relative to a module and depend on a profile. The native payload of a module
(L2) is written by the module's own promotion, so under `hot` by `promote()`
and for a module with one exported function; a service that wants every
module's tier-1 code in the cache runs `eager`.

## 7. Status, statistics, `explain()`

| | |
|---|---|
| `CompiledModule::functionStatus(name)` | tier, promotion status, counted calls, the constraints of each variant, guard failures |
| `CompiledModule::functionStatistics(name)` | the statistics of the function's own compiles: `tiering.function`, `tiering.calls`, `tiering.sliceFunctions`, and for a variant `tiering.variant`, `tiering.foldedValues`, `tiering.foldedBranches`, with the `promotion.*` keys of 11 |
| `CompiledModule::promote(name)` | queues the promotion of one function |
| `explain()` | a `tiering` entry per function; each function reports the tier and backend it runs |

The unit ID of a function's compile is `<tier-0 unit>_<function>_tier1`, that
of a variant `<tier-0 unit>_<function>_variant<N>_tier1`, so dumps sit next
to those of the module.

## 8. Tests

- `nautilus/test/execution-tests/FunctionTieringTest.cpp`
  (`[function-tiering]`), with a `tbc` behind a probe as tier 1 that records
  every unit it compiles:
  - counting and the threshold, the default of 32, one compile for one hot
    function, the module's tier and status;
  - the slice has the callees and not the other functions;
  - constants: the variant has no branch left; guards fall back; narrow,
    bool and negative values; data arguments stay free; joint decisions;
    no variant where nothing steers; varying and alternating arguments;
    `maxVariants`, `specialize=false`;
  - `promote(name)`, `promote()`, `eager`, `manual`;
  - failures of a function's and of a variant's compile, cancellation with
    the module, the end of the engine, eight threads;
  - the interpreter as tier 0, exceptions, importers, `setExecutable`;
  - statistics, `explain()`, option validation;
  - recursion (no variant, right results), a variant that leaves a loop
    early; the probe runs the verifier on every unit of a promotion;
  - `sliceFunction`, `decisiveConstraints` and the verifier on their
    results.
- `plugins/specialization/test/FunctionVariantTest.cpp`: sign variants (a
  branch, a divisor check and its exceptions), no variant where the sign
  decides nothing.
- The existing tests of whole-module promotion set `eager`.

## 9. Limits

- Calls that do not go through a `ModuleFunction` are not counted: callers
  that take the raw address of a function
  (`nautilus_executable_function_pointer`). Such a module is promoted with
  `promote()` or runs `eager`. The C API itself calls through a handle of the
  adapter it generates for each function, so its calls are counted and the
  adapter is promoted with the function it calls; the adapter takes
  pointers, so C API calls get no variants.
- The step of 11 §4.4.1 (tier 0 once more, with the optional passes) belongs
  to the module's job, so under `hot` it runs with `promote()` and for a
  module with one exported function only. A function's own promotion runs
  the passes that tier 1 runs.
- No on-stack replacement: a call that is running when its function is
  promoted finishes in tier 0.
- A slice duplicates the internal callees of its root: two hot functions
  that call the same helper each compile it. `promote()` is one compile for
  everything.
- Variants bind integers only, at most eight parameters, and are not
  retired. Recursive functions get none (§5.3); a clone of the root for the
  outermost call would lift that.
- `promote(name)` makes no variants, and under `manual` nothing is profiled.
  Under `eager` there is no table and `promote(name)` does nothing.
- A first variant whose job never ran (the queue was full) is not asked for
  again; a later one is, by the calls that keep missing.

## 10. Where each change lands

| Change | Location |
|---|---|
| `FunctionTable`, `FunctionState`, `FunctionCode`, counting and guarded implementations, `functionStatus`, `promote(name)` | `nautilus/include/nautilus/Module.hpp` |
| Policy `hot`, options, `FunctionTiering`, function and variant jobs, the proposals | `nautilus/src/nautilus/compiler/TieredCompiler.*` |
| `FunctionTarget`, installation and status of a function job | `nautilus/src/nautilus/compiler/PromotionService.*` |
| `sliceFunction`, `decisiveConstraints`, the range hook | `nautilus/src/nautilus/passes/FunctionSlice.*` |
| `foldConstants` | `nautilus/src/nautilus/passes/ConstantFold.*` |
| Import slots follow a function's code | `nautilus/src/nautilus/link/ModuleRegistry.*` |
| Sharing the table | `nautilus/src/nautilus/compiler/ModuleCache.cpp` |
| The range fold | `plugins/specialization/src/AssumptionPass.*` |
| `explain()` | `nautilus/src/nautilus/link/ModuleExplain.cpp`, `ModuleExplanation.hpp` |
