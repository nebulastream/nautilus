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

In JavaScript, the library of the plugin (`plugins/wasm/js`) calls it:

```js
import { instantiate } from 'nautilus-wasm';

const query = await instantiate(fetch('query.wasm'), { functions: { hash: (x) => x * 31n } });
const sum = query.functions.query(BigInt64Array.of(1n, 2n, 3n), 3);
```

[plugins/wasm/example](../plugins/wasm/example/README.md) has a query with a program for Node.js and a web page.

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

The JavaScript library does all of this. Another host sets a global to an address in the memory of the module, before the first call and after it instantiated the
module. `Import::size` and `align` say what a binding needs. An address that has no name is a `WasmError` with the code
`pointer.processLocal`.

Intrinsics for which WebAssembly has an instruction are not imports (`Options::inlineIntrinsics`): `memcpy`, `memmove`
and `memset`, and of the [std plugin](std-plugin.md) `fabs`, `sqrt`, `ceil`, `floor`, `trunc`, `rint`, `nearbyint`,
`copysign`, `countl_zero`, `countr_zero`, `popcount`, and `rotl` and `rotr` of 32 and 64 bits.

The [vectors](simd.md) of the SIMD plugin become `v128` instructions. They have as many lanes as a vector of the machine
that traced the code: one of 32 bytes is two `v128`. JavaScript cannot call an export with vectors in its signature, and a
function cannot return more than 16 bytes of them. A 128-bit integer ([builtin plugin](builtin.md)) is two 64-bit ones, and the operations without an expansion, such
as `builtin.i128_mul@1`, are imports that take pointers to 16 bytes.

## From JavaScript

`plugins/wasm/js` is a package of plain ES modules for browsers and Node.js, without dependencies and without a build step.
Copy the directory, or install it with `npm install <path>`; `cmake --install` puts it into `share/nautilus/wasm/js`.
`index.d.ts` has its types for TypeScript.

`instantiate(source, options)` takes the binary, a `Response`, a `WebAssembly.Module`, or a promise of one, and returns the
module: `functions`, `objects`, `memory`, and what it is made of (`module`, `instance`, `interface`).

**Arguments and results** are checked and converted as the C++ types of the traced function say. A wrong number of arguments,
a wrong type or a value that is out of range is a `TypeError` or a `RangeError`.

| `val<T>` | argument | result |
|---|---|---|
| `bool` | a boolean | a boolean |
| integers up to 32 bits | a number in the range of the type | a number, with the sign of the type |
| 64-bit integers | a `BigInt` or a safe integer | a `BigInt`, signed: `BigInt.asUintN(64, x)` is the unsigned one |
| `float`, `double` | a number | a number |
| pointers | see below | the address, a number |

**A pointer argument** can be:

- **a typed array, a `DataView` or an `ArrayBuffer`:** it is copied into the memory for the call, and what the function wrote is
  in the array afterwards. Two arguments may be the same array, but not overlapping parts of one;
- **a string:** as UTF-8 with a 0 at its end;
- **a `Block`:** a part of the memory that stays until it is freed. Data that several calls read belongs there, because
  nothing is copied;
- **an address or `null`.**

```js
const { memory, functions } = query;
const column = memory.from(BigInt64Array.of(1n, 2n, 3n));   // a copy in the memory of the module
const result = memory.allocate(Float64Array, 4);            // zeroed
functions.query(column, column.length);
console.log(result.array);                                  // a view, not a copy
column.free();
```

When a memory grows, JavaScript detaches the arrays that view it, so read `Block.array` again after a call or an allocation
instead of keeping it. `memory.view(Type, address, length)` and `memory.readString(address)` read what an address points to.

**What the module needs** ([above](#what-the-host-supplies)) goes into the options; a missing entry is a
`WebAssembly.LinkError` that lists all of them with their types.

| Option | |
|---|---|
| `functions` | the native functions, by name; their arguments and results are converted as above |
| `objects` | the contents of runtime bindings and named addresses, as a typed array. A binding without contents is zeroed. Both are in `module.objects` as `Block`s |
| `modules` | functions of other modules that were not bundled, by module: an object of functions or another module of the library |
| `memory` | a `Memory` that several modules share, each compiled with `Options::importMemory`; without it, such a module gets a new one |

The library has the runtime and the intrinsics of the `std` and `builtin` plugins, which `functions` can replace. They compute
the bits that the C++ functions compute, except that `sin`, `exp`, `pow` and the like are those of `Math`. The atomic
operations are for one thread.

An integer division by zero throws an `ArithmeticError`, and an exception of a function in `functions` reaches the caller. After
either, and after a trap, the module can be called again. `features()` says whether the engine has the two features of
WebAssembly 3.0 that [some modules need](#requirements-and-limits).

The library reads the section `nautilus` of the binary (`Options::interfaceSection`), a description of the module in JSON.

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
- CI runs the binaries and the JavaScript library in Node.js 24. Other engines are not tested, nor is linking with the output of Emscripten.
- A module that uses vectors needs an engine with 128-bit SIMD.
- No threads, and vector code must not share its memory with a thread that writes to it: storing a masked or packed vector
  can write a value back that it read next to it. `std::atomic` operations of the std plugin are imports.
- `compileImage` takes images, not artifacts (`saveArtifact`).

## On the command line

`nautilus-nir-wasm` reads NIR as text or as an image:

```bash
nautilus-nir-wasm -o query.wasm query.nir
nautilus-nir-wasm --describe query.nir      # the exports and imports
```
