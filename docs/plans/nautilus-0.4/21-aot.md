# Component: Ahead-of-time compilation

Part of the [Nautilus 0.4 design](README.md) · Status: proposal, not part of the 0.4.0 release plan ([README §6](README.md)) ·
Builds on [07 Serialization](07-serialization.md) (images, native payloads, pointers, runtime bindings) and
[05 Backends](05-backends.md)

## 1. Purpose

A function written with `val<T>` can be compiled at build time into an **ordinary relocatable object and a C header**.
The application links the object with the system linker and calls the function like any C function. At run time there
is no engine, no tracer, no LLVM and no JIT loader: only the object and a small runtime library.

```
 build time                                             run time
 ┌──────────────────────────────────────────┐           ┌───────────────────────────┐
 │ generator (user program, links nautilus) │           │ application               │
 │   trace → NIR → aot::emit                ├─ .o, .h ─▶│   kernels.o               │
 └──────────────────────────────────────────┘           │   libnautilus-rt.a (small)│
                                                        └───────────────────────────┘
```

Goals:

1. **No Nautilus at run time.** The link line of the application has the object, `nautilus-rt` and, where the module
   uses plugin intrinsics, the runtime library of those plugins. Nothing of it allocates executable memory.
2. **The same source as the JIT.** A kernel is written once and is usable both ways; AOT accepts what the tracer
   accepts and rejects only what cannot be valid outside the producing process (§4.2).
3. **The same code as the JIT.** The object comes from the lowering that produces native payloads
   ([07 §2.1](07-serialization.md)), so a function computes the same in both.

Not goals:

- **Specialization on run-time knowledge.** AOT knows what the generator knows. Specialization on a query plan
  stays with the JIT; a generator can emit a fixed set of variants (§4.8).
- **A loader.** `saveArtifact`/`loadModule` remain the way to reuse code *with* an engine. AOT does not replace them
  and does not read artifacts at run time.
- **A source-to-source compiler.** There is no tool that reads C++ and finds `val<T>` functions; the generator is a
  program that the user writes and the build runs (§4.1), as in Halide.

### 1.1 Use cases

- **Edge workers of NebulaStream.** Pipelines are compiled on the coordinator or in the build and shipped to small
  devices that cannot carry LLVM (hundreds of megabytes) or must not map writable and executable memory.
- **Kernel libraries.** Operators, hash and string functions that do not depend on a query are compiled once, with
  the build, and cost nothing at startup.
- **Hardened and embedded targets** where a JIT is not allowed at all.

## 2. Today and what is missing

| Piece | State | Reference |
|---|---|---|
| Tracing without input data | A traced function runs once per path; a build step can run it | [01](01-tracing-frontend.md) |
| Self-contained module | `saveModule` bundles every import as internal functions | [13 §8.5](13-nir-spec.md) |
| Address-free native code | `saveArtifact` compiles one relocatable PIC object whose every external address is an undefined symbol with an import record | [07 §2.1](07-serialization.md), `mlir/MLIRPayload.cpp` |
| Target CPU | `engine.mlir.targetCpu`: `host`, `generic` or an LLVM CPU name | [07 §2](07-serialization.md) |
| Safety check | `scanEligibility` says whether a module depends on a raw process value | [07 §5](07-serialization.md), `nir/Eligibility.*` |
| Names of native functions | `SymbolNamer`, `SymbolTable`, `dlSymbolNamer` | `include/nautilus/Symbols.hpp` |

This is AOT with a JIT at run time: the receiver needs `libnautilus`, an engine and the ORC/JITLink instance. What a
standalone object needs beyond it:

| Gap | Why the payload is not enough |
|---|---|
| Symbols a system linker understands | The payload refers to `__nautilus_ptr_<i>`, `__nautilus_bind_<i>`, `__nautilus_intr_<i>`: names that only the import table explains |
| Pointers by build ID (mode 2) | An offset into a loaded ELF object is resolved by the loader; a linker cannot |
| Runtime bindings | Their addresses are an argument of `loadModule`; there is no load |
| Intrinsic fallbacks | Found by `name@version` in the `ExtensionRegistry` of the loading process |
| Runtime helpers | `nautilus_rt_*` live in `libnautilus`, with the engine and everything else |
| Exported names and prototypes | Functions are requested with `getFunction<Signature>(name)`; nothing declares them to a C compiler |
| The payload's object rules | No debug sections, x86-64 ELF only, and usable by the identical build only: all three are rules of the loader, not of the code |
| Target | The target machine is the host's (`detectHost`); only the CPU can be chosen |

## 3. What it looks like

The generator:

```cpp
#include <nautilus/Engine.hpp>
#include <nautilus/aot/Emit.hpp>

val<int64_t> sum(val<int64_t*> values, val<int64_t> count);
val<int64_t> hashRow(val<int8_t*> row, val<int64_t> seed);   // calls nautilus::invoke(crc32c, ...)

int main(int argc, char** argv) {
	nautilus::engine::NautilusEngine engine;
	engine.setSymbolNamer(nautilus::aot::linkSymbolNamer());   // callees by their link symbol (§4.2)
	engine.setSymbolResolver(nautilus::dlSymbolResolver());    // for the engine's own compile of the module
	auto module = engine.createModule("kernels");
	module.registerFunction("sum", sum);
	module.registerFunction("hash_row", hashRow);
	auto compiled = module.compile();

	nautilus::aot::EmitOptions options;
	options.targetCpu = "generic";
	auto emitted = nautilus::aot::emit(compiled, options);    // throws aot::EmitError with a code (§4.2)
	emitted.writeTo(argv[1]);                                 // kernels.o, kernels.h
}
```

