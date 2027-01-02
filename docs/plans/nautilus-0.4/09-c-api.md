# Component: C API

Part of the [Nautilus 0.4 design](README.md) · Milestone M5 · Builds on #531

## 1. Purpose

A C interface for building, inspecting, verifying, serializing and compiling
NIR without the C++ tracing frontend. It is designed to be used from C and
bound mechanically from other languages (Rust via bindgen, Python, Zig).

### 1.1 Two builders

There are two ways to write a function through the C API:

1. **The structured builder** (`nautilus/c/builder.h`, built first). Control flow opens and closes
   (`nautilus_begin_if`/`_end_if`, `nautilus_begin_loop`/`_loop_while`/`_loop_step`/`_end_loop`,
   `nautilus_begin_for`/`_end_for`, break, continue, return) and state lives in variables. It is the explicit
   control flow of [01 §5](01-tracing-frontend.md) without the callables: `ModuleRecorder` and `FunctionRecorder`
   (`tracing/nir/ModuleRecorder.*`) write the same pre-SSA records through an `ExplicitTracer`, which records
   optimistically, so there is one pass, no snapshot and no replay. The conversion builds SSA from it as it does
   for a traced function. This is the builder for users and bindings: a caller needs neither blocks nor phis.
2. **The NIR builder and inspector** (`nautilus/c/ir.h`, §2 and §3). It writes and reads SSA-level NIR record by
   record, for tools that have SSA already.

Rules of the structured builder:

- A value handle is `{u32 id, u32 function}`; function numbers come from one process-wide counter. A value belongs
  to the construct it was made in; a use after that construct closed, or in another function, is
  `NAUTILUS_ERROR_STALE_HANDLE`.
- Errors are sticky per function: the first one is returned by `nautilus_function_finish`.
- Signedness is part of the types of the C API, as in the pre-SSA level.
- A module is written out and verified once, at the first compile or print, and is immutable from then on.
- For every exported function the module gets a hidden one, `<name>$call(const NautilusScalar* args, void* result)`,
  which `nautilus_executable_call` runs. It gives every signature one entry point without a foreign function
  library, on every backend.
- The recorder infers which functions cannot throw over the call graph, from the checked divisions and the calls out of
  the module. It starts from "does not throw", so recursion alone does not make a function one that may throw.
- A builder does not belong to an engine, because a module may be compiled by several. The compile names the pointer
  entries of a copy with the namer (and the build ids) of its engine.
- Bindings and the per-call resolver are part of the options that a compile or load already takes
  (`nautilus_options_set_binding`, `nautilus_options_set_resolver`), instead of a `NautilusBindings` handle.
- Signatures are only known at run time, and the thunks of an import that may throw are C++ functions for one signature.
  Such an import is therefore called through the `$call` function of the exporter, whose signature is always the same;
  the function itself is listed as an import too, so that linking checks its signature.
- A native callee that cannot throw reports an error with `nautilus_raise`. The intrinsic `core.check_raised`, which may
  throw, turns it into an exception where the builder asks for it. It is a registered intrinsic so that its thunk needs
  no name and an image that uses it stays portable.
- An image that has no `$call` functions, as one of the C++ API, gets them when the C API loads it. The executable keeps the
  module without them, so that saving it gives the same image. NIR does not record the sign of a 64-bit integer, so a
  loaded function takes an `I64` and a `U64` for each and returns an `I64`.

Rules of `ir.h`, where they add to or differ from §3:

- A module is built until `nautilus_ir_module_finish`, which encodes the functions, puts their blocks into the layout of
  [13 §6.3](13-nir-spec.md) (`passes::layoutBlocks`) and verifies them. Every other source of a module gives a finished and
  verified one, so there is no separate `nautilus_ir_verify`.
- A function builder draws a revision of its own for its blocks and values, so a value of another function is rejected
  while building too. Finishing renumbers them.
- `nautilus_ir_save` refuses a module with imports: the bundled bodies are those of the exporters that an engine linked,
  which only an executable has.
- Bindings and the resolver come with the options of a compile, as for the structured builder. `nautilus_ir_load` takes
  none, and what the image refers to is checked when it is compiled.
- An image is inspected without loading it by `nautilus_image_inspect` (`nautilus/c/image.h`) instead of a
  `nautilus_ir_inspect`.
- Types are the `NautilusType` of the structured builder. NIR has no signed types, so the types of values are reported
  as the signed ones and an operation has a flag; signatures tell the extension of narrow integers.
