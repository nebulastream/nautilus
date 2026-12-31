# The val\<T\> Value Type System

<!-- examples: given val<int32_t> x, val<int32_t> threshold -->

## Overview

`val<T>` is the core abstraction of Nautilus. It is a template wrapper that makes C++ values traceable. When tracing is enabled, all operations on `val<T>` values are recorded, allowing the JIT compiler to analyze and optimize them. When tracing is disabled, `val<T>` acts as a transparent wrapper with minimal overhead, so the same code runs efficiently in both modes.

```cpp
#include "nautilus/val.hpp"

// This function works with both tracing enabled and disabled.
// When traced, the JIT compiler can optimize the generated code.
val<int32_t> compute(val<int32_t> x) {
    return x * 2 + 1;
}
```

## Supported Types

| Category | Types |
|----------|-------|
| **Signed integers** | `int8_t`, `int16_t`, `int32_t`, `int64_t` |
| **Unsigned integers** | `uint8_t`, `uint16_t`, `uint32_t`, `uint64_t` |
| **Character** | `char` (signed or unsigned, as on the platform) |
| **Floating-point** | `float`, `double` |
| **Boolean** | `bool` (specialized with probability tracking, see [Boolean Values](#boolean-values)) |
| **Pointers** | `T*` (see [pointers.md](pointers.md)) |
| **Enums** | any `enum` or `enum class` type (see [Enum Values](#enum-values)) |

## Creating Values

```cpp
val<int32_t> x = 5;           // from literal
val<int32_t> y;                // default initialized to 0
val<int32_t> z = x;            // copy
val<float> f = 3.14f;          // float literal
val<double> d = 2.718;         // double literal
```

## Arithmetic Operations

All standard arithmetic operators are supported for integer and floating-point types.

```cpp
val<int32_t> a = 10, b = 3;
auto sum  = a + b;     // 13
auto diff = a - b;     // 7
auto prod = a * b;     // 30
auto quot = a / b;     // 3
auto rem  = a % b;     // 1  (integral types only)
```

Unary operators are also available:

```cpp
val<int32_t> x = 5;
auto pos = +x;         // unary plus (integral promotion for small types)
auto neg = -x;         // unary negation: -5
auto inv = ~x;         // bitwise complement: -6 (integral types only)
```

As in C++, they promote small types to `int`: `-x` and `~x` of a `val<uint8_t>` are a `val<int>`, and so is `~b` of a
`val<bool>`. For the logical negation of a `val<bool>`, use `!b`.

## Comparison Operations

Comparisons return `val<bool>` and work across all arithmetic types.

```cpp
val<int32_t> x = 5, y = 10;
val<bool> eq = (x == y);   // false
val<bool> ne = (x != y);   // true
val<bool> lt = (x < y);    // true
val<bool> gt = (x > y);    // false
val<bool> le = (x <= y);   // true
val<bool> ge = (x >= y);   // false
```

## Bitwise Operations

Bitwise operators are available for integral types only.

```cpp
val<int32_t> a = 0xFF, b = 0x0F;
auto and_result = a & b;    // 0x0F
auto or_result  = a | b;    // 0xFF
auto xor_result = a ^ b;    // 0xF0
auto not_result = ~a;       // bitwise NOT
auto lshift     = a << 4;   // left shift
auto rshift     = a >> 4;   // right shift
```

## Increment and Decrement

Both prefix and postfix forms are supported.

```cpp
val<int32_t> x = 5;
x++;      // post-increment: x becomes 6
++x;      // pre-increment: x becomes 7
x--;      // post-decrement: x becomes 6
--x;      // pre-decrement: x becomes 5
```

## Compound Assignment

Compound assignment operators update the value in place.

```cpp
val<int32_t> x = 10;
x += 5;   // x = 15
x -= 3;   // x = 12
x *= 2;   // x = 24
x /= 4;   // x = 6
x %= 5;   // x = 1  (integral types only)
```

Bitwise compound assignment is also available for integral types:

```cpp
val<int32_t> x = 0xFF;
x &= 0x0F;    // x = 0x0F
x |= 0xF0;    // x = 0xFF
x ^= 0x0F;    // x = 0xF0
x <<= 4;      // left shift assign
x >>= 4;      // right shift assign
```

## Type Casting

Nautilus supports implicit widening conversions and explicit casts between compatible arithmetic types.

```cpp
// Implicit widening (safe, automatic)
val<int8_t> small = 42;
val<int64_t> big = small;        // implicit widening

// Explicit casting
val<float> f = 3.14f;
val<int32_t> i = static_cast<val<int32_t>>(f);   // float to int

val<int32_t> x = 100;
val<double> d = static_cast<val<double>>(x);      // int to double
```

When mixing types in arithmetic expressions, standard C++ promotion rules apply:

```cpp
val<int8_t> a = 10;
val<int32_t> b = 20;
auto result = a + b;   // result type follows C++ integer promotion rules
```

## Conditions

As in C++, a `val` of a number is a condition: it is true if it is not zero (NaN is true, `-0.0` is false).

```cpp
val<int32_t> n = 10, sum = 0;
while (n) {            // a traced branch on n != 0
    sum += n--;
}
val<bool> none = !sum;         // no branch
val<bool> both = sum && n;     // no branch: both operands are evaluated
```

The conversion to a native `bool` is explicit, and every one of them is a branch of the traced code: `if`, the loops,
`?:` and `static_cast<bool>`. The operators `!`, `&&` and `||` and the conversion to a `val<bool>` record none. A `val<T*>` has no
conversion to `bool`; compare it with `nullptr`.

## Boolean Values

`val<bool>` is a specialized template with additional features for branch prediction optimization.

```cpp
val<bool> a = true;
val<bool> b = false;
auto and_r = a && b;    // logical AND
auto or_r  = a || b;    // logical OR
auto not_r = !a;        // logical NOT
```

Equality and inequality comparisons are supported:

```cpp
val<bool> x = true, y = false;
val<bool> eq = (x == y);   // false
val<bool> ne = (x != y);   // true
```

### Short-circuit evaluation

By default `&&` and `||` of two `val`s evaluate both operands: they are overloads, and the trace holds an `and` or `or`
of two values. A guard such as `p != nullptr && *p > 3` then loads from the null pointer. With the option
`tracing.shortCircuit=true` the right operand is skipped as C++ does it, in compiled and in interpreted functions:

<!-- example: given val<int32_t*> p, val<int32_t> n, val<int32_t> total, val<int32_t> limit, val<int32_t> hits -->
```cpp
if (p != nullptr && *p > 3) {         // no load from a null pointer
    hits += 1;
}
if (n != 0 && total / n > limit) {    // no division by zero
    hits += 1;
}
val<bool> found = hits > 0 || *p == 0; // the result is a val<bool>
```

The operators are overloads, so C++ itself evaluates both operands while the function is traced. That only records the
operations of the right operand, and the tracer puts them under a branch on the left one. It does so in the pass that
reaches the operator: unlike an `if`, a `&&` or `||` adds no pass and no path to explore.

A right operand that is short, cannot fault and has no effect, such as `x > 1 && y < 5`, is not worth a branch. It is
evaluated whatever the left operand is, and the operator is an `and` or `or` of two values. Loads, calls, divisions,
assignments to variables and control flow in the right operand, or more than a handful of operations, make it a branch.
`tracing.shortCircuits` in the statistics counts those.

The operators are no native branches, so they work with `If`, `While` and `For`, and with
[`tracing.requireExplicitControlFlow`](control-flow.md#explicit-control-flow).

What to know:

- **The option changes what runs.** A right operand with an effect (a call, an assignment) that ran whatever the left
  operand was is skipped with it. That is why it is off by default.
- **Only operations on `val`s are skipped.** Plain C++ code in the right operand runs in any case: while the function is
  traced, and in every call of an interpreted one. There, the operations on `val`s in a skipped operand do nothing and
  give values without a meaning, and a native loop on them is ended at some point.
- **A plain C++ value on the left is a constant of the trace.** In `enabled && v`, with a `bool enabled`, C++ has
  evaluated `v` before the operator is called, and its operations run whatever `enabled` is.
- **A temporary object with a destructor cannot be in the right operand.** C++ destroys it after the operator, also where
  the compiled code skipped its construction: `p != nullptr && invoke(get, &val<Row>(p)) > 3` fails with
  [`NAUT-T011`](diagnostics.md) if `Row` has a destructor. Make the object before the condition or in an `If`. One that
  a function called in the operand makes and destroys is fine.
- A build without `ENABLE_TRACING` evaluates both operands.

### Probability Hints

`val<bool>` supports probability hints that the JIT compiler uses for branch prediction optimization. Setting accurate probabilities can improve generated code quality by placing the likely branch on the fast path.

```cpp
val<bool> condition = (x > threshold);
condition.setIsTrueProbability(0.95);  // hint: 95% likely true
```

| Probability | Scenario |
|-------------|----------|
| 0.0 - 0.2 | Very unlikely (error or exceptional cases) |
| 0.2 - 0.4 | Unlikely (uncommon cases) |
| 0.4 - 0.6 | Unknown / no hint (default is 0.5) |
| 0.6 - 0.8 | Likely (common cases) |
| 0.8 - 1.0 | Very likely (normal or expected cases) |

## Enum Values

Any `enum` or `enum class` type can be wrapped in `val<T>`.

```cpp
enum class Color { RED, GREEN, BLUE };

val<Color> c = Color::BLUE;
if (c == Color::BLUE) {
    // matched
}
```

Values of the same enum are compared with all six comparison operators, with an enumerator on either side. `select`, `val<E*>` (`*p`, `p[i]`), struct fields (`s.get(&S::color)`) and functions called with `invoke` accept enums like any other type. A default-constructed `val<E>` holds the value 0.

An enum converts to and from other types with `static_cast`:

<!-- example: continues -->

```cpp
val<Color> c = Color::GREEN;
val<int> underlying = static_cast<val<int>>(c);          // convert to underlying type
val<int64_t> wide = static_cast<val<int64_t>>(c);        // or to any other arithmetic type
val<Color> next = static_cast<val<Color>>(wide + 1);     // from an integer of any width
val<bool> last = c >= Color::BLUE;
```

An unscoped `enum` also has the integer operators, with the promotions of C++: for `enum Flags : uint8_t { READ = 1, WRITE = 2 }` and a `val<Flags> f`, `f | WRITE` is a `val<int>` and `f < 300` compares ints. The one difference to C++ is that only the conversion to the underlying type is implicit, for scoped and unscoped enums alike; every other one is a `static_cast`.

## Auto Return Type

Functions returning `val<T>` values can use `auto` as the return type. The result type follows standard C++ promotion rules.

```cpp
auto addValues(val<int8_t> x, val<int32_t> y) {
    return x + y;  // result type follows C++ promotion rules
}
```

## Mixing val\<T\> and Raw Values

Operators accept both `val<T>` and raw C++ values on either side. The raw value is automatically wrapped before the operation is traced.

```cpp
val<int32_t> x = 10;
auto a = x + 5;       // val<int32_t> + int
auto b = 5 + x;       // int + val<int32_t>
val<bool> c = (x == 42);  // val<int32_t> == int
```