The header it writes:

```c
/* kernels.h: generated by Nautilus 0.4.x for x86_64-unknown-linux-gnu, cpu generic. Do not edit. */
#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

int64_t kernels_sum(void* p0, int64_t p1);
int64_t kernels_hash_row(void* p0, int64_t p1);

/* Needs: nautilus-rt; the symbol `crc32c` (uint32_t (*)(void*, int64_t)). */
#ifdef __cplusplus
}
#endif
```

The build:

```cmake
find_package(nautilus REQUIRED)
nautilus_add_aot_library(kernels GENERATOR kernels_gen.cpp)   # runs the generator, makes the static library `kernels`
target_link_libraries(app PRIVATE kernels)                     # brings nautilus::rt with it
```

And from an image, for the C and Rust front ends or a module traced elsewhere:

```bash
nautilus-aot kernels.nir --cpu=generic -o kernels.o --header kernels.h
```

## 4. Design

### 4.1 The pipeline

```
 registerFunction … compile()        the ordinary front end: trace, conversion, required passes
        │
        ▼
 persist::Persistence                the SSA module of the unit, as saveModule reads it
        │  bundle imports (13 §8.5)
        ▼
 AOT eligibility (§4.2)  ── fails ─▶ EmitError: code, the instruction, the pointer entry
        │
        ▼
 NIR → NIR: bindings to context (§4.4), optional passes, legalization for the backend
        │
        ▼
 object backend, symbol policy `linker` (§4.3)   mlir first; cpp as source later (§4.9)
        │
        ▼
 object rules for linking (§4.6) → .o    +    header from the signature records (§4.7)
```

- **`aot::emit` is a third reader of the persistence**, next to `saveModule` and `saveArtifact`
  (`nautilus/src/nautilus/persist/`). It does not use the module's executable: the tier the module was compiled with
  does not matter, and a generator can pin `engine.backend=tbc` to keep its own compile cheap.
- **An image is an equal input.** `aot::emit(std::span<const uint8_t> image, options)` loads the image without
  resolving its pointers (`LoadOptions::resolvePointer` off, as the tools do) and continues at the eligibility
  check. `nautilus-aot` is this call with a command line, in `tools/aot/`.
- **The generator pattern, not a compiler driver.** Tracing executes user code, so the thing that runs at build
  time must be a program built from that code. `nautilus_add_aot_library` builds it for the build machine, runs it
  as a custom command and declares its outputs.

### 4.2 What can be compiled ahead of time

A module is eligible if its image is `Portable` ([07 §3](07-serialization.md)) **and** every address in it has a
name a linker can use. The check is `scanEligibility` with one more rule; each failure has a diagnostic code of a new
family `NAUT-A` in [`docs/diagnostics.md`](../../diagnostics.md), with the function, the instruction and its source
location where the debug sections have one.

| Code | Rejected | Hint |
|---|---|---|
| `NAUT-A001` | a `pointers` entry of mode 0 (raw address): a callee, destructor or traced address nothing names | name it: `SymbolTable`, or export it and use `aot::linkSymbolNamer()` |
| `NAUT-A002` | a `pointers` entry of mode 2 (build ID + offset) | the same: mode 2 is for a loader |
| `NAUT-A003` | a `RawProcessValue` constant, or an integer derived from a raw pointer | pass it as a parameter or a runtime binding |
| `NAUT-A004` | a name that is not a valid link symbol of the target | use the mangled or `extern "C"` name |
| `NAUT-A005` | an intrinsic whose fallback has no link name (§4.5) | link the plugin's runtime, or register `linkName` |
| `NAUT-A006` | an exported signature with an extension type | pass it by pointer |
| `NAUT-A007` | a module with no NIR (interpreted), or the target is not supported (§4.6) | |
| `NAUT-A008` | code spliced by the `inlining` plugin's LLVM hooks without portable names ([07 §2](07-serialization.md)) | |
| `NAUT-A009` | the address of a function that uses a runtime binding, in the mode `context` (§4.4) | the mode `symbols`, or pass it what it needs |

- **`aot::linkSymbolNamer()`** is the namer of a generator (`engine.setSymbolNamer`, before the first compile): it
  names an address by its **link symbol** (`dladdr`, exact match, external linkage, as `dlSymbolNamer`). The
  generator must be linked with `-rdynamic` (the CMake function does it) so that its own functions have dynamic
  symbols. Mode 2 stays off, as by default (`engine.pointers.buildId`), so an address without a symbol is mode 0 and
  is reported as `NAUT-A001` rather than encoded as an offset.
- **The meaning of a name changes.** For an image a name is a key that the receiver's `SymbolResolver` maps back;
  for AOT it *is* the symbol the linker resolves. A `SymbolTable` that maps `&hashFunction` to `"hash"` is valid for
  AOT only if the application defines a symbol `hash` with that signature. The header lists every required symbol
  with the NIR signature of its uses.
- **Static functions and lambdas** have no link symbol. A callee of `invoke` must have external linkage, or the
  user names it explicitly and defines that symbol in the application. This is the restriction users will meet
  first; the hint of `NAUT-A001` says so.
