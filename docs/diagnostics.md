# Diagnostics

Every problem that Nautilus finds in a program or a module has a stable code. This page lists all of them:

| Codes | From | How they appear |
|---|---|---|
| [`NAUT-T`](#tracing-naut-t) | tracing a function | an exception, or an entry of the compilation statistics |
| [`NAUT-G`](#device-code-naut-g) | compiling a kernel (GPU plugin) | `gpu::GPUCompileError` |
| [`NAUT-A`](#ahead-of-time-naut-a) | compiling a module ahead of time (`aot::emit`) | `aot::EmitError`, which has every finding |
| [`NIR-V`](#verifier-nir-v) | the verifier of the intermediate representation | an exception when a compilation with `tracing.verifyNir=true` or a module of the C API is wrong; the output of `nautilus-nir-opt` |
| [`NIR-L`](#images-nir-l) | loading a saved module | `ImageError`; with a cache, the module is compiled again |
| [`NIR-P`](#text-nir-p) | reading the text form | the output of `nautilus-nir-opt` and `nautilus-nir-run` |

`tools/doc-check/diagnostics-check.py` checks that every code has a row here and a test.

## Tracing (`NAUT-T`)

Tracing problems are reported with a stable code, the source location in the user's code, a message and a hint, for
example:

```text
NAUT-T001 constant loop at Query.cpp:42: the loop condition does not depend on a val; use a val loop variable, or static_val to unroll
```

Errors (`NAUT-T001`, `NAUT-T004`, `NAUT-T005`, `NAUT-T006`) fail the compilation with the text above as the message. Warnings
(`NAUT-T002`, `NAUT-T003`) do not: they are collected in the statistics of the compilation (`diagnostics.count`,
`diagnostics.<n>.code`, `.message`, `.hint`, `.location`).

`engine.diagnostics` selects how they are also written to standard error as they are raised: `off` (the default), `text`
(the line above) or `json` (one JSON object per line with the fields `code`, `title`, `message`, `hint`, `file`, `line`
and `function`, for tools). The location is the innermost frame outside Nautilus when the binaries carry debug
information (`ENABLE_STACKTRACE`), and otherwise the place the traced function was registered at.

Every code has a test that triggers it (`nautilus/test/execution-tests/TracingDiagnosticsTest.cpp`).

| Code | Kind | Meaning | Fix |
|---|---|---|---|
| `NAUT-T001` | error | **Constant loop.** An operation was reached again with the same call stack and the same static state, so the tracer took it for a loop whose condition never changes. Typically a plain C++ `for (int i = 0; i < 3; i++)` that repeats a `val` operation. | Loop over a `val` (the condition must depend on one), or use a `static_val` counter to unroll. |
| `NAUT-T002` | warning | **Path explosion.** A scope was run more than `tracing.diagnostics.maxPasses` times (default 256). | Wrap independent branches in `region()`, write them with `If`/`While`/`For` (`nautilus/control_flow.hpp`), or use `select`. |
| `NAUT-T003` | warning | **Replay share.** Re-runs replayed more than `tracing.diagnostics.replayedOperations` operations (default 100000) and took more than half of the pass time. | The same as `NAUT-T002`: bound the replay with `region()` or the explicit constructs. |
| `NAUT-T004` | error | **Value escapes a region.** A `val` created inside a `region()` body or an arm or body of an explicit construct is still alive at its end (or, rarer, the state alive at the end differs between the paths through it). | Declare the `val` outside, and assign to it inside. |
| `NAUT-T005` | error | **Invalid exit.** `Break()`/`Continue()` outside an explicit loop or in a loop's condition, an exit that would leave a `region()` body, or a `Return(v)` whose type is not the one the function returns. Interpreted functions report it when they reach the exit. | Move the exit out of the region, or use a `val<bool>` flag. Convert the value to the type of the function. |
| `NAUT-T006` | error | **Operands differ per path.** Two paths of a branch reach the same operation with different operands, and the trace would use those of the first path on both. Typically a native `?:` between two `val`s as an operand (`1 + (c ? x : y)`), a reference to one of them, or a plain C++ variable that a traced branch sets. | `select(c, x, y)`, or a copy: `val<T> v = c ? x : y;`. Track host state with a `static_val`. |

## Device code (`NAUT-G`)

A kernel that breaks a rule of the device is a `gpu::GPUCompileError` when the function that launches it is compiled.
The message names the function and, if it was recorded, the source line. See [gpu.md](gpu.md#rules).

| Code | Meaning: the function ... | Fix |
|---|---|---|
| `NAUT-G001` | calls host functions (`invoke`) in device code | Call nautilus functions, those of `nautilus/std/cmath.h` and the operations of `nautilus/gpu/gpu.hpp`. |
| `NAUT-G002` | launches something that is not a kernel by name, or a kernel that returns a value | Launch a `NautilusKernelFunction` directly; write results to a buffer. |
| `NAUT-G003` | uses function pointers, runtime bindings or operations of other plugins in device code | Pass what the kernel needs as arguments. |
| `NAUT-G004` | device code is recursive | Use a loop. |
| `NAUT-G005` | launches a kernel or synchronizes in device code | Do it in the host function. |
| `NAUT-G006` | allocates shared memory of a size that is not a constant, or more than the device has | Use a constant size; put larger data into device memory. |
| `NAUT-G007` | uses what Metal does not have: `double`, 64-bit atomics, more than 30 pointer parameters, some mathematical functions | Use `float` and 32-bit atomics; pass a pointer to a struct. |
| `NAUT-G008` | on Metal, a pointer variable points to device memory on one path and to shared memory on another | Use two variables. |
| `NAUT-G009` | on Metal, a kernel uses a host address | Pass it as an argument. |

## Ahead of time (`NAUT-A`)

`aot::emit` (`nautilus/aot/Emit.hpp`) makes an object that another program links. It refuses what is valid only in the
process that traced the module, or what a linker has no name for. `EmitError::diagnostics()` has every finding with a
hint, and the message names the function and, if it was recorded, the source line.

| Code | Meaning: the module ... | Fix |
|---|---|---|
| `NAUT-A001` | uses the address of a function or an object that has no name, since the engine has no namer. | Give the function external linkage, export the symbols of the generating program (`-rdynamic`, in CMake `ENABLE_EXPORTS`) and install `aot::linkSymbolNamer()` and `dlSymbolResolver()` before the first compile. Or name it with a `SymbolTable`, and define that symbol in the application. |
| `NAUT-A002` | uses the address of a function or an object that the namer of the engine does not know. Typically `invoke` of a `static` function or a lambda. The module has a build id and an offset for it, which only a loader understands. | As for `NAUT-A001`. |
| `NAUT-A003` | contains a value that is an address of this process: a pointer that was cast to an integer, or one that a plugin puts into the code. | Pass the value as a parameter. |
| `NAUT-A004` | has a name that cannot be a symbol, an exported function that cannot be declared in C, or one with the name of a function that the module calls or of a library function. | Use the mangled or `extern "C"` name; register the function under another name, or set `EmitOptions::prefix`. |
| `NAUT-A005` | calls an intrinsic for which the backend has no code of its own; its function has no link name. | Register it with one (`IntrinsicInfo::linkName`), or call a function with external linkage instead. |
| `NAUT-A006` | exports a function that takes or returns a value of an extension type, such as a vector. | Pass it by pointer. |
| `NAUT-A007` | has no NIR, since it runs interpreted; or this build has no `mlir` backend (`cpp` for C++ source), or makes no objects on this platform. | Compile with `engine.compilation=true`, with a build that has the backend, on Linux or on macOS with Apple silicon; or emit C++ source (`EmitOptions::output`). |
| `NAUT-A008` | is compiled with `mlir.inline_invoke_calls`: the inlining plugin would copy code of this process into the object. | Compile it without the option. |
| `NAUT-A009` | takes the address of a function that uses a runtime binding, directly or in what it calls. The binding is a parameter of the function, which a call through the address does not pass. | Set `EmitOptions::bindings` to `Symbols`, or pass the function what it needs. |

## Verifier (`NIR-V`)

The verifier checks the rules of NIR, the intermediate representation. A function that was traced never breaks them: one
of these codes for a traced function is a bug in Nautilus or in a plugin (its `expand` or `simplify` hook), worth a
report with the output of `dump.after_nir_tracing=true;dump.after_nir_conversion=true`. For a module that was written by
hand, with the C API or as text, the message names the function and the instruction. The paragraphs are those of the
[specification](plans/nautilus-0.4/13-nir-spec.md).

| Code | Rule | Checked |
|---|---|---|
| `NIR-V001` | §6.1.1 | a function has at least one block |
| `NIR-V002` | §6.1.1 | a block ends in exactly one terminator; no terminator elsewhere |
| `NIR-V003` | §3.1 | the opcode is a core opcode of this version or a registered extension |
| `NIR-V004` | §3.1, §6.1.3 | reserved flag bits, unused operand fields and padding are 0 |
| `NIR-V005` | §3.2, §6.1.2 | a value reference is in range, not reserved, and names a non-void instruction of the same function or a constant |
| `NIR-V006` | §5, §6.1.3 | operand and result types match the opcode's table |
| `NIR-V007` | §6.1.5, §4.7 | a table index is in range, and a pointers index names an entry of the kind its field requires (§4.7 "Kinds and their users") |
| `NIR-V008` | §3.3, §6.1.5 | an extra list is in bounds and does not overlap another |
| `NIR-V009` | §6.1.4 | branch argument count and types match the target's blockargs |
| `NIR-V010` | §6.1.6 | ret matches the signature's result |
| `NIR-V011` | §5.7 | call arguments match the signature |
| `NIR-V012` | §3.4 | the unwind entry has a form allowed at the function's level |
| `NIR-V013` | §5.7 | a call with noUnwind has NO_UNWIND |
| `NIR-V014` | §5.7 | a thunk is present exactly where required (a may-throw external call or call.indirect; never on an internal, imported or intrinsic call), and is a capture-thunk entry |
| `NIR-V015` | §5.7 | funcaddr does not name an intrinsic |
| `NIR-V016` | §5.10 | div/rem flags: checked only on integers, with an unwind entry other than NO_UNWIND; c = 0 otherwise |
| `NIR-V017` | §5.4 | cmp predicate in range; unsigned bit only on ordered integer predicates; bool only eq/ne |
| `NIR-V018` | §5.5 | the cast kind allows the source and result types |
| `NIR-V019` | §5.6 | the alignment code is valid and not an explicit natural alignment |
| `NIR-V020` | §5.9 | blockarg position and placement |
| `NIR-V030` | §6.1.8 | exactly one module record |
| `NIR-V031` | §6.1.8, §4.5 | function records are valid (level and visibility in range); function names are unique and non-empty |
| `NIR-V032` | §4.6 | a callee's signature equals its target's |
| `NIR-V033` | §4.6 | an internal callee's attributes equal the function's under GUARANTEE_MASK |
| `NIR-V034` | §4.6.2 | reserved attribute bits are 0 |
| `NIR-V035` | §4.5 | the signature of an exported function, an external callee, a call.indirect or the target of a funcaddr uses only types with a C ABI (TypeInfo.cabi for extension types) |
| `NIR-V036` | §4.5.1 | type words and extension kinds are valid |
| `NIR-V037` | §6.1.9 | imports are unique and do not name the module itself |
| `NIR-V038` | §8.5 | a deserialized image has no imports |
| `NIR-V039` | §4.2 | constant records are valid |
| `NIR-V040` | §4.7 | pointer records are valid; processToken is set exactly when needed |
| `NIR-V041` | §4.8 | binding names are unique; binding records are valid |
| `NIR-V042` | §4.10 | data objects are valid |
| `NIR-V043` | §4.5 | allocas are valid |
| `NIR-V044` | §4.5.2 | function string attributes are sorted, unique and prefixed |
| `NIR-V045` | §4.6 | destructor callees have signature (ptr) -> void |
| `NIR-V046` | §8.4 | extension records are valid and their names parse |
| `NIR-V050` | §6.2 | assign targets a variable definition of the same type, never a constant |
| `NIR-V051` | §6.2 | every use is reached by a definition on every path |
| `NIR-V052` | §6.2 | no block arguments except parameters; branch argument lists are empty |
| `NIR-V053` | §6.2 | no landing-pad flags |
| `NIR-V054` | §4.3 | every instruction belongs to exactly one block |
| `NIR-V055` | §5.10 | every integer div/rem is checked and has a cleanup list |
| `NIR-V056` | §3.4 | cleanup-list entries name destructor callees and ptr values |
| `NIR-V060` | §6.3 | no assign or var |
| `NIR-V061` | §6.3 | dominance, including over unwind edges |
| `NIR-V062` | §6.3 | layout: forward edges, reducible loops contiguous, pads last and in order |
| `NIR-V063` | §6.3 | every block is reachable |
| `NIR-V064` | §6.3 | landing-pad entry, arguments and exits |
| `NIR-V065` | §5.7, §5.9 | calls in pads have NO_UNWIND or NO_CLEANUP; resume only in pads |
| `NIR-V066` | §6.3 | the entry block is not a landing pad, and its arguments equal the signature's parameters |
| `NIR-V067` | §4.1, §4.3 | blocks are contiguous and cover the function's instructions; the instruction, block and alloca ranges of the functions are contiguous and in functions order |
| `NIR-V070` | §5.11.1 | an extension instruction matches its operand shape |
| `NIR-V071` | §5.11 | an extension instruction passes its Signature (operand count, operand types, result type) and verify hook |
| `NIR-V072` | 04 §3.3 | a target-restricted extension operation is valid for the compile target |

## Images (`NIR-L`)

The loader of saved modules treats an image as untrusted input: it checks everything before a module exists.

| Code | Checked | What to do |
|---|---|---|
| `NIR-L001` | magic | The bytes are not a NIR image. Check what was passed: an artifact container, a truncated file. |
| `NIR-L002` | major version higher than the reader's | The image was written by a newer version of Nautilus. Write it again with this one, or update. |
| `NIR-L003` | unknown incompatFeatures bit | The image needs a feature this version does not know. Update Nautilus. |
| `NIR-L004` | totalSize differs from the buffer length | The image is truncated or has bytes behind it. Pass exactly the bytes that were written. |
| `NIR-L005` | checksum | The image was changed after it was written. Write it again. |
| `NIR-L006` | section table: order, duplicates, alignment, bounds, overlap | The image is damaged, or not written by Nautilus. Write it again. |
| `NIR-L007` | stride below the record size, or a byte or u32 section with another stride | As `NIR-L006`. |
| `NIR-L008` | a configured limit is exceeded | The image is larger than `LoadLimits` allows. Raise the limits if the image is trusted. |
| `NIR-L009` | the module section is missing | As `NIR-L006`. |
| `NIR-L010` | an extension is missing in the registry | A plugin that the module uses is not linked into this process, or its registration was dropped by the linker. Link it and include its `plugin.hpp`. |
| `NIR-L011` | an extension version is outside the accepted range | The plugin of this process is older or much newer than the one the image was written with. Compile the module again from its source. |
| `NIR-L012` | an intrinsic callee's signature differs from the registered one | As `NIR-L011`: the plugin changed a signature without changing the version. |
| `NIR-L013` | not used in 1.0 (unavailable type instances load, §8.4); reserved | - |
| `NIR-L014` | the process token differs from this process's | The image holds addresses of the process that wrote it. Give the native functions names (`engine.pointers.buildId`, a `SymbolNamer`) so that it becomes portable. |
| `NIR-L015` | a portable pointer does not resolve | The image names a function or a global that this process does not have. Link the library that defines it, or register the name. |
| `NIR-L016` | a pre-SSA function in an image loaded for execution | Only converted (SSA) modules can be executed. Save the module after its compilation. |
| `NIR-L017` | the verifier rejects the loaded module (the diagnostic also carries the NIR-V code) | See the entry of the `NIR-V` code in the message. With `NIR-V035` the module exports a function with a vector type this CPU does not have. |

## Text (`NIR-P`)

| Code | Problem | What to do |
|---|---|---|
| `NIR-P001` | lexical error | Correct the token at the line and column of the message. |
| `NIR-P002` | syntax error | Correct the line; the grammar is in the specification, §9.2. |
| `NIR-P003` | undefined or out-of-order reference (%N, ^bN, #…, @…) | Define the value, block, callee or function before its use, or correct the number. |
| `NIR-P004` | a printed id differs from the position it denotes | Renumber: a printed id is the position of what it denotes. `nautilus-nir-opt` prints a module with the right ids. |
| `NIR-P005` | unknown extension name, or a version the registry does not accept | As `NIR-L010` and `NIR-L011`. |
| `NIR-P006` | a literal out of range for its type | Write a value that fits the type, or change the type. |