- An extension type is `NAUTILUS_TYPE_EXTENSION` plus its `TypeId`, which `nautilus_ir_extension_type` finds by name. Only
  `ir.h` takes one; the structured builder and `nautilus_executable_call` have the core types. `nautilus_image_inspect`
  reports `NAUTILUS_TYPE_EXTENSION` itself, because the ids of an image are local to it. Extension operations with
  immediates cannot be built yet. Backends other than `mlir` reject extension types until legalization (M3.7) gives them
  stack slots.
- An import that may throw is called through its `$call` function here as well. `nautilus_ir_compile` rejects others.
- The diagnostic code is a string of its own (`nautilus_last_error_diagnostic`); the function and the instruction are in
  the message.

## 2. Carried over from #531

- **Headers:**

  | Header | Content |
  |---|---|
  | `nautilus/c/common.h` | versioning, status codes, per-thread last error, strings, options, executables |
  | `nautilus/c/ir.h` | modules, function builders, every operation kind, inspection, verification, optimization, compilation by backend name |
  | `nautilus/c/engine.h` | engines configured once, many compiles, per-compile option overrides |

- **FFI rules:**
  - frozen fixed-width enums; unknown values are rejected, never undefined
    behavior;
  - one error convention: constructors return a handle or `NULL`; other
    fallible calls return a `NautilusStatus` and write through
    out-parameters; no C++ exception crosses the API;
  - `(pointer, length)` strings in and out;
  - copy-out list accessors; accessors never allocate;
  - abandonable builders; verification before passes and backends;
  - thread-safety and lifetime contracts per handle;
  - `nautilus_c_api_version()` plus header macros.
- **`ENABLE_C_API_SHARED_LIBRARY`:** one `libnautilus-c` that exports only
  `nautilus_*` symbols, so no C++ or LLVM symbols leak into the binding's
  process.

## 3. What changes on NIR

- **Handles.** Functions, blocks and values are ids into the flat
  sections; builders append instructions, inspection reads records.
  - Ids are valid for the builder or module **revision** that produced
    them. Every call that renumbers ids (`nautilus_ir_optimize`,
    `nautilus_ir_canonicalize`) bumps the module revision, because
    compaction and canonicalization renumber ids
    ([13 §7](13-nir-spec.md)). `nautilus_ir_save` canonicalizes a copy and
    leaves the module and its handles unchanged, so a finished module stays
    immutable and can be saved from several threads.
  - An id handle is `{u32 id, u32 revision}`. Revisions are drawn from one
    process-wide counter, so a handle used with another module is detected
    too. A stale or foreign handle is rejected with
    `NAUTILUS_STATUS_STALE_HANDLE`, never silently reinterpreted.
  - Module, builder, engine and executable handles are opaque pointers with
    an explicit `nautilus_*_destroy`. An executable keeps its module's code
    alive ([13 §4.4.1](13-nir-spec.md)); destroying the module handle first
    is allowed.
- **Opcodes and record layouts are versioned NIR wire values,** as defined in
  [13-nir-spec.md](13-nir-spec.md). The C enums
  map one-to-one, without #531's `switch` mapping layer between C and C++
  enums. Opcodes added later still surface as `NAUTILUS_IR_OP_UNKNOWN` to
  older bindings.
- **Extension ops and types** are addressed by name (`name@version`)
  through the registry ([04](04-extensions.md)). Their numeric ids are
  queried at run time.
- **Serialization:** `nautilus_ir_save`, `nautilus_ir_load` and
  `nautilus_ir_inspect` expose [07-serialization.md](07-serialization.md).
- **Naming and load environment** follow [07 §3](07-serialization.md)
  ("Where naming happens"):
  - `nautilus_engine_set_namer` installs a namer callback
    `(address, user) → (name, length)`, the C++ `SymbolNamer`, and
    `nautilus_engine_set_resolver` a resolver callback
    `(name, length, user) → address`, the `SymbolResolver`; both before the
    engine's first compile. A builder created for an engine applies its
    namer when it adds a `pointers` entry by address; an entry added by
    name is `Portable` (mode 1) directly.
  - `nautilus_ir_load` and the compile calls take a `NautilusBindings`
    (binding name → address, [07 §4](07-serialization.md)) and an optional
    resolver that replaces the engine's for that call; without the bindings
    an image that declares bindings is rejected with a status naming the
    first missing one.
  - `nautilus_ir_save` takes an optional namer that names only the entries
    still in mode 0; the image is re-checked for eligibility and written
    without native payloads if the namer changed it. Entries no namer names
    stay `ProcessLocal`, and the image is process-local.
