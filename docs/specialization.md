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

Link `nautilus-specialization` (`ENABLE_SPECIALIZATION_PLUGIN`, on by default). For the assumptions on the MLIR
backend, include `nautilus/specialization/plugin.hpp` in one file of the program.

- [Assumptions](#assumptions)
- [Speculation](#speculation)
- [Profiles](#profiles)
- [What happens when a guard fails](#what-happens-when-a-guard-fails)
- [Specializing by hand](#specializing-by-hand)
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

`nautilus_assume_noalias` only helps on `mlir`; the others drop it. The interpreter and the 0.3 pipeline
(`tracing.nirTracer=false`) run the hints as calls of an empty function.

If a result looks wrong, set `specialization.foldAssumptions=false` ([options.md](options.md)): if that fixes it, an assumption
does not hold. The [statistics](engine.md) of a compile count what was done: `specialization.assumptions`, `.foldedValues`,
`.foldedBranches`, `.uncheckedDivisions` and `.reducedDivisions`.

## Speculation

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

`makeSpecialized` compiles the function to record its profiles. After `warmupCalls` calls it is compiled again. If `code`
was always 1 and `x` never negative, that version is, in effect:

```cpp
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
| `automatic` | true | `false`: only `specialize()` compiles, for example on a thread of your own |

The call that crosses a threshold compiles, and pays for it; calls on other threads go on with the version there is. If the
compilation fails, the function keeps the version it has, and `lastError()` says why. `mode()`, `specializations()`,
`deoptimizations()` and `getStatistics()` tell what is going on.

## Profiles

| Profile | In the function | Specialized code |
|---|---|---|
| `ValueProfile<T>` | `x = profile.speculate(x)` | if one value was seen: a guard, and `x` is that constant from here on |
| | `profile.dispatch(x, onValue, generic)` | up to four values seen: one case per value, each with the value as a native constant |
| `ConditionProfile` | `if (profile.branch(condition))` | if only one direction was taken: only that one, behind a guard |
| | `profile.eval(condition)` | the condition with its measured probability; no guard |
| `BranchProfile` | `profile.enter()`, first in a rare branch | the branch deoptimizes instead of flowing back into the fast path |
| `Assumption` | `if (assumption.isValid())` | a load and a guard; `invalidate()` from any thread switches to the other side |

`T` is an integer or enum type; use `ConditionProfile` for a `bool`.

**`dispatch`** is a polymorphic inline cache. `onValue` receives a native `T`, so ordinary C++ on it runs while tracing and
leaves nothing behind:

```cpp
val<int64_t> r = kinds.dispatch(
    kind, [&](Kind k) { return compileOperator(k, a, b); },            // k is a native constant
    [&](val<Kind>& k) { return invoke(interpretOperator, k, a, b); }); // any value
```

Both must compute the same for the same value.

**`Assumption`** is for a fact that the function does not compute but relies on, such as "this table has no nulls":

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

```cpp
for (val<int64_t> i = 0; i < n; i = i + 1) {
	SpeculationScope row; // a failed guard costs one row, not the rest of the loop
	process(profile.speculate(kinds[i]), values[i]);
}
```

Inside a [`region()`](region.md) or an arm of an explicit construct ([control-flow.md](control-flow.md)) a failed guard makes
only its own branch generic, unless the body opens a scope itself.

## Specializing by hand

`SpecializedFunction` manages one function. For a module with several, create the context yourself; it applies to what is
compiled on this thread while it lives:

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

## Rules and limits

- **Profiles are referred to by address.** They, the engine, and everything else the function captures by reference must outlive the
  function and must not move. Make a profile a member of the operator whose code it profiles.
- **One profile per place.** Two places that share a profile share what it has seen. In a loop over a `static_val`, use an array of
  profiles.
- **The function is traced once per version**, so its body must be repeatable, like that of any traced function. It may see other
  native state than the time before; that is a feature: read a table's size as a native value, and guard it with an `Assumption`.
- **Native state must not leave a scope.** The `bool` that `branch()` returns may differ between the two versions, a `val` may not.
- **No on-stack replacement.** A call that is running stays in its version. A function that is called once and loops for an hour
  profiles for an hour: call it per batch.
- All versions stay loaded until the function is destroyed.
- The interpreter (`engine.Compilation=false`) runs the plain function, without profiles.
- Compiled modules that contain profiles hold addresses of this process, so they are not portable.