- **Captured state is checked by provenance, as for images.** A traced `val<T*>` of a host object is
  `RawProcessValue` unless named; integers and floats captured by the traced code are `Literal` and are baked in,
  exactly as in an image ([07 §5](07-serialization.md)). AOT adds no new hazard here and no new audit marker.

### 4.3 Symbols

The lowering that makes payload objects emits external symbols for every address. AOT gives it another **symbol
policy**; the instruction selection is the same.

| Reference | Payload (policy `loader`) | AOT (policy `linker`) |
|---|---|---|
| exported function *f* | internal name, found through the import table | `<prefix><f>`, global, default visibility; `prefix` is `<module name>_` unless `EmitOptions::prefix` says otherwise |
| internal and bundled functions | internal | local symbols |
| `pointers` entry, mode 1 | `__nautilus_ptr_<i>` | the entry's name, undefined |
| data object | `__nautilus_data_<i>` | a local symbol in `.rodata` of the object: the bytes are in the image |
| `funcaddr` stub | `__nautilus_stub_<i>` | the address of the function itself: there is no later tier to forward to |
| runtime binding | `__nautilus_bind_<i>` | none: a load from the context (§4.4), or the binding's symbol |
| intrinsic fallback, thunk | `__nautilus_intr_<i>`, `__nautilus_intr_thunk_<i>` | the fallback's link name (§4.5); no thunk |
| runtime helper | `nautilus_rt_*` | the same names, from `nautilus-rt` (§4.5) |
| system symbol | allowlisted names | the same allowlist; the linker finds them in libc, libm and compiler-rt |

- **Exceptions unwind natively.** MLIR code already uses `invoke`, `landingpad` and `resume`
  (`docs/exception_handling.md`). In a payload the personality is the bridge `nautilus_rt_personality` and
  `_Unwind_Resume` is bound to a bridge, because JIT frames are registered by hand. A linked object has ordinary
  `.eh_frame` that the system unwinder finds, so AOT code names `__gxx_personality_v0` and `_Unwind_Resume` directly,
  and a may-throw intrinsic fallback is an `invoke` of the fallback itself. An exception thrown by a callee
  propagates through AOT frames to the application's `catch`.
- **Collisions.** Two AOT libraries in one program must not clash: every defined global symbol carries the prefix,
  everything else is local. `emit` rejects a prefix that makes an export equal to a required symbol.

### 4.4 Runtime bindings

A binding is module-local state whose address is supplied per load ([07 §4](07-serialization.md)). Without a load,
the address has to come from somewhere else. Two modes, chosen with `EmitOptions::bindings`:

- **`context` (default).** A NIR→NIR pass gives every exported function of a module with bindings a leading
  parameter, a pointer to a struct of the binding addresses, threads it through the internal calls that need it, and
  replaces each `bind.addr` by a load from it. The header declares the struct, one `void*`-sized field per binding
  in schema order, named after the identity, with size and alignment in a comment:

  ```c
  typedef struct kernels_bindings {
  	void* hash_table;   /* JoinTable, 96 bytes, align 8 */
  	void* out_buffer;   /* 4096 bytes, align 64 */
  } kernels_bindings;

  int64_t kernels_probe(const kernels_bindings* bindings, void* p0, int64_t p1);
  ```

  It keeps what the JIT promises: concurrent instances with different objects, no global state, no initialization
  order. The cost is one argument register and one load per binding use, which the optimizer hoists out of loops
  (the struct is `readonly` and `noalias` for the call).
- **`symbols`.** Each binding is an undefined data symbol, `runtime_binding::symbolName(identity)`, that the
  application defines once. The signatures are those of the JIT and a binding costs nothing, but there is one
  instance per program.

A module without bindings has neither. The pass is backend-independent and lives in `passes/`; `bind.addr` does not
reach an AOT backend in `context` mode.

### 4.5 The runtime: `nautilus-rt` and plugin runtimes

- **`nautilus-rt`** is a static library with what compiled code calls by name and what it throws, and nothing
  else: `nautilus_rt_throw_arith` (checked division, [06 §4](06-semantics.md)), `nautilus_rt_fmod_f32`/`f64`, and the
  exception types `RuntimeException` and `ArithmeticException`, so that an application catches the same type whether
  the code was compiled ahead of time or by the engine. It depends on the C++ runtime and on nothing else of
  Nautilus. `libnautilus` links it, so there is one definition. It is built for the *target* (§4.6). The interface
  is the C header `nautilus/rt/runtime.h`.
- **Stack traces.** `RuntimeException` collects a stack trace when `ENABLE_STACKTRACE` is on, so the runtime then
  carries backward-cpp and its DWARF reader. A runtime for a small device is built with the option off.
- **Version check at link time.** Every AOT object refers to the symbol `nautilus_rt_abi_<n>`, which `nautilus-rt`
  of that ABI defines. A runtime that is too old or too new fails the link with that name in the message, not a
  call at run time. *n* changes when a helper changes its signature or meaning, never otherwise.
