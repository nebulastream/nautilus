# Migrating from 0.3 to 0.4

Code that uses `val<T>`, `static_val`, `region()`, `invoke`, the engine and modules compiles unchanged, except where it
uses a `val<bool>` as a C++ `bool` outside a condition. What else needs a look is code that relied on undefined arithmetic, that names the `bc` backend, that uses the GPU plugin, or that implements a
plugin.

## At a glance

| If your code … | Do this |
|---|---|
| converts a `val<bool>` to `bool` outside a condition | keep the `val<bool>`, see [Conditions](#conditions) |
| divides integers by a value that can be 0 | expect `nautilus::ArithmeticException`, see [Arithmetic](#arithmetic) |
| shifts by the width of the type or more | expect the masked result |
| converts out-of-range floats to integers | expect the nearest representable value; NaN gives 0 |
| uses `-x` or `~x` on 8- or 16-bit types, or `~b` on a `val<bool>` | expect a `val<int>`, see [Types of operators](#types-of-operators) |
| combines an array element with a value of a wider type (`ints[i] /= 1.5`) | expect the C++ result, see [Types of operators](#types-of-operators) |
| sets `engine.backend=bc`, `ENABLE_BC_BACKEND` or a `bc.*` option | use `tbc` |
| sets `engine.tiered.backgroundPromotion` | use `engine.tiered.promotion` |
| waits for tier 1 after `compile()` (`waitForPromotion()`, a benchmark of optimized code) | functions are promoted when they are hot: set `engine.tiered.promotion=eager` or call `promote()` first, see [engine.md](engine.md#policy) |
| is built with `ENABLE_SHORT_CIRCUIT_BOOL` | set the option `tracing.shortCircuit=true`, see [Short-circuit evaluation](#short-circuit-evaluation) |
| parses trace or IR dumps | the text format is new, see [graphs.md](graphs.md) |
| writes GPU kernels | on a host without a GPU, set `gpu.device=cpu`; the launch then runs the whole grid, not one thread; see [gpu.md, "Coming from 0.3"](gpu.md#coming-from-03) |
| uses `val_base` | use `val_view` or `any_val`, see [Vals behind val_base](#vals-behind-val_base) |
| moves a `val<S>` of a struct that is not trivially copyable | expect the move of C++, see [Moved structs](#moved-structs) |
| registers intrinsics or IR passes | see [Plugins](#plugins) |
| compiles traced code without the CMake target `nautilus::nautilus` | add the flags in [tracing.md](tracing.md#compiler-flags) |

## Conditions

`val<bool>` no longer converts to `bool` implicitly. Conditions (`if`, `while`, `for`, `!`, `&&`, `||`, `?:`) work as before.
`bool larger = x > y;` does not compile any more. Keep the `val<bool>`, or ask for the branch:

<!-- example: given val<int> x, val<int> y, val<int64_t> count -->
```cpp
val<bool> larger = x > y;                 // almost always what was meant
bool branch = static_cast<bool>(x > y);   // a traced branch, as in 0.3
val<int64_t> newCount = count + larger;   // new: 1 or 0, without a branch
```

With GCC, the same holds for assertions of Catch2: write `REQUIRE(static_cast<bool>(a == b))`.

The conversion is a traced branch, and the trace does not see the C++ `bool` that it gives. After the paths of the branch
meet, a second use of the `bool` followed only one of them. A `val<bool>` can be used any number of times.

## Moved structs

A move of a `val<S>` calls the move constructor or move assignment of `S`, or its copy if it has none, and the source is
destroyed at the end of its scope. In 0.3 the target took over the storage of the source, and the constructor of `S` was
not called. That was wrong whenever the trace could not see who owned the storage: a move on one side of a branch, or out
of the body of a loop.

- Constructors and destructors with side effects run once more per move, as in C++.
- A struct that can be neither moved nor copied cannot be returned by name or stored in a `std::vector<val<S>>` any more.
  Use a `val<S*>`, or pass a reference to the `val<S>`.

## Short-circuit evaluation

The CMake option `ENABLE_SHORT_CIRCUIT_BOOL` does not exist any more, and CMake warns that it is unused. Set
`tracing.shortCircuit=true` on the engine or the module instead:

<!-- example: given engine::Options options -->
```cpp
options.setOption("tracing.shortCircuit", true);
```

`a && b` is a `val<bool>` in every build, and can be kept. Two things differ from the operators of C++: plain C++ code in
the right operand always runs, and `nativeBool && v` evaluates `v`. See
[val-type.md](val-type.md#short-circuit-evaluation).

## Vals behind `val_base`

`val<T>` has no virtual functions any more, which made every `val` 8 bytes larger. The queries (`getType()`, `isInteger()`, …)
are still members of each `val<T>`. For vals of several types behind one, include `nautilus/any_val.hpp`:

| 0.3 | 0.4 |
|---|---|
| `const val_base&`, `const val_base*` | `val_view`, passed by value |
| `std::unique_ptr<val_base>` | `any_val` |
| `std::make_unique<val<int32_t>>(3)` | `any_val(std::in_place_type<val<int32_t>>, 3)` |
| `isa<val<int32_t>>(p)`, `dyn_cast<val<int32_t>>(p)` | the same, with a `val_view` or an `any_val` |
| `class val<MyType> : public val_base` with `override` | `class val<MyType> : public val_queries<val<MyType>>` with a `getType()` |

```cpp
#include <nautilus/any_val.hpp>

val<double> sumOf(const std::vector<any_val>& row) {
	val<double> sum = 0;
	for (const auto& column : row) {
		if (const auto* integer = dyn_cast<val<int32_t>>(column)) {
			sum += *integer;
		} else if (const auto* number = dyn_cast<val<double>>(column)) {
			sum += *number;
		}
	}
	return sum;
}
```

## Arithmetic

These cases were undefined in 0.3: the result depended on the backend, and a division by zero could kill the process. Now
every backend gives the same result.

| Operation | 0.4 |
|---|---|
| `a / b`, `a % b` with `b == 0` | throws `nautilus::ArithmeticException` |
| `MIN / -1`, `MIN % -1` (signed) | throws `nautilus::ArithmeticException` |
| `a << n`, `a >> n` | `n` is masked to the width of the promoted type: `x << 32` is `x` for a 32-bit `x` |
| float to integer | saturates; NaN gives 0 |
| floating-point arithmetic | IEEE, never reordered |

<!-- example: given engine::CompiledFunction<int64_t(int64_t, int64_t)>& average, int64_t sum, int64_t count, int64_t result -->
```cpp
#include <nautilus/exceptions/ArithmeticException.hpp>

try {
	result = average(sum, count);
} catch (const nautilus::ArithmeticException&) {
	result = 0;
}
```

The exception passes through the compiled function and runs the destructors of its `val` objects, like one thrown by an
`invoke`d function. A divisor that is a constant other than 0 and -1 needs no check. To avoid the exception, test the
divisor in the traced code.

**Interpreted mode is different.** With `engine.compilation=false` the operators are those of C++, so the cases above are
still undefined there. A division by zero ends the process on x86-64.

### Types of operators

Some operators computed in another type than C++. Now they convert their operands as C++ does.

| Expression | 0.3 | 0.4 |
|---|---|---|
| `-x`, `~x` on 8- and 16-bit integers | the type of `x`: `-val<uint8_t>(42)` was 214, `~val<uint16_t>(0)` was 65535 | `val<int>`: -42, -1 |
| `~b` on a `val<bool>` | a `val<bool>` | `val<int>`: -1 or -2, both of which are true as a condition; use `!b` |
| `ints[i] /= y`, for a `y` of a wider or floating-point type | converted `y` to the element type first: `9 /= 1.5` was 9 | converts the result: 6 |
| `bytes[i] + 300`, `bytes[i] < 300` | converted 300 to the element type with GCC, did not compile with Clang | computed as `int` |
| `val<char>` where `char` is unsigned (AArch64 Linux) | signed | unsigned |

To keep the narrow type, assign to it: `val<uint16_t> inverse = ~x;`.

## Options

| 0.3 | 0.4 |
|---|---|
| `engine.Compilation` | `engine.compilation`; the old name still works |
| `engine.tiered.backgroundPromotion=true` / `false` | nothing (the default, which now promotes a function when it is hot; `engine.tiered.promotion=eager` promotes the module at once as 0.3 did) / `engine.backend=<tier-1 backend>`; the old name still works |
| `engine.Blob.CacheDir`, `engine.Blob.CacheKey` | `engine.cache.directory`, `engine.cache.key` ([cache plugin](cache-plugin.md)); the old names still work |
| `engine.backend=bc`, `bc.*` | `engine.backend=tbc`; `bc` fails with an error that says so |
| `tbc.mode=interp` by default | `tbc.mode=auto`: `tbc` runs machine code where the build and the system support it; set `interp` to interpret always |
| `engine.backend=cuda`, `metal` | `gpu.device=cuda`, `metal`; the old values still work |
| `dump.after_tracing`, `dump.after_ir_creation` | `dump.after_nir_tracing`, `dump.after_nir_conversion`; the old names have no effect |
| `ir.disable*`, `ir.enableLocalCSE`, `tbc.registerAllocator`, `tbc.coalescing`, `tbc.superinstructions`, `tbc.immediates` | gone, with the passes they switched; [options.md](options.md#removed-options) |

Old names that still work stay through 0.4.x. The engine logs a warning once for a removed option.
[options.md](options.md) lists every option.

The pipeline of 0.3 is gone. If a function behaves differently in 0.4 and it is none of the changes above, compare it with
`engine.compilation=false`, which runs it without tracing, and report the difference.

## Build

- `ENABLE_BC_BACKEND` is ignored with a deprecation message. `ENABLE_BC_LIBFFI` is now `ENABLE_FFI_CLOSURES`.
- New options: `ENABLE_C_API_PLUGIN` (on), `ENABLE_CACHE_PLUGIN` (off), `ENABLE_WASM_PLUGIN` (off), `ENABLE_C_API_SHARED_LIBRARY` (off), `ENABLE_IMPLICIT_TRACING` (on).
- The minimum compilers are Clang 19 and GCC 14.

## Plugins

The plugin API was internal in 0.3 and has no compatibility layer.

- **Integers have no sign in the IR.** Switch on the width, and take the signedness from the operation: `div`, `rem`, `shr`,
  the comparisons and the widening casts have a signed and an unsigned form.
- **`IntrinsicRegistry`, `MLIRIntrinsicPlugin` and `AsmJitIntrinsicPlugin` are replaced** by the extension registry. An
  intrinsic has a name and a version (`std.sin@1`), the native function as its fallback, and optional handlers per backend.
  A backend without a handler calls the fallback, so a plugin works on every backend from the start.
- **`IRGraph`, `ir::Operation` and the IR passes are replaced** by NIR (`nautilus/src/nautilus/nir/AGENTS.md`) and pass
  hooks.
- **A value type of a plugin is an SSA value.** `val<vec<T>>` and `val<__int128>` were addresses in a buffer; they are now
  extension types (`simd.vec`, `builtin.i128`), and their operations are folded and merged like those of the core.
- `.claude/skills/extension-plugin/SKILL.md` is the checklist for a plugin. `plugins/std` is an example with intrinsics,
  `plugins/builtin` one with a type and operations, `plugins/simd` one with passes and lowerings to registers.

## Worth adopting

None of this is needed to migrate.

| Feature | Helps when |
|---|---|
| [Explicit control flow](control-flow.md#explicit-control-flow) `If`, `While`, `For`, `ForEach`, `StaticFor` | tracing takes long: each body is traced once. A function uses them for all of its control flow or not at all |
| [Declared effects](functions.md#declaring-what-a-callee-does) `invoke<no_throw>(f, x)` | a callee never throws but is not `noexcept` |
| [Constant data](constant-data.md) `constData(table)` | the code reads lookup tables |
| [Runtime bindings](engine.md#runtime-bindings) | the code captures addresses of operator state |
| [Saved modules](engine.md#saving-loading-and-reusing-modules), [cache plugin](cache-plugin.md) | the same queries are compiled again |
| [Named modules](engine.md#named-modules-and-imports) | modules share functions |
| [Diagnostics](diagnostics.md) `engine.diagnostics=text` | you want to know why a trace is large |
| [C API](c-api.md) | another language drives Nautilus |
