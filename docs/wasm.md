# WebAssembly

The WebAssembly plugin turns a compiled module into a WebAssembly module: a binary that computes in a browser, in
Node.js or in another WebAssembly engine what the traced functions compute here. It is off by default; build it with
`-DENABLE_WASM_PLUGIN=ON` and link `nautilus::nautilus-wasm`.

It is not a backend: this process does not run the binary, and compiling for this process works as before.

<!-- example: given int64_t (*hashFunction)(int64_t), val<int64_t> (*query)(val<int64_t*>, val<int64_t>) -->
```cpp
#include <nautilus/Engine.hpp>
#include <nautilus/Symbols.hpp>
#include <nautilus/wasm/wasm.hpp>

SymbolTable symbols;
symbols.add("hash", hashFunction);                   // a native function that `query` calls

engine::NautilusEngine engine;
auto module = engine.createModule();
module.registerFunction("query", query);
auto compiled = module.compile();

wasm::Module binary = wasm::compileModule(compiled, symbols.namer());
// binary.bytes is the WebAssembly module, binary.imports what its host has to supply
std::cout << binary.toString();
```

`wasm::compileImage(image)` does the same for the image of a module (`saveModule`), without an engine and without tracing.
Modules that the compiled module imports functions from are bundled into the binary.

A host in JavaScript:

```js
const memory = () => instance.exports.memory.buffer;
const { instance } = await WebAssembly.instantiate(bytes, { env: { hash: (x) => x * 31n } });

const base = instance.exports.__heap_base.value;      // free memory starts here
new BigInt64Array(memory(), base, 3).set([1n, 2n, 3n]);
instance.exports.query(base, 3n);
```

## Types

| `val<T>` | in a signature | notes |
|---|---|---|
| `bool`, 8, 16 and 32-bit integers, enums | `i32` | a narrow integer is extended as in the C ABI; a `bool` is 0 or 1 |
| 64-bit integers | `i64` | a `BigInt` in JavaScript |
| `float`, `double` | `f32`, `f64` | |
| pointers | `i32` | `i64` with `Options::memory64` |

**A pointer in memory has 8 bytes in both modes**, because the traced code has the offsets and sizes of the process that
traced it. A structure that the host fills must have that layout, and not the one of a C compiler for `wasm32`.

A null pointer is address 0. WebAssembly does not trap when it is read.

## What the host supplies

An address of this process means nothing in WebAssembly, so everything that the code takes from the process is an import
with a name:

| Import | Role | What it is |
|---|---|---|
| `env.<name>`, a function | `NativeFunction` | a native function, under the name that a `SymbolNamer` gave it |
| `env.<name>@<version>`, a function | `Intrinsic` | an intrinsic of a plugin, such as `std.sin_f64@1`; it needs no `SymbolNamer` |
| `env.nautilus_rt_throw_arith` | `Runtime` | throws; called for an integer division by zero and `MIN / -1` |
| `env.fmod` | `Runtime` | the remainder of two `double`s (`%` in JavaScript) |
| `env.<name>`, a mutable `i32` global | `Binding`, `Address` | the address of a runtime binding or of a named object |

The host sets a global to an address in the memory of the module, before the first call and after it instantiated the
module. `Import::size` and `align` say what a binding needs. An address that has no name is a `WasmError` with the code
`pointer.processLocal`.

Intrinsics for which WebAssembly has an instruction are not imports (`Options::inlineIntrinsics`): `memcpy`, `memmove`
and `memset`, and of the [std plugin](std-plugin.md) `fabs`, `sqrt`, `ceil`, `floor`, `trunc`, `rint`, `nearbyint`,
`copysign`, `countl_zero`, `countr_zero`, `popcount`, and `rotl` and `rotr` of 32 and 64 bits.

The [vectors](simd.md) of the SIMD plugin become scalar code, with as many lanes as a vector of the machine that traced the
code has. A 128-bit integer ([builtin plugin](builtin.md)) is two 64-bit ones, and the operations without an expansion, such
as `builtin.i128_mul@1`, are imports that take pointers to 16 bytes.

## Exceptions

An exception of an imported function passes through the generated code, which runs the destructors of its landing pads on
the way, and reaches the caller of the export. In JavaScript, `throw` in an import is enough.

## Memory

By default the binary defines its memory, with a stack of `Options::stackSize` bytes (64 KiB) followed by the constant data,
and exports `memory`, `__stack_pointer` and `__heap_base`, the first free address.

With `Options::importMemory` it imports `memory`, `__stack_pointer`, `__memory_base`, `__indirect_function_table` and
`__table_base`, as far as it uses them, so that several binaries and a runtime can share one memory. The section `dylink.0`
and `Module::dataSize`, `dataAlign` and `tableSize` say what the host has to reserve.

## Requirements and limits

- The engine must have bulk memory, saturating conversions and mutable globals. A module with landing pads, or with
  stack slots and a call or a division that may throw, needs the exception handling of WebAssembly 3.0 (`try_table`, `exnref`), and
  `Options::memory64` needs 64-bit memories.
- CI runs the binaries in Node.js 24. Other engines are not tested, nor is linking with the output of Emscripten.
- No SIMD instructions (`v128`), no threads. `std::atomic` operations of the std plugin are imports.
- `compileImage` takes images, not artifacts (`saveArtifact`).

## On the command line

`nautilus-nir-wasm` reads NIR as text or as an image:

```bash
nautilus-nir-wasm -o query.wasm query.nir
nautilus-nir-wasm --describe query.nir      # the exports and imports
```