- **Intrinsic fallbacks.** `ext::IntrinsicInfo` gains `linkName`: the external symbol of the fallback. A plugin
  that wants its intrinsics usable ahead of time puts the fallbacks into a library that does not depend on the
  core (`nautilus-std-rt`, …) and registers the name; where it is empty, `emit` fails
  with `NAUT-A005`. Intrinsics a backend lowers inline need nothing.
  Which in-tree plugin fallbacks are free of the core, and what it takes to make the others so, is the first work
  package (§6, A1): it decides how much of `std` AOT can offer in its first version.
- **Extension operations** are expanded or lowered before the backend as in every compile
  ([04](04-extensions.md)); an operation whose only lowering is a call of a fallback follows the intrinsic rule.

### 4.6 Target and object rules

- **Formats and architectures.** ELF on x86-64 first, since that is where the address-free lowering and its tests
  are. ELF on AArch64 and Mach-O on AArch64 follow: unlike the payload loader, AOT needs no relocation handling of its
  own, so a new target is a target machine and a test leg.
- **Code model.** Position-independent, small code model, as the payload: the object links into executables and
  shared libraries alike.
- **CPU.** `EmitOptions::targetCpu` with the values of `engine.mlir.targetCpu`; the default for AOT is `generic`, not
  `host`, because the object leaves the machine. The header records triple, CPU and feature string.
- **Object rules.** `inspectPayloadObject` gets a second profile, `linkable`: still no TLS, no static initializers, no
  writable data and no undefined symbol that the manifest of required symbols does not list; debug sections and
  ordinary relocations are allowed. An object that fails the profile is a bug of the emitter and fails `emit`.
- **Debug information.** With the `debug` options the object keeps `.debug_*`; the line table points to the NIR text or
  to the user's source as today (`backends/DebugSource.*`). A linked object is visible to `gdb` and `perf` without
  the JIT interfaces.
- **Cross-compilation.** `EmitOptions::triple` selects another target if the LLVM that Nautilus was built with has
  it. Two limits:
  - *The trace has the build machine's layout.* `sizeof`, `alignof` and member offsets that the traced code
    computes are constants of the generator's ABI. NIR's own types are fixed-width, so a module that uses only
    fixed-width fields is the same on every LP64 little-endian target; a module that bakes in a layout that differs
    (`long double`, `wchar_t`, a 32-bit target) is wrong and nothing in the NIR shows it. `emit` therefore accepts
    only targets with the pointer width and endianness of the generator and documents the rest as the user's
    responsibility.
  - *The prebuilt MLIR package* that the `full` preset downloads may contain the host target only. Whether to
    ship more targets in it is open (§8).

  Until both are settled, the supported way to build for another architecture is to **run the generator on that
  architecture** (natively or emulated), or to emit C++ source (§4.9).

### 4.7 The header and the manifest

- **Prototypes** come from the signature records ([13 §4.5.1](13-nir-spec.md)): `i8`…`i64` are `intN_t`, or
  `uintN_t` where the record says `zext`; `f32`, `f64`; `bool`; every pointer is `void*`. NIR records no other
  signedness and no pointee type, so the header is correct but untyped. Parameter names are `p0`, `p1`, … unless the
  debug sections have names.
- **A typed C++ wrapper** is optional (`EmitOptions::cppWrapper`): the generator knows the C++ signature each
  function was registered with and can write `inline int64_t sum(int64_t* values, int64_t count)` in a namespace
  that forwards to the C symbol. This applies to modules emitted from a compiled module only; an image has no
  C++ types.
- **Required symbols** are listed in the header as a comment and returned by `emit` as data
  (`Emitted::requiredSymbols`: name, class, signature), so a build can check them.
- **Embedded image.** With `EmitOptions::embedImage` the object carries the canonical NIR image in a non-loaded
  section `.nautilus.nir`. `nautilus-nir-opt --inspect` reads it from the object. It makes an object explain itself
  (what it was compiled from, with which options) and is what a later hybrid mode needs (§7).
- **Determinism.** Equal module, options and Nautilus build give equal object and header bytes, as for artifacts
  ([07 §2.2](07-serialization.md)): no timestamps, no paths of the build machine outside debug sections.

### 4.8 Specialization at build time

A generator is a program, so a fixed set of specializations is a loop:

```cpp
for (int width : {4, 8, 16}) {
	module.registerFunction("filter_w" + std::to_string(width), [width](val<int8_t*> rows, val<int64_t> n) {
		return filter(rows, n, static_val<int>(width));
	});
}
```

Each variant is an exported function; the application dispatches. Nothing new is needed in the core. The
`specialization` plugin's profile-driven versions (`specialized_function`) compile at run time and are not available
ahead of time: `emit` rejects a module that contains them.

### 4.9 Other backends

- **`mlir`** is the object backend of the first version.
- **`cpp` as source.** The C++ backend already writes a translation unit of `extern "C"` functions. With the symbol
  policy `linker` it would declare callees by name, not embed addresses, and AOT could hand out
  `kernels.cpp`, so that the user's own (cross) toolchain compiles it. That needs no LLVM in the generator and
  solves cross-compilation for every target with a C++ compiler. It is the second backend, after the object path is
  proven, because exceptions use the captured transport there today and would have to become plain C++ `try`/`catch`.
- **`asmjit` and `tbc`** produce code or bytecode without relocations and are not AOT backends.

## 5. API

