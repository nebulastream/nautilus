# C API

## Overview

The C API builds, compiles and calls functions without C++: from C, or from any language that can call C. A function is
written with one call per operation, and its control flow with constructs that open and close: the C form of the
[explicit control flow](control-flow.md#explicit-control-flow) of the C++ API. Nothing is executed or
traced, so building a function costs one pass over its operations, whatever branches it has.

| Header | Content |
|---|---|
| `nautilus/c/common.h` | versioning, errors, strings, options, types |
| `nautilus/c/builder.h` | modules, functions, operations, structured control flow |
| `nautilus/c/engine.h` | engines, compilation, calls |
| `nautilus/c/image.h` | saving, inspecting and loading compiled modules |
| `nautilus/c/ir.h` | building, reading and changing the intermediate representation |

The headers are strict C11 and also document every function. The version is 0.x: the API may still change.

## A first function

```c
#include <nautilus/c/engine.h>
#include <stdio.h>

int main(void) {
	NautilusModuleRef module = nautilus_module_create();

	/* int64_t sum_to(int64_t n) { int64_t sum = 0; for (int64_t i = 0; i < n; i++) sum += i; return sum; } */
	NautilusType params[] = {NAUTILUS_TYPE_I64};
	NautilusFunctionRef f = nautilus_module_add_function(module, nautilus_string_ref("sum_to"), NAUTILUS_TYPE_I64,
	                                                     params, 1, NAUTILUS_LINKAGE_EXPORTED);
	NautilusValue zero = nautilus_build_int(f, NAUTILUS_TYPE_I64, 0);
	NautilusValue one = nautilus_build_int(f, NAUTILUS_TYPE_I64, 1);
	NautilusValue sum = nautilus_build_variable(f, zero);
	NautilusValue i = nautilus_begin_for(f, zero, nautilus_build_param(f, 0), one);
	nautilus_build_assign(f, sum, nautilus_build_binary(f, NAUTILUS_OP_ADD, sum, i));
	nautilus_end_for(f);
	nautilus_build_return(f, sum);
	if (nautilus_function_finish(f) != NAUTILUS_OK) {
		fprintf(stderr, "%s\n", nautilus_last_error_message().data);
		return 1;
	}

	NautilusEngineRef engine = nautilus_engine_create(NULL);
	NautilusExecutableRef executable = nautilus_engine_compile(engine, module, NULL);
	NautilusScalar n = nautilus_scalar_i64(10), result;
	if (nautilus_executable_call(executable, nautilus_string_ref("sum_to"), &n, 1, &result) == NAUTILUS_OK) {
		printf("%lld\n", (long long) result.as.i64); /* 45 */
	}
	nautilus_executable_dispose(executable);
	nautilus_engine_dispose(engine);
	nautilus_module_dispose(module);
	return 0;
}
```

## Values and variables

A `NautilusValue` names the result of an operation. It does not change, except for the values of
`nautilus_build_variable` and the index of a `for`: they are variables, `nautilus_build_assign` writes them, and an
operation that uses one reads what it holds at that point. State that changes in a branch or a loop goes into a
variable that was made outside of it; there are no blocks and no phis.

A value belongs to the construct it was made in and to those nested in it. Using it after its construct was closed, or
in another function, is `NAUTILUS_ERROR_STALE_HANDLE`.

Every value has a type, and signedness is part of it. Operands are never converted implicitly: use
`nautilus_build_cast`.

## Control flow

| C++ | C |
|---|---|
| `If(c, then).Else(otherwise)` | `nautilus_begin_if(f, c)` … `nautilus_begin_else(f)` … `nautilus_end_if(f)` |
| `While(condition, body)` | `nautilus_begin_loop(f)`, the condition, `nautilus_loop_while(f, c)`, the body, `nautilus_end_loop(f)` |
| `For(begin, end, body)` | `nautilus_begin_for(f, begin, end, step)` … `nautilus_end_for(f)` |
| `Break()`, `Continue()`, `Return(v)` | `nautilus_build_break(f)`, `nautilus_build_continue(f)`, `nautilus_build_return(f, v)` |

The condition of a loop is recorded between `nautilus_begin_loop` and `nautilus_loop_while` and runs before every
iteration. A loop can have a step part, opened with `nautilus_loop_step`, which also runs on a `continue`.
`nautilus_begin_if_probability` and `nautilus_loop_while_probability` also say how likely the condition is.
What follows a `break`, `continue` or `return` in the same arm is unreachable: it is checked but not recorded.

## Errors

- A function that creates an object returns `NULL` on failure; other functions that can fail return a `NautilusStatus`.
  `nautilus_last_error_code` and `nautilus_last_error_message` describe the last failure of the calling thread. No C++
  exception crosses the API.
- Builder errors are sticky: the first one marks the function as failed, later calls on it do nothing, and
  `nautilus_function_finish` returns it. A sequence of builder calls therefore needs one check, at the end.

## Compiling and calling

`nautilus_engine_compile` runs the pipeline of the C++ engine, with the same backends, tiers and
[options](options.md). A module can be compiled several times and by several engines, but not be extended after the
first compile. An executable stays valid after its module and its engine are disposed.

- `nautilus_executable_call` checks the arguments against the signature and returns
  `NAUTILUS_ERROR_EXCEPTION` if the function throws, as a division by zero does.
- `nautilus_executable_function_pointer` returns the entry point, to be cast to its C signature. This is the fast way to
  call a function. It fails with `NAUTILUS_ERROR_MAY_THROW` for a function that may throw, because an exception cannot
  unwind through C frames.

- `nautilus_executable_find` returns a handle that saves the lookup of the name: `nautilus_callable_call` calls it, and
  `nautilus_callable_result` and `nautilus_callable_param` tell its signature.

A raw pointer keeps the tier the function had when it was asked for; calls by name and by handle move to the optimized
tier once it is ready. `nautilus_executable_tier` and `nautilus_executable_promotion` tell where that stands,
`nautilus_executable_promote` asks for it, and `nautilus_executable_wait_for_promotion` waits for it. By default a
function moves when it was called often enough ([engine.md](engine.md#policy)), so `nautilus_executable_tier` stays 0
while one function of the executable is not hot: do not wait for it in a loop, call `nautilus_executable_promote`.
`nautilus_executable_explain` gives a report as text.

## Native functions

`nautilus_build_call_native` calls a function by its address, `nautilus_build_call_symbol` by a name that is looked up
when the module is compiled (see [below](#names-and-runtime-bindings)), and `nautilus_build_call_indirect` through a
pointer value. The function must return normally: an exception, a panic or a `longjmp` out of it is undefined behavior.
There are two ways for it to fail:

- **From any language:** it calls `nautilus_raise(message)` and returns. `nautilus_build_check_raised(f)` after the call
  leaves the compiled function if there was an error. Without a check, the function runs to its end and
  `nautilus_executable_call` reports the error then.
- **With a C++ exception:** `nautilus_build_call_native_throwing` takes a second function next to the target,
  `nautilus::compiler::captureThrowingCall<Result, Args...>`, which calls the target and carries its exception over the
  compiled code.

Either way `nautilus_executable_call` returns `NAUTILUS_ERROR_EXCEPTION` with the message.

`nautilus_build_call_intrinsic(f, "core.memcpy", …)` calls a function that Nautilus or a plugin registered by name, and
`nautilus_build_extension` records an operation of a plugin.

`nautilus_build_call_native_guaranteed` states what the native function does to memory (`NAUTILUS_GUARANTEE_PURE`, …), as
`invoke<pure>` does in C++, so that calls can be merged, moved or dropped. `nautilus_build_function_address` gives the
address of a function of the module, for `nautilus_build_call_indirect` or for a native function that calls back.

## Plugins

`nautilus_build_call_intrinsic` reaches the functions that the [plugins](std-plugin.md) register, such as `std.sqrt_f64`, and
`nautilus_build_extension` their operations, such as `simd.add_f32x8` on values of the type `simd.vec<f32,8>`
([all of them](simd.md#from-c-and-rust)). The
plugins must be in the library, and `nautilus_has_intrinsic` tells whether a function is there. For `libnautilus-c` they
are chosen when it is built:

```bash
cmake -DENABLE_C_API_SHARED_LIBRARY=ON -DNAUTILUS_C_API_PLUGINS=all ...            # every enabled plugin
cmake -DENABLE_C_API_SHARED_LIBRARY=ON "-DNAUTILUS_C_API_PLUGINS=std;simd" ...
```

What host code needs besides the intrinsics is in a header of the plugin, which must be linked in or part of
`libnautilus-c`:

| Header | Content |
|---|---|
| `nautilus/c/simd.h` | the width of the vectors of the CPU |
| `nautilus/c/specialization.h` | profiles, assumptions, and modules that are compiled again for what their [profiles](specialization.md) saw |
| `nautilus/c/gpu.h` | the devices of the [GPU plugin](gpu.md) and their memory |
| `nautilus/c/profiling.h` | [hardware counters and the sampler](profiling.md) |
| `nautilus/c/cache.h` | engines with the [caches](cache-plugin.md) |

## Names and runtime bindings

A module can refer to things outside of it in ways that survive a restart of the process:

| | Builder | Provided by |
|---|---|---|
| read-only data | `nautilus_build_data` | the module itself |
| native functions and objects | `nautilus_build_call_symbol`, `nautilus_build_symbol` | a resolver, from name to address |
| the same, built by address | `nautilus_build_call_native`, `nautilus_build_pointer` | a namer, from address to name, and the resolver |
| memory that changes with every compile or load | `nautilus_build_binding` | `nautilus_options_set_binding` |

`nautilus_engine_set_namer` and `nautilus_engine_set_resolver` install the callbacks before the engine compiles for the
first time. `nautilus_options_set_resolver` replaces the resolver for one compile or load. What the callback is given as
`user` must outlive the engine, because a second tier may still be compiled when the executable is disposed of already;
`nautilus_options_set_owned_resolver` takes it over instead, and releases it when nothing needs it any more.

<!-- example-context
#include <nautilus/c/engine.h>
extern NautilusFunctionRef f;
extern NautilusEngineRef engine;
extern NautilusModuleRef module;
-->

```c
NautilusValue counter = nautilus_build_binding(f, nautilus_string_ref("counter"), 8, 8);
/* ... build the rest of the function, then: */
int64_t memory = 0;
NautilusOptionsRef options = nautilus_options_create();
nautilus_options_set_binding(options, nautilus_string_ref("counter"), &memory, 8, 8);
NautilusExecutableRef executable = nautilus_engine_compile(engine, module, options);
```

A binding, a name or a function of another module that is missing or does not match is `NAUTILUS_ERROR_LINK_FAILED`.

## Several modules

A module that has a name (`nautilus_module_set_name`) exports its functions to the modules that the same engine compiles
later. They call them with `nautilus_build_call_imported`, which takes the names of the module and the function and states
the signature. The compile checks it. With `NAUTILUS_IMPORT_NO_THROW` the call is direct and the compile checks that the
function cannot throw. The importing executable keeps the other one alive.

## Saving and loading

<!-- example-context
#include <nautilus/c/engine.h>
#include <nautilus/c/image.h>
extern NautilusExecutableRef executable;
extern NautilusEngineRef engine;
extern NautilusOptionsRef options;
extern const uint8_t* bytes;
extern size_t size;
-->

```c
NautilusBytes image;
nautilus_executable_save(executable, NULL, NULL, &image);
/* write image.data, then in another process: */
NautilusExecutableRef loaded = nautilus_engine_load(engine, bytes, size, options);
```

An image contains the module with the functions it imports, and is independent of the backend. It can be loaded in
another process if every address in it has a name; `nautilus_image_inspect` tells, and lists the functions and the
bindings to provide. The namer that `nautilus_executable_save` takes names what has no name yet.
[Engine and modules](engine.md) describes images in more detail. `nautilus_engine_load` also takes artifacts (images
with native code), which only the C++ API writes; it may compile the image instead of using the native code.

## The intermediate representation

`nautilus/c/ir.h` is for tools and for front ends that have basic blocks already. It works on NIR, the intermediate
representation of Nautilus, in SSA form: a function is a list of blocks, a block has parameters (there are no phis), and a
jump passes the arguments for them.

<!-- example-context
#include <nautilus/c/engine.h>
#include <nautilus/c/ir.h>
#include <stdio.h>
extern NautilusEngineRef engine;
-->

```c
/* int64_t larger(int64_t a, int64_t b) { return a > b ? a : b; } */
NautilusIrModuleRef module = nautilus_ir_module_create();
NautilusType params[] = {NAUTILUS_TYPE_I64, NAUTILUS_TYPE_I64};
NautilusIrBuilderRef b = nautilus_ir_add_function(module, nautilus_string_ref("larger"), NAUTILUS_TYPE_I64, params, 2,
                                                  NAUTILUS_LINKAGE_EXPORTED, NAUTILUS_IR_ATTR_NO_UNWIND);
NautilusIrBlock entry = nautilus_ir_entry_block(b);
NautilusIrBlock done = nautilus_ir_append_block(b, params, 1);
NautilusIrValue x = nautilus_ir_block_param(b, entry, 0), y = nautilus_ir_block_param(b, entry, 1);
nautilus_ir_build_cond_br(b, nautilus_ir_build_compare(b, NAUTILUS_IR_CMP_GT, x, y), done, &x, 1, done, &y, 1);
nautilus_ir_position_at_end(b, done);
nautilus_ir_build_ret(b, nautilus_ir_block_param(b, done, 0));
if (nautilus_ir_module_finish(module) != NAUTILUS_OK) {
	fprintf(stderr, "%s\n", nautilus_last_error_message().data);
}
NautilusExecutableRef executable = nautilus_ir_compile(engine, module, NULL);
```

- **Building** ends with `nautilus_ir_module_finish`, which puts the blocks in order, drops those that nothing jumps to,
  and verifies the module. `nautilus_last_error_diagnostic` returns the code of what the verifier found, such as
  `NIR-V006`.
- **Exceptions.** A call that may throw and a checked division can name a landing pad, a block that cleans up and ends in
  `nautilus_ir_build_resume`. Without one, the exception leaves the function.
- **Other sources.** `nautilus_ir_from_module` gives the SSA form of a module of `nautilus/c/builder.h`, `nautilus_ir_load`
  that of an image, and `nautilus_ir_parse` reads the text that `nautilus_ir_print` writes.
- **Reading.** `nautilus_ir_functions`, `nautilus_ir_blocks`, `nautilus_ir_instructions` and `nautilus_ir_value_operands` walk
  through a finished module. They copy a list to an array and return its full length.
- **Types of plugins.** `nautilus_ir_extension_type` finds a type that a plugin registered, by its name. Blocks, functions,
  loads, stores, `SELECT` and calls take such values, `nautilus_ir_const_bytes` makes constants, and
  `nautilus_ir_build_extension` records the operations of the plugin. Only the `mlir` backend compiles them, with the
  lowering that the plugin has for it: set `engine.backend` to `mlir`. The number of a type is only valid in the process
  that asked for it; images and the text form use its name.
- **Changing.** `nautilus_ir_optimize` runs the optional passes (inlining, loop-invariant code motion, strength reduction),
  `nautilus_ir_canonicalize` brings the module into its canonical form, and `nautilus_ir_hash` identifies it.

Handles of functions, blocks, values and callees belong to one revision of a module. Finishing, optimizing and
canonicalizing start a new one, after which the old handles are rejected with `NAUTILUS_ERROR_STALE_HANDLE`: look a
function up again with `nautilus_ir_find_function`.

## Linking

The API is part of the `nautilus` library, unless that is built with `-DENABLE_COMPILER=OFF` or `-DENABLE_TRACING=OFF`.
For a binding, `-DENABLE_C_API_SHARED_LIBRARY=ON` also builds `libnautilus-c`,
one shared library with everything linked in that exports only the `nautilus_*` functions:

```bash
cmake -S . -B build/c-api -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_C_API_SHARED_LIBRARY=ON
cmake --build build/c-api --target nautilus-c
```

The [Rust API](rust-api.md) is a complete binding. Generators of bindings can read the headers as they are. `nautilus/test/c-api-tests/rust` is an example for Rust with
bindgen; `-DENABLE_C_API_RUST_TEST=ON` adds it to the tests. The few `static inline` functions, such as
`nautilus_string_ref`, only fill in a struct, which a binding does itself.

## WebAssembly

The C API also runs in WebAssembly, on the interpreter of the `tbc` backend: the other backends and `tbc.mode=jit`
generate native code. With an activated [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html):

```bash
source <emsdk>/emsdk_env.sh
cmake --preset wasm
cmake --build --preset wasm --target nautilus-c
```

This makes `nautilus-c.mjs` and `nautilus-c.wasm` in `build/wasm/nautilus`, an ES module that exports the
`nautilus_*` functions, `malloc` and `free`:

```js
import createNautilus from './nautilus-c.mjs';
const nautilus = await createNautilus();
const module = nautilus._nautilus_module_create();
```

JavaScript calls the functions with the conventions of WebAssembly. Pointers and 64-bit integers are BigInts (`_malloc`
and `_free` use numbers), a struct argument such as a `NautilusValue` is the address of the struct, and a struct result
is written to an address that is passed as the first argument. `nautilus/test/c-api-tests/WasmModuleTest.mjs` is a
complete example. A C or C++ program that Emscripten compiles links the library `nautilus::nautilus` instead, as it does
elsewhere, and is compiled with `-m64`.

What is different from other platforms:

- **64-bit memory.** Nautilus needs a WebAssembly engine with 64-bit memories (Memory64), which Node 24 has and Node 22
  has not.
- **A JavaScript host.** Native functions and `nautilus_executable_function_pointer` go through JavaScript, so a browser
  or Node can run Nautilus, but not a standalone runtime. Such a call takes about 0.1 µs. `addFunction` makes a JavaScript
  function callable for `nautilus_build_call_native`.
- **Exact signatures.** A native function must have the signature it is declared with, and a function pointer must be
  cast to the signature of its function. Otherwise the call ends the program with a `TypeError` or a `RuntimeError`,
  also where other platforms tolerate the difference.
- **No threads.** The module is built without them, so nothing is promoted in the background.
- **No tracing.** C++ functions with `val<T>` cannot be traced, because a program cannot read its call stack;
  registering one throws an exception that says so.
