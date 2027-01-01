# API Overview

The public headers of Nautilus on one page. Everything is in the namespace `nautilus`; the engine is in
`nautilus::engine`.

<!-- example: given int64_t* data, int64_t size -->
```cpp
#include <nautilus/Engine.hpp>
#include <nautilus/core.hpp>

using namespace nautilus;

val<int64_t> sum(val<int64_t*> values, val<int64_t> count) {
	val<int64_t> total = 0;
	for (val<int64_t> i = 0; i < count; i = i + 1) {
		total = total + values[i];
	}
	return total;
}

engine::Options options;
engine::NautilusEngine engine(options);
auto f = engine.registerFunction(sum);
int64_t result = f(data, size);
```

## Traced code

| Header | Content | Guide |
|---|---|---|
| `core.hpp` | the headers most traced functions need | |
| `val.hpp`, `val_ptr.hpp`, `val_enum.hpp`, `val_std.hpp` | `val<T>` for arithmetic types, `bool`, pointers, enums; objects with a destructor | [val-type](val-type.md), [pointers](pointers.md) |
| `static.hpp` | `static_val<T>`: values known while tracing | [static-val](static-val.md) |
| `control_flow.hpp` | `If`, `While`, `For`, `ForEach`: control flow that is traced once; `StaticFor`, `StaticForEach`: unrolled loops | [control-flow](control-flow.md#explicit-control-flow) |
| `select.hpp` | `select(condition, a, b)` without a branch | [control-flow](control-flow.md) |
| `region.hpp` | `region(...)`: parts of a function that are traced on their own | [region](region.md) |
| `function.hpp`, `effects.hpp` | `invoke(fn, args...)`, `invoke<no_throw, pure>(...)` | [functions](functions.md) |
| `nautilus_function.hpp` | `NautilusFunction`: a traced function that others call | [functions](functions.md#nautilusfunction) |
| `inline.hpp` (`nautilus::nautilus-inlining`) | `NAUTILUS_INLINE` | [functions](functions.md#nautilus_inline-macro) |
| `data.hpp` | `constData(table)` | [constant-data](constant-data.md) |
| `val_memcpy.hpp` | `memcpy` and similar on `val` pointers | [pointers](pointers.md) |

## Compiling and calling

| Header | Main classes |
|---|---|
| `Engine.hpp` | `NautilusEngine`: `registerFunction`, `createModule`, `waitForPromotions`, `setSymbolNamer`, `trimMemory` |
| `Module.hpp` | `NautilusModule`: `registerFunction`, `importFunction`, `setOption`, `setRuntimeBindings`, `compile`; `CompiledModule`: `getFunction<Signature>(name)`, `tier`, `promote`, `waitForPromotion`, `getStatistics`, `explain` |
| `options.hpp` | `Options`, `ModuleOptions`: `setOption(name, value)` |
| `CompilationStatistics.hpp` | the statistics of a compile, by name |
| `ModuleImage.hpp` | `saveModule`, `saveArtifact`, `inspectModule`, `loadModule` |
| `RuntimeBinding.hpp` | `RuntimeBindings::bind<T>(name, address)` |
| `Symbols.hpp` | `SymbolTable`, `SymbolNamer`, `SymbolResolver` |
| `exceptions/ArithmeticException.hpp` | thrown by integer division by zero and `MIN / -1` |

See [engine.md](engine.md) and [options.md](options.md).

## Other languages

`nautilus/c/engine.h`, `builder.h`, `image.h` and `ir.h` are the C API; see [c-api.md](c-api.md).

## Plugins

| Library | Header | Guide |
|---|---|---|
| `nautilus::nautilus-std` | `nautilus/std/cmath.h`, `string.h`, `vector.h`, … | [std-plugin](std-plugin.md) |
| `nautilus::nautilus-simd` | `nautilus/vector.hpp` | [simd](simd.md) |
| `nautilus::nautilus-builtin` | `nautilus/builtin/` | [builtin](builtin.md) |
| `nautilus::nautilus-gpu` | `nautilus/gpu/` | [gpu](gpu.md) |
| `nautilus::nautilus-cache` | `nautilus/cache/plugin.hpp` | [cache-plugin](cache-plugin.md) |
| `nautilus::nautilus-wasm` | `nautilus/wasm/wasm.hpp` | [wasm](wasm.md) |