```cpp
namespace nautilus::aot {

/// The namer of a generator: an address is named by its link symbol (§4.2).
SymbolNamer linkSymbolNamer();

struct EmitOptions {
	std::string prefix;                 // default: "<module name>_"
	std::string targetCpu = "generic";
	std::string triple;                 // empty: the generator's
	enum class Bindings { Context, Symbols } bindings = Bindings::Context;
	bool embedImage = false;
	bool cppWrapper = false;
};

struct RequiredSymbol { std::string name; nir::ImportClass cls; std::string signatureText; };

struct Emitted {
	std::vector<uint8_t> object;
	std::string header;
	std::vector<RequiredSymbol> requiredSymbols;
	void writeTo(const std::filesystem::path& stem) const;   // <stem>.o, <stem>.h
};

Emitted emit(const engine::CompiledModule& module, const EmitOptions& options = {});
Emitted emit(std::span<const uint8_t> image, const EmitOptions& options = {});

/// `code()` is a `NAUT-A` code; `diagnostics()` has every finding, not only the first.
class EmitError;

} // namespace nautilus::aot
```

- The C API gets `nautilus_executable_emit_object` and `nautilus_ir_emit_object` next to the save functions
  (`nautilus/c/image.h`, `nautilus/c/ir.h`), and the Rust crate a method on its executable ([18](18-rust-api.md)).
- `CompiledModule::explain()` reports AOT eligibility next to `persistability`, from the same scan.
- The code is in `nautilus/src/nautilus/aot/`, built only with the MLIR backend (`ENABLE_MLIR_BACKEND`); without it
  `emit` throws `NAUT-A007`. `nautilus-rt` is built always.

## 6. Work packages

Each is one PR against `nautilus-0.4` or its successor, in this order; A1 and A2 are independent.

| # | Package | Done when |
|---|---|---|
| A1 | **Runtime split.** `nautilus-rt` with the `nautilus_rt_*` helpers and the ABI symbol; `libnautilus` links it. Audit of the in-tree plugin fallbacks: which are free of the core. **Done**, §6.2 | every existing test passes; `nautilus-rt-tests` links the runtime without `nautilus`; the audit is a table in this document |
| A2 | **Symbol policy in the MLIR payload lowering.** The lowering takes the names from a policy object; `loader` reproduces today's objects. **Done**, §6.3 | payload objects are byte-identical before and after |
| A3 | **`aot::emit` for modules without bindings and intrinsics.** Eligibility and `NAUT-A` codes, policy `linker`, native personality, object profile `linkable`, header. **Done**, §6.4 | a test links an emitted object into an executable *that does not link `nautilus`* and calls it; exceptions of a callee reach `catch` |
| A4 | **Bindings.** The context pass, and the `symbols` mode. **Done**, §6.5 | two instances of one object with different bindings run concurrently under TSan |
| A5 | **Intrinsics and plugin runtimes.** `IntrinsicInfo::linkName`; runtime libraries of `std`, `builtin` and `simd`. **Done**, §6.6 | the program tests that use those plugins pass ahead of time (§6.1) |
| A6 | **Build integration.** `nautilus_add_aot_library`, `nautilus-aot`, installed CMake package with `nautilus::rt`; `docs/aot.md` with a compiled example; C API entry points. **Done**, §6.7 | a project outside the tree builds with the installed package; `nautilus-doc-examples` builds the guide |
| A7 | **More targets.** ELF AArch64, Mach-O AArch64. **Done**, §6.8 | A3's tests on the ARM and macOS legs |
| A8 | **C++ source output** (§4.9). **Done**, §6.9 | the AOT stage of the program tests passes with `cpp` |

### 6.1 Tests

- **A stage of the program tests.** `PROGRAM_TEST` functions run on every stage (`nautilus/test/README.md`). AOT
  becomes one more: emit the object, link it into a shared library with the system linker (`cc -shared`, with
  `nautilus-rt`), `dlopen` it and call it. Every function that is eligible is thereby compared with the
  interpreter and the JIT; the ones that are not must fail with a `NAUT-A` code, never produce an object. The stage
  needs a system compiler driver, like the `cpp` backend, and is skipped without one.
- **No-engine link test.** One executable in CI links an emitted object and `nautilus-rt` only, and `ldd`/`nm`
  confirm that neither `libnautilus` nor LLVM is in it. This is the test of goal 1.
- **Negative tests**, one per `NAUT-A` code, and for the object profile.
- **Determinism:** emitting twice gives equal bytes.
- **Fuzzer.** The differential fuzzer ([`nautilus/test/fuzz/README.md`](../../../nautilus/test/fuzz/README.md)) gains
  AOT as a backend behind an option, off in the smoke corpus because of the link time per case.

### 6.2 A1 as built, and the audit of the plugin fallbacks

`nautilus-rt` is `nautilus/src/nautilus/rt/` with the exception sources of `exceptions/`; its test,
`nautilus-rt-tests`, links it without `nautilus` and so fails to link as soon as the runtime needs the core. The
backends take the helpers from `nautilus/rt/runtime.h` (`backends/nir/NirRuntime.hpp`).

The audit reads the sources, not `nm` output, and covers libstdc++ on Linux; libc++ and macOS symbol forms are open.
"Inline" means that the MLIR backend emits no call of the fallback when the plugin's lowerings are registered (some
translation unit of the generator includes `nautilus/<plugin>/plugin.hpp`) and `mlir.enableIntrinsics` is on. Inline
code can still refer to libc, libm or compiler-rt, which the linker finds.

