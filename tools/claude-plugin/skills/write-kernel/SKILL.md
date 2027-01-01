---
name: write-kernel
description: Write a C++ function that Nautilus traces and compiles (`val<T>`, `static_val`, `invoke`, explicit control flow). Use when asked to write a traced kernel, a query operator or a JIT-compiled function with Nautilus, or to turn native C++ into one.
---

# Write a traced function

A traced function runs once per path at compile time. Operations on `val<T>` are recorded; everything else runs right
then and is gone from the compiled code. Decide for each value which of the two it is.

| Value | Write |
|---|---|
| known only when the compiled code runs | `val<T>` |
| known now, and it steers which code is generated (a schema, a column count) | plain C++, or `static_val<T>` if it is a loop counter |
| a lookup table that never changes | `constData(table)` |
| state that belongs to the application (hash table, counters) | a parameter `val<T*>`, or a runtime binding |

## Rules

1. **Loops.** `for (val<int> i = 0; i < n; i = i + 1)` is a loop in the compiled code. `for (static_val<int> i = 0; i < 4; ++i)`
   is unrolled. A plain `int` counter around `val` operations fails with `NAUT-T001`.
2. **One kind of control flow.** Native `if`, `for` and `while` on `val`s make the tracer run the function again. For more
   than a few branches use `If(c, [&] { ... }, [&] { ... })`, `While` and `For` from `nautilus/control_flow.hpp`, which are
   traced once. A function uses one or the other: both in one function, its helpers and regions included, fail with
   `NAUT-T010`. A `NautilusFunction` that it calls decides for itself. Leave them with `Break()`, `Continue()`, `Return(v)`, not with
   `break` or `return`. `StaticFor` and `StaticForEach` are their unrolled loops.
3. **Small choices.** `select(c, a, b)` has no branch, and evaluates both sides.
4. **Native calls.** `invoke(fn, args...)`. If `fn` cannot throw, make it `noexcept` or use `invoke<no_throw>(fn, ...)`; the
   call gets cheaper. `invoke<pure, no_throw>` lets the compiler merge and hoist it. A wrong declaration is undefined
   behavior; test with `engine.checkDeclarations=true`.
5. **Scopes.** A `val` created in a `region()` or in a lambda of `If`, `While` or `For` must not outlive it. Declare it
   outside and assign to it inside.
6. **No side effects at trace time.** The function body runs several times while tracing. Do not count, log or push into
   containers in it.
7. **Division.** Integer division by zero throws `nautilus::ArithmeticException`. Test the divisor if that is not wanted.

## Example

```cpp
#include <nautilus/Engine.hpp>
#include <nautilus/control_flow.hpp>
#include <nautilus/core.hpp>

using namespace nautilus;

val<int64_t> sumPositive(val<int64_t*> values, val<int64_t> count) {
	val<int64_t> sum = 0;
	For(0, count, [&](val<int64_t> i) {
		val<int64_t> v = values[i];
		If(v > 0, [&] { sum = sum + v; });
	});
	return sum;
}

engine::Options options;
engine::NautilusEngine engine(options);
auto f = engine.registerFunction(sumPositive);
```

## Check it

1. Run it with `engine.compilation=false` (plain C++, easy to debug) and with the default options, and compare results.
2. Compile once with `engine.diagnostics=text`. Follow the hint of any `NAUT-T` code (skill `debug-trace`).
3. For code that matters, review it with the skill `nautilus-review`.
