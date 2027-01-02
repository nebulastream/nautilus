# Control Flow

## Overview

Nautilus supports standard C++ control flow constructs. When conditions involve `val<bool>` values, both branches are traced and compiled into efficient machine code by the JIT compiler. This means you write ordinary C++ if-statements and loops, and Nautilus handles the tracing automatically.

## If Statements

A simple if-statement with a `val<bool>` condition traces the branch and the fall-through path.

```cpp
val<int32_t> ifThenCondition(val<int32_t> value) {
    val<int32_t> result = 1;
    if (value == 42) {
        result = result + 1;
    }
    return result + 42;
}
```

## If-Else

Both the true and false branches are traced and compiled.

```cpp
val<int32_t> ifThenElse(val<int32_t> value) {
    val<int32_t> result = 1;
    if (value == 42) {
        result = result + 1;
    } else {
        result = result + 42;
    }
    return result + 42;
}
```

## Nested If-Else

Branches can be nested to arbitrary depth.

```cpp
val<int32_t> nestedIf(val<int32_t> value, val<int32_t> x) {
    if (value == 42) {
        // first branch
    } else {
        if (x == 8) {
            // nested branch
        } else {
            x = x + 2;
        }
    }
    return x + 2;
}
```

## Else-If Chains

Else-if chains work as expected and are traced as a sequence of conditional branches.

```cpp
val<int32_t> elseIfChain(val<int32_t> x) {
    val<int32_t> result = 0;
    if (x == 1) {
        result = 10;
    } else if (x == 2) {
        result = 20;
    } else {
        result = 30;
    }
    return result;
}
```

## Logical Operators in Conditions