| Plugin: group | Fallback symbol | MLIR | Body needs the core | For AOT |
|---|---|---|---|---|
| core: `memcpy`, `memmove`, `memset`, `memcmp` | libc | inline | no | works |
| core: `core.check_raised` (C builder API) | none (anonymous namespace) | call | yes (raised-error state) | reject, or move the state to the runtime |
| std: math, registered (62) | `double`: libm; `float` and integer overloads: inline libstdc++ functions (`_ZSt3sinf`), not `sinf` | inline | no | works |
| std: math, not registered (`erf`, `cbrt`, `hypot`, `isnan`, …) | the same mix | call, except `fmod`, `fmin`, `fmax` | no | needs `linkName` with the C name; classification functions need wrappers |
| std: bit, registered (23) | `extern "C"` (`popcount_u32_impl`, …) | inline | no | works |
| std: bit, not registered (`bit_width`, `bit_ceil`, …; 24) | `extern "C"` | call | no | lower inline, or plugin runtime |
| std: atomics (72 registered, 81 more) | `extern "C"` `nautilus_atomic_*` | inline, except the 8 `cmpxchg_strong` | no | `cmpxchg` needs a lowering or the plugin runtime |
| std: `malloc`, `free`, `atoi`, … (`cstdlib.cpp`) | none (lambdas) | call | no | invoke the libc function itself, as `cstring.cpp` does |
| std: `val<std::string>`, `vector`, streams | lambdas in class templates, static member templates | call | no | no stable name; out of scope for the first version |
| builtin: overflow (9 intrinsics, 6 operations) | C++, mangled | inline | no | works |
| builtin: prefetch (8) | `extern "C"` `nautilus_prefetch_*` | inline | no | works |
| builtin: `int128` operations (20) | C++, mangled | inline | no | works |
| builtin: `i128_div`, `i128_rem` | C++, mangled | call, deliberately | yes: throws `ArithmeticException` | plugin runtime; the check calls `nautilus_rt_throw_arith` |
| specialization: `assume` (6) | C++, mangled, empty | inline | no | works |
| specialization: profiles, `missed_*` | C++, mangled | call | embeds addresses of the profile objects | rejected (§4.8) |
| simd: vector operations (33) | none; expanded by `simd.legalize` | inline | — | works |
| simd: `simd.fma_f32`/`f64` | none (lambdas) | called only with `simd.isa=scalar` | no | give them a name in the plugin runtime |
| gpu (73) | mixed; many without a symbol | call | yes (emulator, device runtime) | rejected |
| inlining | — | renames callees to process addresses | — | rejected (`NAUT-A008`), as for payloads |
| profiling, cache, lint, rust | no intrinsics | — | — | — |

What follows for the later packages:

- **The first version (A3) needs no plugin runtime** for the core, registered `std` math, bit and atomic
  operations, `builtin` overflow, prefetch and `int128` without division, `assume`, and `simd`: all are inline.
- **No fallback links without the core today, also not those whose body is free of it.** Every fallback is in the
  translation unit of its `val` wrappers and of the registrar that calls the `ExtensionRegistry`, so taking the
  object out of the plugin's archive takes the core with it. A5 moves the bodies that stay calls into sources of
  their own: `cmpxchg`, the unregistered bit functions, `i128_div`/`rem`, `simd.fma_*`.
- **The fallbacks that are `extern "C"` have names without a prefix** (`rotl_u8_impl`). Before they are part of a
  runtime that applications link, they get one.
- **Callees of `invoke` are the larger exposure**, not intrinsics: the lambdas of `cstdlib.cpp` (so `malloc` and
  `free`), and everything behind `val<std::string>` and the containers. A5 fixes the first; the second stays
  JIT-only until there is a naming scheme for template instantiations.
- **A mismatch found on the way, and fixed:** `val<float>` `exp2`, `fma` and `rintf` invoked `std::exp2f`,
  `std::fmaf` and `std::rintf`, while the registrations and the MLIR handlers use the overloads `std::exp2(float)`
  and so on. With libstdc++ these are different functions, so the three were calls of libm also in the JIT.

### 6.3 A2 as built, and what it leaves to A3

`lowerNirToMLIR` takes a `SymbolPolicy` (`compiler/backends/mlir/SymbolPolicy.hpp`) in place of the flag for payloads.
Without one it puts host addresses into the code, as every compile for this process does. With one it asks the policy
for the name of every table entry it refers to, of every function of the module, and of the personality routine.
`loaderSymbolPolicy()` gives the names of [07 §2.1](07-serialization.md). `nautilus_rt_throw_arith` is not part of the
policy, since it has the same name everywhere (§4.3).

The policy `linker` is a second implementation of that class, but names alone are not enough for it. Three things that
the loader does not need are left to A3:

- **One symbol for one entry.** The loader binds any number of symbols to one address, so the lowering declares an
  entry that is called with two signatures, or called and used as an address, once for each use. For the linker they
  are one symbol, which a module can declare once: the lowering then has to share the declaration, with the guarantees
  that hold for all uses, and call it with the type of each call.
- **Data objects** are declarations that the loader binds to the bytes in the image. In a linked object they are
  definitions with these bytes.
- **An intrinsic without an inline lowering** needs the link name of its fallback (A5); until then the policy has to be
  able to refuse an entry, with the `NAUT-A` code.

