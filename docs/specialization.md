# Specialization

The specialization plugin makes compiled code faster by telling the compiler more than the code itself says. It has two
halves:

- **Assumptions** (`nautilus_assume_*`): *you* know something about a value. The compiler believes you, without a check.
- **Speculation** (`SpecializedFunction` and profiles): *nobody* knows, but the same thing happens on every call. The
  code records what happens, is compiled again for exactly that, checks it with cheap guards, and falls back to a
  generic version when a guard fails, as Truffle languages do.

| | assumption | speculation |
|---|---|---|
| Who says so | the programmer | the profile |
| If it is wrong | undefined behavior | slower code for a while, the same result |
| Cost | none | a guard: one compare and a predicted branch |

Link `nautilus-specialization` (`ENABLE_SPECIALIZATION_PLUGIN`, on by default; not available with
`ENABLE_IMPLICIT_TRACING=OFF`). For the assumptions on the MLIR
backend, include `nautilus/specialization/plugin.hpp` in one file of the program.

- [Assumptions](#assumptions)
- [Speculation](#speculation)
- [Profiles](#profiles)
- [What happens when a guard fails](#what-happens-when-a-guard-fails)
- [Several functions](#several-functions)
- [In production](#in-production)
- [Rules and limits](#rules-and-limits)

## Assumptions

```cpp
#include <nautilus/specialization/assume.hpp>

val<int64_t> average(val<int64_t*> data, val<int64_t> n) {
	nautilus_assume_range(n, 1, 1 << 20); // the caller never passes an empty array
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		sum = sum + data[i];
	}
	return sum / n; // compiled without the check for a zero divisor
}
```

| Hint | Promise |
|---|---|
| `nautilus_assume(condition)` | the condition is true |
| `nautilus_assume_constant(value, c)` | `value == c` |
| `nautilus_assume_range(value, lo, hi)` | `lo <= value <= hi`, signed |
| `nautilus_assume_nonzero(value)` | `value != 0` |
| `nautilus_assume_aligned(pointer, n)` | the address is a multiple of `n`, a power of two |
| `nautilus_assume_noalias(a, b)` | the two pointers refer to separate memory |

A promise holds from the hint on, on every path that comes through it. What it promises must be true: a violated
assumption is undefined behavior.

**Who uses them.** On `mlir` the hints become `llvm.assume` and LLVM's optimizer consumes them (`mlir.enableIntrinsics`).
For the other backends (`tbc`, `cpp`, `asmjit`), which have no such optimizer, a pass of the plugin does it on the IR:

- comparisons, `select`s, arithmetic and whole branches that the assumptions decide are folded, with the code that can no
  longer be reached;
- a division whose divisor cannot be zero, and whose quotient cannot overflow, loses its check; one whose operands are
  not negative becomes unsigned, by a power of two a shift or a mask;
- a mask that an alignment or a range makes redundant goes;
- the hints and what was computed only for them disappear: they cost nothing at run time.

`nautilus_assume_noalias` only helps on `mlir`; the others drop it. The interpreter
runs the hints as calls of an empty function.

If a result looks wrong, set `specialization.foldAssumptions=false` ([options.md](options.md)): if that fixes it, an assumption
does not hold. The [statistics](engine.md) of a compile count what was done: `specialization.assumptions`, `.foldedValues`,
`.foldedBranches`, `.uncheckedDivisions` and `.reducedDivisions`. A branch that only repeats the condition of a guard is
already folded before, and counts as `conversion.foldedBranches`.

## Speculation

<!-- example: given nautilus::engine::NautilusEngine& engine -->
<!-- example-context
int64_t slowPath(int64_t x);
-->
```cpp
#include <nautilus/specialization/specialized_function.hpp>

struct Filter {
	ValueProfile<int32_t> op;
	ConditionProfile negative;
};
Filter filter; // outlives the function and does not move

auto f = makeSpecialized(engine, [&](val<int32_t> code, val<int64_t> x) -> val<int64_t> {
	code = filter.op.speculate(code);
	val<int64_t> result = 0;
	if (code == 0) {
		result = x + 1;
	} else if (code == 1) {
		result = x * 2;
	}
	if (filter.negative.branch(x < 0)) {
		result = invoke(slowPath, x);
	}
	return result;
});

f(1, 5); // a normal call, from any thread
```

`makeSpecialized` compiles the function to record its profiles. After `warmupCalls` calls it is compiled again, on a
background thread, while calls go on with the version there is. If `code` was always 1 and `x` never negative, that version is, in effect:

```text
if (code != 1) goto generic1;
if (x < 0) goto generic2;
return x * 2;
```

`generic1` and `generic2` are complete, unspecialized versions of the rest of the function. A failed guard is recorded in its
profile and counted. After `deoptimizationThreshold` failures the function is compiled once more, for what the profiles have
seen by then. Profiles only get more general, so this ends; `maxSpecializations` is a limit on top, after which the function
is compiled without speculation.

| `SpecializationOptions` | Default | |
|---|---|---|
| `warmupCalls` | 1000 | calls of the profiling version before the first specialization |
| `deoptimizationThreshold` | 16 | failed guards before a specialized version is replaced |
| `maxSpecializations` | 8 | specialized versions before the function becomes generic for good |
| `maxFailures` | 3 | failed compilations in a row before the function is compiled without speculation instead |
| `background` | true | `false`: the call that crosses a threshold compiles, and pays for it |
| `automatic` | true | `false`: only `specialize()` compiles, on the thread that calls it |
| `enabled` | true | `false`: one version, without profiles and guards |
| `name` | place of creation | in logs, events and the status |
| `listener`, `executor` | | see [In production](#in-production) |

A test or a benchmark that needs a certain version calls `waitForSpecialization()`, or sets `background` to `false`.

## Profiles

| Profile | In the function | Specialized code |
|---|---|---|
| `ValueProfile<T>` | `x = profile.speculate(x)` | if one value was seen: a guard, and `x` is that constant from here on |
| | `profile.dispatch(x, onValue, generic)` | up to four values seen: one case per value, each with the value as a native constant |
| `RangeProfile<T>` | `x = profile.speculate(x)` | a guard for the interval seen; behind it, `x` is as after `nautilus_assume_range` |
| `ConditionProfile` | `if (profile.branch(condition))` | if only one direction was taken: only that one, behind a guard |
| | `profile.eval(condition)` | the condition with its measured probability; no guard |
| `BranchProfile` | `profile.enter()`, first in a rare branch | the branch deoptimizes instead of flowing back into the fast path |
| `Assumption` | `if (assumption.isValid())` | a load and a guard; `invalidate()` from any thread switches to the other side |

The `T` of a `ValueProfile` is an integer, enum or pointer type, that of a `RangeProfile` an integer type; use
`ConditionProfile` for a `bool`.

**`dispatch`** is a polymorphic inline cache. `onValue` receives a native `T`, so ordinary C++ on it runs while tracing and
leaves nothing behind:

<!-- example-context
enum class Kind : int32_t { Add, Subtract };
val<int64_t> compileOperator(Kind k, val<int64_t> a, val<int64_t> b);
int64_t interpretOperator(Kind k, int64_t a, int64_t b);
ValueProfile<Kind> kinds;
extern val<Kind> kind;
extern val<int64_t> a, b;
-->
```cpp
val<int64_t> r = kinds.dispatch(
    kind, [&](Kind k) { return compileOperator(k, a, b); },            // k is a native constant
    [&](val<Kind>& k) { return invoke(interpretOperator, k, a, b); }); // any value
```

Both must compute the same for the same value. With a pointer to a function, `onValue` can `invoke` it directly, which turns an
indirect call into a direct one. With a pointer to an object, `onValue` can read the object while tracing; the object must then
live as long as the function and not change.

**`RangeProfile`** is for a value that varies but stays small, not negative or not zero: a divisor without its check for zero, an
`x % 8` that becomes a mask, a comparison that is always the same. The interval is rounded outward to 1, 0 and powers of two, so
that a growing counter does not fail a guard with every step.

**`Assumption`** is for a fact that the function does not compute but relies on, such as "this table has no nulls":

<!-- example: given Assumption& noNulls -->
```cpp
if (noNulls.isValid()) {
	// without null checks
} else {
	// with
}
// whoever inserts the first null: noNulls.invalidate();
```

Code that already asked goes on until it asks again. Invalidate *before* making the change, and wait for running calls if they
must not see it, as you would with any shared data. In a long loop, ask in every iteration.

## What happens when a guard fails

Truffle leaves the compiled code and continues in the interpreter with a rebuilt frame. Here the generic code is part of the same
compiled function. A `SpeculationScope` (`SpecializedFunction` puts one around the whole body) holds a flag that is a
[`static_val`](static-val.md): part of the identity of every traced operation. `deoptimize()` sets it, so tracing records what
follows as separate, unspecialized operations. There is no state to restore: a guard may fail in the middle of a loop or behind
a side effect, and the generic loop takes over in the same iteration.

The price is code size: every guard has a generic copy of what follows it, up to the end of the scope. The copies behind
different guards meet where they would be the same, and they are cold code that is not inlined into the fast path. To keep the
copy small, and to go back to specialized code behind it, open a scope around a part:

<!-- example-context
void process(val<int32_t> kind, val<int64_t> value);
-->
<!-- example: given ValueProfile<int32_t>& profile, val<int32_t*> kinds, val<int64_t*> values, val<int64_t> n -->
```cpp
for (val<int64_t> i = 0; i < n; i = i + 1) {
	SpeculationScope row; // a failed guard costs one row, not the rest of the loop
	process(profile.speculate(kinds[i]), values[i]);
}
```

Inside a [`region()`](region.md) a failed guard makes only its own branch generic, unless the body opens a scope itself.

The guards are native branches, so a function that speculates cannot use `If`, `While` or `For`
([control-flow.md](control-flow.md#one-kind-of-control-flow-per-function)).

## Several functions

The functions of a `SpecializedModule` are compiled together, share their profiles and are replaced together:

<!-- example: given nautilus::engine::NautilusEngine& engine -->
<!-- example-context
struct State;
struct Row;
void addRow(State* state, Row* row);
int64_t resultOf(State* state);
-->
```cpp
#include <nautilus/specialization/specialized_module.hpp>

SpecializedModule module(engine, {.name = "aggregate"});
module.registerFunction<void(val<State*>, val<Row*>)>("lift", [&](val<State*> s, val<Row*> r) { invoke(addRow, s, r); });
module.registerFunction<val<int64_t>(val<State*>)>("lower", [&](val<State*> s) { return invoke(resultOf, s); });
module.compile();
auto lift = module.getFunction<void(State*, Row*)>("lift"); // refers to the module; cheap to copy
```

The calls of all functions count towards `warmupCalls`. `SpecializedFunction` is a `SpecializedModule` with one function.

To manage the versions yourself, for example for a module with a name or with imports, create the context of a compilation. It
applies to what is compiled on this thread while it lives:

<!-- example: given nautilus::engine::NautilusModule& module, nautilus::engine::CompiledModule& compiled -->
```cpp
Deoptimizations failures; // outlives the module
{
	SpecializationContext context(SpecializationMode::Speculate, &failures);
	compiled = module.compile();
}
// later: if (failures.count > limit) compile again
```

The modes are `Profile` (record, assume nothing), `Speculate` and `Generic` (use the probabilities only). Without a context,
only `ConditionProfile` records.

## In production

**Switching it off and tuning it.** The options `specialization.enabled`, `.background`, `.warmupCalls`,
`.deoptimizationThreshold` and `.maxSpecializations` ([options.md](options.md)) win over the `SpecializationOptions` in the code
when they are set on the engine, so no build is needed:

```bash
NAUTILUS_OPTIONS="specialization.enabled=false" ./server          # one version, no profiles, no guards
NAUTILUS_OPTIONS="specialization.foldAssumptions=false" ./server  # keep them, but do not fold on what they say
```

**Threads.** By default all functions of the process share one background thread of a low priority. A process that specializes many
functions, or uses a slow backend, gives them an executor: `SpecializationExecutor::create(threads)`, or a class of its own that
hands the task to the thread pool of the application. In an engine with two tiers ([engine.md](engine.md)) only the tier-0 compilation
happens there; the promotion runs on the engine's workers as usual.

**Variants of the engine.** A two-tier engine specializes on its own as well: a function that becomes hot gets a variant for the
integer arguments that steered it ([engine.md](engine.md#specialized-variants)). It needs no code, sees only the arguments of a
call, and never traces again. With this plugin linked it also makes a variant for the sign that an argument had on every call,
folded by the same pass that folds `nautilus_assume_range`. A `SpecializedFunction` knows more (the values your profiles record
inside the function) and traces again for them; the two do not know of each other and can be used together.

**The function is traced on the thread that compiles.** With `background`, native state that the body reads while tracing (the
size of a table, a schema) is read while the application runs: it must not change, or be guarded as any data that two threads share.
If it is not, use `background = false` or call `specialize()` where it is safe.

**Failures.** A call never fails because a specialization did. A failed compilation is tried again after twice as many calls or
failed guards; after `maxFailures` in a row the function is compiled without speculation, and if that fails too, it stays with the
version it has. `lastError()` and the status have the message, and the log has a warning.

**Reports.** `status()` is a snapshot of the mode, the counters, the compile time, and what the running version relies on. Its
`toString()` answers most questions, above all which profile is not as stable as it was thought to be:

```
filter.cpp:40: specialized, 2 specializations, 17 failed guards, 3 versions in memory, 4.1 ms compiling
  relies on: value is 8 at filter.cpp:21
  relies on: condition is false at filter.cpp:24
  last failed guard: value is 3 at filter.cpp:20
```

The same lines go to the log at the level `debug`. `listener` is called after every compilation, for the metrics of the application.

**Memory.** A replaced version stays loaded, since a call may still run in it: at most `maxSpecializations` + 2 versions. When
no call is running, at the end of a query or between two batches, `releaseReplacedVersions()` frees them. A version takes the
memory of a compiled module; if there are many functions with many versions, call it.

**Shutting down.** The destructor waits for a compilation that is running and drops one that is queued. Destroy the function before
its profiles and before the engine.

**Choosing the numbers.** `warmupCalls` should cover what is typical for the workload: a function called per batch needs 10 to
100, one called per row thousands. Raise `deoptimizationThreshold` if a rare exception is not worth a new version: the generic part
handles it at the cost of a slower call.

## Rules and limits

- **Profiles are referred to by address.** They, the engine, and everything else the function captures by reference must outlive the
  function and must not move. Make a profile a member of the operator whose code it profiles.
- **One profile per place.** Two places that share a profile share what it has seen. In a loop over a `static_val`, use an array of
  profiles.
- **The function is traced once per version**, so its body must be repeatable, like that of any traced function. It may see other
  native state than the time before; that is a feature: read a table's size as a native value, and guard it with an `Assumption`.
  It is traced on the background thread unless `background` is `false`.
- **Native state must not leave a scope.** The `bool` that `branch()` returns may differ between the two versions, a `val` may not.
- **No on-stack replacement.** A call that is running stays in its version. A function that is called once and loops for an hour
  profiles for an hour: call it per batch.
- The interpreter (`engine.Compilation=false`) runs the plain function, without profiles.
- Compiled modules that contain profiles hold addresses of this process, so they are not portable.