Conditions can use `||` (logical OR) and `&&` (logical AND) to combine `val<bool>` expressions. Both operands are
evaluated; with the option `tracing.shortCircuit` the right one is skipped as in C++, see
[val-type.md](val-type.md#short-circuit-evaluation).

### Logical OR

```cpp
val<int32_t> orCondition(val<int32_t> value) {
    val<int32_t> result = 1;
    if (value == 8 || value == 1) {
        result = result + 14;
    }
    return result;
}
```

### Logical AND

```cpp
val<int32_t> andCondition(val<int32_t> x, val<int32_t> y) {
    val<int32_t> result = 1;
    if (x == 8 && y == 1) {
        result = result + 14;
    }
    return result;
}
```

### Logical NOT

```cpp
val<int32_t> notCondition(val<int32_t> x) {
    val<int32_t> result = 0;
    if (!(x == 5)) {
        result = 1;
    }
    return result;
}
```

## Conditional Returns

Functions can return early from within a branch. The tracer records both the early return path and the fall-through path.

```cpp
val<int32_t> conditionalReturn(val<int32_t> value) {
    if (value == 42) {
        return 1;
    }
    return 120;
}
```

## Selecting a Value Without a Branch

`select(condition, a, b)` from `nautilus/select.hpp` is the conditional operator without control flow: it records one operation and no paths. Both operands are evaluated. As with `?:`, the result has the common type of the operands, one of which can be a literal, an element `p[i]` or `nullptr`.

```cpp
#include <nautilus/select.hpp>

val<int64_t> clampToZero(val<int64_t> x) {
    return select(x < 0, 0, x);
}
```

A native `c ? x : y` works where its value initializes a `val`. As an operand it does not, because it only picks which of
the two variables the operation refers to, and both paths share the operation. The compilation fails with `NAUT-T006`:

```cpp
val<int64_t> picked(val<bool> c, val<int64_t> x, val<int64_t> y) {
    // return 1 + (c ? x : y);      // NAUT-T006
    val<int64_t> value = c ? x : y; // a copy, or select(c, x, y)
    return 1 + value;
}
```

A literal can differ per path, as in `x + (c ? 5 : 11)`, but only where the operation that takes it is the first one after
the branch. The paths merge at the first operation they share, and a plain C++ value that differs between them behind that
point is not noticed: the compiled function uses the one of the first path on both. C++ does not say which operand of `+` is
evaluated first, so `x * 3 + (c ? 5 : 11)` may pick its literal before the multiplication. Initialize a `val` with the
literal, or use `select`:

```cpp
val<int64_t> scaled(val<bool> c, val<int64_t> x) {
    // return x * 3 + (c ? 5 : 11);  // may add 5 on both paths
    val<int64_t> offset = c ? 5 : 11; // or select(c, val<int64_t>(5), val<int64_t>(11))
    return x * 3 + offset;
}
```

The check does not see a reference such as `const auto& r = c ? x : y` that is used only in the body of a `region()`,
because that body is traced once.

## How It Works

When a `val<bool>` is converted to `bool` inside an if-statement, the tracer intercepts the conversion through `operator bool()`. The tracing system then uses symbolic execution to explore both branches of the conditional:

1. The true branch is executed and its operations are recorded.
2. The false branch is executed and its operations are recorded.
3. Both paths are merged back at the point after the if-statement.

The JIT compiler then generates efficient branch code from the traced paths. If probability hints have been set on the `val<bool>` condition (see [val-type.md](val-type.md#probability-hints)), the compiler can further optimize by placing the likely branch on the fast path.

## Explicit Control Flow

Native `if`, `for` and `while` over a `val<bool>` make the tracer run the function again to explore the other side of its
branches. One further pass explores the other sides of all branches in a row, but a pass ends where the function returns,
so branches with a `return` replay their prefix once per branch. `nautilus/control_flow.hpp` states the
same control flow explicitly, and the tracer records it in one pass:

```cpp
#include "nautilus/control_flow.hpp"

val<int64_t> clampedSum(val<int64_t*> data, val<int64_t> n, val<int64_t> limit) {
    val<int64_t> sum = 0;
    For(0, n, [&](val<int64_t> i) {
        If(data[i] < 0, [&] { Continue(); });
        sum = sum + data[i];
        If(sum > limit, [&] { Break(); });
    });
    return sum;
}
```

A function uses either these constructs or native control flow on `val`s, never both: see
[One kind of control flow per function](#one-kind-of-control-flow-per-function).

| Construct | Meaning |
|---|---|
| `If(c, then)`, `If(c, then, else)` | a branch; the arms are lambdas |
| `val<T> v = If(c, [&] { return a; }, [&] { return b; })` | the value form: only the taken arm is evaluated |
| `While(cond, body)` | `cond` returns a fresh `val<bool>` |
| `While(…, attributes)`, `For(…, attributes)`, `ForEach(…, attributes)` | the same loop with `LoopAttributes`, see below |
| `annotateLoop(attributes)` | the `LoopAttributes` of the native loop whose body it is called in, see below |
| `For(begin, end, body)`, `For(begin, end, step, body)` | a counted loop over `[begin, end)`; `body` gets the index, see below |
| `For(init, cond, step, body)` | the three-clause loop |
| `ForEach(range, body)` | a loop over the elements of a range; `body` gets the element, see below |
| `ForEach(first, last, body)` | the same over iterators; `body` gets the iterator |
| `StaticFor(begin, end, body)`, `StaticFor(begin, end, step, body)`, `StaticForEach(range, body)` | loops that are unrolled while tracing, see below |
| `Break()`, `Continue()` | leave the innermost explicit loop, or start its next iteration (all but `While` run the step first) |
| `Return(v)` | return `v` from the traced function; the function still needs its own `return` for C++ |

**The type of the index.** The bounds and the step of a counted loop are numbers of C++, `val`s, elements `p[i]` or
`static_val`s. The index is a `val` of their common type, in which C++ would compare them:

<!-- example: given uint64_t size, val<int64_t> n, val<uint64_t> sum, val<int64_t> total -->
```cpp
For(0, 2 * size, [&](val<uint64_t> i) { sum = sum + i; });  // int and uint64_t: a val<uint64_t>
For(0, n, 2, [&](val<int64_t> i) { total = total + i; });   // int and val<int64_t>: a val<int64_t>
```

As in C++, a small type becomes an `int` next to a literal (`For(0, val<uint8_t>(9), ...)` counts in a `val<int>`), and a
negative bound next to an unsigned one is a large number.

**Ranges.** `ForEach` is the range-based `for` without the traced branch per iteration. The range has `begin()` and
`end()`, as members or as functions found by their argument, and its iterators have `*`, `++` and a `!=` that returns a
`val<bool>`. The end can have a type of its own. The vector of the [std plugin](std-plugin.md) is such a range:

<!-- example: given val<std::vector<int64_t>>& values -->
```cpp
#include <nautilus/std/vector.h>

val<int64_t> sum = 0;
ForEach(values, [&](val<int64_t> value) {
    If(value < 0, [&] { Continue(); });
    sum = sum + value;
});
```

With two iterators the body gets the iterator instead of the element, for a loop that starts at a saved position or keeps
the position of an element. The loop advances a copy of the first iterator, and takes the end once:

<!-- example: given val<std::vector<int64_t>>& values -->
```cpp
val<int64_t> duplicates = 0;
ForEach(values.begin(), values.end(), [&](auto& first) {
    auto next = first;
    ++next;
    ForEach(next, values.end(), [&](auto& second) { If(*first == *second, [&] { duplicates = duplicates + 1; }); });
});
```

A range whose `!=` returns a `bool`, such as a `std::vector<val<T>>`, has a length that is known while tracing. `ForEach`
does not compile for it: use `StaticForEach`.

**Unrolled loops.** `StaticFor` and `StaticForEach` are for a number of iterations that C++ knows while the function is
traced, such as the columns of a schema. The compiled code has the iterations one after the other, without a loop:

<!-- example: given val<int64_t*> row, val<int64_t> sum -->
```cpp
struct Field {
    int64_t offset;
    bool nullable;
};
std::vector<Field> fields {{0, false}, {2, true}};

StaticForEach(fields, [&](const Field& field) {
    val<int64_t> value = row[field.offset];
    if (field.nullable) {                     // decided while tracing
        If(value < 0, [&] { Continue(); });   // goes on with the next field
    }
    sum = sum + value;
});
StaticFor(0, fields.size(), [&](size_t i) { sum = sum + row[i]; });
```

The body of `StaticFor` gets the index as an integer of C++. Its bounds and step are such integers or `static_val`s, and
the step is greater than 0. The body of `StaticForEach` gets the element, as in `for (auto&& element : range)`.

They compute what a native loop over a [`static_val` or `static_iterable`](static-val.md) computes, which needs no lambda.
They differ in this:

- `Break()` and `Continue()` leave the unrolled loop or the iteration. In a native loop they belong to the explicit loop
  around it, and C++ `break` and `continue` cannot be used in the arm of an `If`.
- They are explicit control flow, so a native `if` on a `val` in the same function is an error. With native control flow,
  use the native loop.
- An iteration is a scope of its own, so a `val` that is created in the body cannot outlive it (`NAUT-T004`). To collect
  `val`s in a container, use the native loop.

They take no `LoopAttributes`: there is no loop left that these could speak about.

**Loop attributes.** `While`, `ForEach` and every `For` take a `LoopAttributes` as their last argument: what you know about the
loop, or want for it, that the compiler cannot find in the loop itself. Without it only the options of the engine say
such things, for every loop of a module at once.

<!-- example: given val<int32_t*> in, val<int32_t*> lookup, val<int32_t*> out, val<int64_t> n -->
```cpp
For(val<int64_t>(0), n, [&](val<int64_t> i) { out[i] = lookup[in[i]]; },
    LoopAttributes {.vectorize = LoopAttributes::Vectorize::Enable, .noOverlap = true});
```

| Attribute | Meaning | Read by |
|---|---|---|
| `vectorize = Vectorize::Enable` | make vector code of this loop where that is possible, also without `simd.vectorize` | the vectorizer of the SIMD plugin ([Vectorization](vectorization.md)); the `mlir` backend passes it to LLVM for a loop that the plugin did not vectorize |
| `vectorize = Vectorize::Disable` | keep this loop scalar | the same two |
| `noOverlap = true` | a **promise**: no memory that the loop writes overlaps other memory that the loop reads or writes, except where one iteration reads and writes the same address | the vectorizer, as `simd.vectorize.noOverlap` for this loop |
| `unroll = n` | `n` copies of the body per step of the compiled loop; 1 keeps the loop as it is, 0 (the default) leaves it to the compiler | the `mlir` backend |

`vectorize` and `unroll` are wishes: they change how fast the loop runs, never what it computes, and a compiler that
cannot follow one ignores it. `noOverlap` is a promise: a loop that does not keep it computes wrong results once it is
vectorized. The attributes are recorded with the loop in the IR (`loop(vectorize, nooverlap)` after the label of its
header in a dump), are part of what the code cache keys on, and do not change how the loop is traced.

**Attributes of a native loop.** A native `for`, `while` or `do` has no argument that could take them: the tracer finds
such a loop, it is not told about it. `annotateLoop` says them from inside the body:

<!-- example: given val<int32_t*> in, val<int32_t*> lookup, val<int32_t*> out, val<int64_t> n -->
```cpp
for (val<int64_t> i = 0; i < n; i = i + 1) {
    annotateLoop({.vectorize = LoopAttributes::Vectorize::Enable, .noOverlap = true});
    out[i] = lookup[in[i]];
}
```

The attributes mean what they mean on a `For`, and the same compilers read them. They go to the innermost loop of the
compiled function that the call is in, so where the call stands matters:

- Call it first in the body. A place from which every path leaves the loop, such as in front of a `break` or a
  `return`, is not part of that loop: a call there speaks about the loop around it, or about none.
- A loop over a `static_val` (`for (static_val<int> k = 0; k < 4; ++k)`) is unrolled while it is traced and is no loop
  of the compiled function. A call in it speaks about the loop of `val`s around it.
- In the body of a `For` or `While` the call adds to the attributes of that loop. Where two speak about one loop, the
  later one decides `vectorize` and `unroll` if it gives them, and a promise stays once it is made.
- Outside every loop the call says nothing, as it does in a function that runs without being compiled.

**Constant conditions.** What C++ knows while the function is traced, such as whether a column can have nulls, is a
`bool`. It can stand in the condition, without an `if` around the construct:

<!-- example: given bool nullable, val<bool> null, val<int64_t> value, val<int64_t> sum, val<int64_t> nulls -->
```cpp
If(nullable && null, [&] { nulls = nulls + 1; }, [&] { sum = sum + value; });
```

If `nullable` is false, the condition is constant and the compiled code has only the second arm, without a branch. If it
is true, the `If` is one on `null`. This holds for every condition that is constant in the trace, also one that is kept
in a `val<bool>`. Both arms are traced first, so an arm that cannot be traced, or a large one that is rarely needed, is
still worth an `if` on the `bool`.

**Tracing.** A function with explicit constructs is run once, whatever its branches are. `tracing.iterations` counts one
pass for the function and one per arm, header and body, and `tracing.replayedOperations` is 0. From the first construct on
the tracer takes a snapshot per construct and region (`tracing.snapshots`) and none per operation.

**Early exits are function calls.** C++ `break` and `return` cannot leave the function or a loop from inside a lambda:

| In a lambda | Effect |
|---|---|
| `Break()`, `Continue()`, `Return(v)` | leave the loop, the iteration or the function; the code after them does not run |
| `return;` in an arm | ends the arm; the code after the `If` runs |
| `return;` in a loop body, outside an arm | ends the iteration, as `Continue()` does |
| `return v;` in a loop body, or in the arm of an `If` without `else` | does not compile; use `Return(v)` |
| `return v;` in both arms of an `If` whose result is not used | a compiler warning; use `Return(v)` |

- An exit unwinds the lambda with a private C++ exception, in every mode. So a lambda that calls one must not be
  `noexcept`, and a `catch (...)` around it must rethrow. The exception costs about 2 µs when the exit is traced, nothing
  in the compiled code.
- `Return(v)` leaves the function that the engine runs or the enclosing `NautilusFunction`, also from a plain C++ helper
  that they call. `v` must have the type the function returns: it is not converted, `Return(val<int32_t>(0))` in a
  function that returns `val<int64_t>` is an error (`NAUT-T005`).
- The owned values (`val<std::string>`, any class type with a destructor) between the exit and its target are destroyed on
  the exit path, as native `break` would do.
- An exit cannot leave a `region()` body, and `Break()` and `Continue()` need an enclosing explicit loop.
- If every path through an `If` leaves, the code after the `If` is unreachable: it does not run either.

**Values leave a construct through `val`s declared outside it**, as with `region()`: a `val` created inside an arm or a
body must not outlive it. This includes the elements of a `std::vector<val<T>>` that grows in there: the vector moves
them, and a moved `val` is a new one, created in the body (`NAUT-T004`). `reserve` the capacity before the construct, or
let the vector grow outside it.

**Without tracing** (`engine.compilation=false`) the lambdas run natively, and the exits work the same way.

**Generating constructs in a host loop.** Make the loop variable a `static_val`, so the operations of different
iterations get different snapshots (as for any unrolled code).

### One kind of control flow per function

The first native branch on a `val`, or the first `If`, `While`, `For` or `Return`, decides for the whole function. One of
the other kind fails the compilation with a `RuntimeException`, whose message has the code `NAUT-T010` and, with debug
information, the lines of both:

<!-- example: given engine::NautilusEngine& engine -->
```cpp
auto mixed = engine.registerFunction(+[](val<int64_t> x) -> val<int64_t> {
    val<int64_t> r = 0;
    If(x > 0, [&] { r = 1; });
    if (x > 100) { // NAUT-T010: the function uses If, so write If(x > 100, ...)
        r = 2;
    }
    return r;
});
```

The two are traced in different ways. Native branches are explored by running the function again, and constructs are
recorded as they run. In one function neither of them keeps what it is good for, and how often which part of the code runs
is hard to tell.

- `if`, `while`, `for`, `?:` and `static_cast<bool>` on a `val` are native branches. `&&`, `||` and `!` of `val`s and
  `select` are not: they work in both kinds of functions, and so do `region()`, loops over a `static_val` and branches on
  plain C++ values.
- The body of a `region()`, the lambdas of a construct and every plain C++ function that is called are part of the function
  that is traced. This includes library code. The value profiles of the specialization plugin and the parallel loops of
  the GPU plugin branch natively, so they cannot be used in a function with constructs.
- A `NautilusFunction` is traced on its own and decides for itself. It is the way to call code of the other kind, and the
  inlining passes can remove the call:

```cpp
#include "nautilus/nautilus_function.hpp"

val<int64_t> countBits(val<int64_t> x) { // native
    val<int64_t> bits = 0;
    while (x != 0) {
        x = x & (x - 1);
        bits = bits + 1;
    }
    return bits;
}

val<int64_t> sumOfBits(val<int64_t*> data, val<int64_t> n) { // explicit
    static auto count = NautilusFunction {"countBits", countBits};
    val<int64_t> sum = 0;
    For(val<int64_t>(0), n, [&](val<int64_t> i) { sum = sum + count(data[i]); });
    return sum;
}
```

- A native loop around a construct is an error too, although it need not convert anything: `while (true) { If(done, [&] {
  Return(x); }); }`, or a plain `int` loop. Use `While` or `For`, or a `static_val` as the loop variable to unroll.
- The tracer finds a plain C++ loop that repeats operations (`NAUT-T001`) by their snapshots. Behind the first construct
  there are none: such a loop is unrolled, and only one that goes on for about a million operations is found.
- The check is part of tracing. An interpreted function (`engine.compilation=false`) and a module that the cache finds by
  its `engine.cache.key` are not traced and not checked.

### Requiring explicit control flow

The option `tracing.requireExplicitControlFlow=true` decides for every function of a module before it is traced: the first
native branch fails the compilation with `NAUT-T010`, also in a function that has no construct.

<!-- example: given engine::NautilusEngine& engine -->
```cpp
auto module = engine.createModule();
module.setOption("tracing.requireExplicitControlFlow", true);
module.registerFunction<val<int64_t>(val<int64_t>)>("f", [](val<int64_t> x) {
    if (x > 0) { // NAUT-T010: use If(x > 0, ...)
        x = x + 1;
    }
    return x;
});
auto compiled = module.compile(); // throws
```

The functions that the module calls (`NautilusFunction`) are traced with it and checked too. The operations in front of the
first construct, and functions without any control flow, are then recorded without snapshots as well.

### A build with explicit control flow only

With the CMake option `ENABLE_IMPLICIT_TRACING=OFF`, Nautilus has no support for native branches at all. The compiler
then finds them, not `NAUT-T010`: `val<bool>` has no conversion to `bool`, so `if (x > 0)` on a `val` does not compile.
`If`, `While`, `For`, `select`, `&&`, `||` and `!` work as before, and so do loops over C++ values such as a `static_val`.

The tracer is built without the part that explores branches. Use the option for a library whose functions all come from
the [C API](c-api.md), which has explicit control flow anyway, or for a code base that does not want native branches.
Code in headers has to follow the rule too. The [specialization](specialization.md) and [GPU](gpu.md) plugins
branch natively, so they are not available in such a build. The options `tracing.continueAfterMerge`,
`tracing.unwindPausedPasses`, `tracing.checkOperands` and `tracing.checkPaths` have no effect.