### 6.4 A3 as built

`aot::emit` is in `nautilus/src/nautilus/aot/` with the header `nautilus/aot/Emit.hpp`. `nautilus-aot-linked-tests` is a
program with the kernels that a generator emits during the build; it links `nautilus-rt` and not `nautilus`, and
`nautilus-aot-linked-symbols` checks with `nm` that neither the engine nor LLVM is in it. The stage `aot` runs every
`PROGRAM_TEST` from an object that the system's linker made a shared library of.

What differs from the plan above:

- **The link names are given to the LLVM module after the optimizer** (`mlir/LinkNames.*`), not by a second
  `SymbolPolicy` in the lowering. Until then the module is the one of a payload, with the names of the loader policy.
  This settles the three points of §6.3 in one place. Several declarations of one function become one symbol there,
  after each call has taken over what its declaration promised, so that nothing has to hold for all uses. Data objects
  get their bytes before the optimizer. An intrinsic is refused only if a call of it is left at the end. The names also
  cannot change what LLVM does: a function of the application with the name of a library function is not taken for it.
- **`compilePayload` and `compileLinkable` share the steps** from NIR to the object (`mlir/ObjectCompiler.*`), so the two
  cannot drift apart (§9). A module is legalized for an object but not for a payload, since an object does not refer to
  the tables of an image.
- **One object profile is enough.** `inspectPayloadObject` accepts what an object without debug sections has. The profile
  `linkable` of §4.6 comes with debug information, which objects do not have yet: `debug`, `perf` and `perf.sample`
  have no effect on them.
- **`emit` goes by way of an image** also for a compiled module, so that a module gives the same bytes before and after
  it was saved. A C++ module has its name in the engine and not in the image, so the default prefix is the exception.
- **ELF on AArch64 is not excluded**, since the payloads support it; it runs the same tests.
- **Thunks need no name.** They are for backends whose code cannot be unwound.
- **The API has only the options that work**: `prefix` and `targetCpu`. `prefix` is an `optional`, since a named module may
  want none. `RequiredSymbol` has a `provider` (application, runtime, system) in place of the internal `ImportClass`, and
  C types for the signature. The other options come with their packages.
- **An unnamed callee is usually `NAUT-A002`, not `NAUT-A001`.** An engine with a namer always looks for a build id, unlike
  §4.2 says. Both codes have the same hint.
- **A generator also installs a resolver** (§3): the engine compiles the module before `emit` sees it, and that code needs
  the addresses of what was named.

Open: an intrinsic handler that emits a call by name (`memcmp`) relies on the list of system symbols
(`PayloadObject.cpp`), which is written for glibc and libgcc.

### 6.5 A4 as built

`passes/BindingContext.*` is the pass, and `EmitOptions::bindings` chooses the mode. What the plan above does not say, or
says differently:

- **The addresses are loaded at the entry of a function**, once for each binding that it uses, so that a loop does not
  load them whatever the optimizer knows about its stores. After inlining, the loads of a callee are inside the loop of its
  caller; the struct is not marked `noalias`, so LLVM may leave them there.
- **The fields are sorted by identity**, not in the order of the schema, which is that of the first use in the code: a
  change of a kernel does not reorder the struct.
- **Every exported function has the parameter**, also if it uses no binding, so that all kernels of a module have one
  convention. Internal functions have it only if they need it.
- **A function whose address is taken** keeps its type. If it is exported and uses no binding, the address is that of a
  copy without the parameter. If it uses one, it is `NAUT-A009` in the mode `context`.
- **In the mode `symbols`** the header has a macro for each binding, `<prefix>binding_<identity>`, since the symbol encodes
  the identity in hexadecimal.

### 6.6 A5 as built

- **`IntrinsicInfo::linkName`** is a trailing parameter of `registerIntrinsicFor`. There is no `dladdr` for an intrinsic
  without one: an address that happens to have a dynamic symbol in the generator says nothing about the libraries of the
  application.
- **The runtime libraries** are `nautilus-std-rt`, `nautilus-builtin-rt` (the 128-bit division) and `nautilus-simd-rt`
  (`fma` of a vector in scalar code); the sources are in `plugins/<name>/src/rt/`, and `nautilus_plugin_runtime()` makes
  the library. They depend on `nautilus-rt` only. A function in one is called `nautilus_<plugin>_rt_*`, which tells `emit`
  the library, for `RequiredSymbol::library` and the header's "Link with". The plugin calls the same functions in the JIT.
- **Functions of the C library** are called by their C names. An overload such as `std::sin(float)` is an inline function
  in libstdc++, so its address has a name that no library defines; its link name is `sinf`. The functions without a
  registration (`std::erf(float)`, `std::malloc`) are now invoked by the C name, not through a lambda. `fmod`, `fmin` and
  `fmax`, which had MLIR handlers only, are registered as well.
- **`aot::linkSymbolNamer()` is more than `dladdr`.** For a GNU indirect function, which much of glibc's libm and its string
  functions are, the address in the process is that of the variant for this CPU, which has no name; and where an address
  has several names, `dladdr` returns any, such as `__libc_free` or `fmaxf32x`. The namer takes the link name of a
  registered intrinsic first, then the shortest public name that the dynamic linker binds to the address.
- **Still JIT only:** `val<std::string>`, the containers and the streams (§6.2), whose functions are in templates.