- **Calls.** Compiled functions can throw: `invoke` keeps 0.3's exception
  semantics (D4) and checked division throws `ArithmeticException` (D10).
  A C++ exception unwinding through C frames is undefined behavior, so:
  - `nautilus_executable_call(exe, fn, args, nargs, ret)` calls a function
    through a C++ trampoline in the library that checks `args` (tagged
    `NautilusValue`s) against the function's signature, catches every
    exception, and returns `NAUTILUS_STATUS_EXCEPTION` with the exception's
    type and message in the per-thread last error;
  - `nautilus_executable_function_pointer` returns the raw entry point only
    for functions whose attributes include `noUnwind`
    ([13 §4.6.2](13-nir-spec.md), [06 §3](06-semantics.md)); for any other
    function it returns `NULL` and `NAUTILUS_STATUS_MAY_THROW`;
  - external callees written in C or another language are called from
    compiled code like any `invoke` target and must not unwind: a Rust
    panic or a `longjmp` across Nautilus frames is undefined. Bindings
    declare such callees `nothrow` ([13 §4.6.2](13-nir-spec.md)), which also
    lets their callers stay `noUnwind`. A may-throw external callee or
    `call.indirect` built through the C API names a capture thunk, a
    `pointers` entry of kind thunk that the builder adds by name and the
    resolver resolves (13 §5.7); may-throw intrinsic calls need none,
    because their thunk is registered with the intrinsic
    ([13 §4.6.1](13-nir-spec.md)).
- **Levels:** the builder of `ir.h` produces SSA-level NIR directly, and the
  verifier rejects pre-SSA constructs there. The structured builder (§1.1)
  records pre-SSA NIR and goes through the conversion.
- **Diagnostics:** `nautilus_ir_verify`, `nautilus_ir_load` and the text
  parser report the stable code of [13 §6.6](13-nir-spec.md) (`NIR-V`,
  `NIR-L`, `NIR-P`) in the last error, as a string and as its numeric part,
  with the function and instruction or block id.
- **Modules and call targets** follow [13 §4.4–§4.6](13-nir-spec.md): a
  builder names its module, marks functions exported or internal, declares
  imports by module name, function name, signature and assumed attributes,
  and adds external, imported and intrinsic callees, and read-only data
  objects. `nautilus_ir_save`
  writes a self-contained image that bundles every import
  ([13 §8.5](13-nir-spec.md)).

## 4. Exit criteria (M5)

- #531's test programs (strict C11) ported, on every backend.
- The shared-library export test is in the CI matrix.
- A save/load round trip through the C API, byte-identical to the C++ path,
  with a namer and a resolver set on the engine: a C-built module with
  external callees saves a `Portable` image and reloads in a fresh process;
  the same module saved with only a `nautilus_ir_save` namer gives a
  `Portable` image without payloads.
- A C program catches a division by zero and a throwing `invoke` callee as
  a status from `nautilus_executable_call`.
- A value handle kept across `nautilus_ir_optimize`, or used with another
  module, is rejected with `NAUTILUS_STATUS_STALE_HANDLE`; one kept across
  `nautilus_ir_save` stays valid.

## 5. Risks

- **The frozen C enums tie down NIR opcode numbering.** New opcodes are
  appended only; renumbering requires a major NIR version.

## 6. Stability

- **Within 0.4.x the C API is source- and ABI-compatible:** enums are
  append-only, struct layouts do not change, functions are only added, and
  `nautilus_c_api_version()` is checked against the header macros when a
  binding initializes: the majors must be equal and the library's minor at
  least the header's. A binding built against an older minor sees later
  enum values as `*_UNKNOWN` (§3).
- **New status codes** (`NAUTILUS_STATUS_STALE_HANDLE`,
  `NAUTILUS_STATUS_MAY_THROW`, `NAUTILUS_STATUS_EXCEPTION` and later ones)
  are appended; a binding treats an unknown status as a failure.
- **A NIR major version is a C API major version**
  ([13 §8.2](13-nir-spec.md)): it may renumber opcodes, so it changes the
  enums and therefore both source and ABI.
