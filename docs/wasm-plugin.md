# WebAssembly plugin

The plugin `plugins/wasm` builds Nautilus for WebAssembly. What runs there is the [C API](c-api.md) on the interpreter
of the `tbc` backend: the other backends and `tbc.mode=jit` generate native code, which a WebAssembly program cannot do.

It needs an activated [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html):

```bash
source <emsdk>/emsdk_env.sh
cmake --preset wasm
cmake --build --preset wasm --target nautilus-wasm
```

`ENABLE_WASM_PLUGIN` is on in a build with Emscripten, which needs it, and not available in any other.

## From JavaScript

The target `nautilus-wasm` makes `nautilus-wasm.mjs` and `nautilus-wasm.wasm` in `build/wasm/plugins/wasm`, an ES module
that exports the `nautilus_*` functions, `malloc` and `free`:

```js
import createNautilus from './nautilus-wasm.mjs';
const nautilus = await createNautilus();
const module = nautilus._nautilus_module_create();
```

JavaScript calls the functions with the conventions of WebAssembly:

- Pointers and 64-bit integers are BigInts, except that `_malloc` and `_free` use numbers.
- A struct argument such as a `NautilusValue` is the address of the struct.
- A struct result is written to an address that is passed as the first argument.
- `addFunction` makes a JavaScript function callable for `nautilus_build_call_native`.

`plugins/wasm/test/ModuleTest.mjs` is a complete example.

## From C and C++

A program that Emscripten compiles links the library `nautilus::nautilus`, as it does elsewhere, and is compiled with
`-m64`. It uses the C API as on other platforms.

## What is different from other platforms

- **64-bit memory.** Nautilus needs a WebAssembly engine with 64-bit memories (Memory64), which Node 24 has and Node 22
  has not.
- **A JavaScript host.** Native functions and `nautilus_executable_function_pointer` go through JavaScript, so a browser
  or Node can run Nautilus, but not a standalone runtime. Such a call takes about 0.1 µs.
- **Exact signatures.** A native function must have the signature it is declared with, and a function pointer must be
  cast to the signature of its function. Otherwise the call ends the program with a `TypeError` or a `RuntimeError`,
  also where other platforms tolerate the difference.
- **No threads.** The library is built without them, so nothing is promoted in the background.
- **No tracing.** C++ functions with `val<T>` cannot be traced, because a program cannot read its call stack;
  registering one throws an exception that says so.
- **No other plugins.** They are off in the preset and not tested in WebAssembly.