### 6.7 A6 as built

- **`nautilus_add_aot_library`** (`cmake/NautilusAot.cmake`) is the same function in the tree and in the installed package. It
  takes a generator or an image; the plugins that a generator links are not known to CMake, so the runtime libraries of
  plugins are named with `RUNTIMES`. `nautilus_AOT_OBJECTS` says whether the installed Nautilus can make objects.
- **`nautilus-aot`** (`tools/aot/`) reads images, artifacts and the text form, and has the operations of `std`, `simd`,
  `builtin` and `specialization`.
- **The test `package-consumer`** installs the build and uses all of it from a project outside the tree.
- **C API:** `nautilus/c/aot.h` with `nautilus_executable_emit_object` and `nautilus_ir_emit_object`. The functions
  `<name>$call`, which the C API adds for its own calls, are made internal first, so that they are neither in the header
  nor symbols of the object.
- **Rust:** `Executable::emit_object`. Functions that Rust code calls with `invoke` have names of the crate's own, which
  include the signature and are no link symbols; such modules are refused.

### 6.8 A7 as built

- **ELF AArch64** needed nothing: the lowering, the object profile and all tests are those of the payloads, which run on
  the ARM leg.
- **Mach-O AArch64.** `platformHasLinkableObjects()` says where the backend makes objects for a linker, which is more
  than where it makes payloads. The object profile for Mach-O (`inspectMachOObject`) reads the object with LLVM: it comes
  from this process, so it needs no bounds checks of its own. It gives names without the underscore of the platform, so
  that everything after it is shared. LLVM calls a few functions of its own there (`__sincos_stret`, `bzero`,
  `memset_pattern16`).
- **Tests.** The linked tests of the core, `std`, `builtin` and the tool run on the macOS leg. The stage `aot` of the
  program tests stays on Linux: it gives the symbols addresses in the test process with `--defsym`, for which the linker
  of macOS has no equivalent.
- **Not done:** `EmitOptions::triple` (§4.6). C++ source is the way to another target.

### 6.9 A8 as built

- **`EmitOptions::output`** chooses between an object and `Emitted::source`; the C API (`NautilusAotOutput`), Rust
  (`AotOptions::cpp`), `nautilus-aot -o FILE.cpp` and `nautilus_add_aot_library(... SOURCE)` have the same choice.
- **One lowering.** `CPPNirLowering` prints both; with a `LinkableRequest` it declares what is outside by name, with an
  assembler label, so that a callee can have any signature and no name of the source collides with one of the
  application. Data becomes `static const` arrays, internal functions are `static`.
- **Exceptions** pass through a function that has nothing to clean up without a `try`. Where a landing pad exists, the
  exception is caught into a `std::exception_ptr`, the pad runs, and `resume` rethrows it.
- **Semantics.** Contraction and infinite loops are not those of C++ (`06-semantics.md`), so the source sets what it can with
  pragmas and refuses `-ffast-math`. Clang has no pragma for `-fno-finite-loops`.
- **Intrinsics** are always calls, since the backend has no code for them; one without a link name is `NAUT-A005`.
- **Tests.** The stage `aot-source` runs the program tests, compiled with the compiler of the test build and with all
  warnings as errors; `nautilus-aot-source-linked-tests` is the linked test of the core from source, on macOS too.
  The fuzzer has the mode `NAUTILUS_FUZZ_AOT=1` for objects and source.

## 7. Later: hybrid AOT and JIT

Not part of this plan, but the design keeps it open: an object with an embedded image (§4.7) can be registered with
an engine as a module whose first executable is the linked code and whose NIR is the image. The tiered compiler
then treats the AOT code as tier 0 and can promote or respecialize from the NIR without tracing
(`compileLoaded`, `compiler/AGENTS.md`). An application with an engine would start at AOT speed and still adapt; one
without stays as in this plan.

## 8. Open questions

1. **Release.** Does this ship in a 0.4.x minor or in 0.5? A1 and A2 are refactorings that can land at any time; A3
   adds public API.
2. **Cross targets in the prebuilt MLIR package** (§4.6): more targets make the download larger for everyone.
3. **How much of `std` works without the core** (A1's audit). If a fallback needs the engine's allocator or the
   exception transport, it must be rewritten or stay JIT-only.
4. **Default binding mode.** `context` changes the signature relative to the JIT; `symbols` does not but is
   single-instance. This plan chooses `context`.
5. **Windows (COFF).** Not a 0.4 platform ([README §1](README.md)); nothing here depends on ELF beyond the object
   profile.

## 9. Risks

- **An address that the scan misses** ends up as an immediate in an object and crashes in another process. The
  mitigation is the same as for payloads: the lowering has no way to emit an address except through the symbol
  policy, the object profile rejects absolute relocations in code, and the program-test stage runs every object in
  a process image the generator did not lay out (a `dlopen`ed library under ASLR).
- **Users meet `NAUT-A001` first and often**, for static helpers and lambdas. The diagnostics must name the callee
  and the fix; the guide needs a section on it.
- **Two lowerings drifting apart.** AOT must stay a policy of the payload lowering (A2), not a copy of it.
- **The runtime ABI.** Once objects are in users' builds, `nautilus_rt_*` is a compatibility surface. Keeping it at
  a handful of helpers and versioning it with one symbol (§4.5) keeps that cost small.
