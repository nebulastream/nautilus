# Engine Configuration and Backends

<!-- examples: given engine::NautilusEngine& engine, engine::Options& options -->

The `NautilusEngine` is the central entry point for compiling and executing Nautilus functions. It manages tracing, compilation, and backend selection.

## Creating the Engine

Create an engine with default settings or with custom options:

```cpp
#include <nautilus/Engine.hpp>

using namespace nautilus;

// Default configuration (MLIR backend, compilation enabled)
auto engine = engine::NautilusEngine();

// Custom configuration
engine::Options options;
options.setOption("engine.backend", "mlir");
auto tuned = engine::NautilusEngine(options);
```

## Registering Functions

Use `registerFunction` to trace, compile, and obtain a callable for any function that uses `val<T>` parameter types. The returned callable accepts and returns raw C++ types.

### Function Pointers

```cpp
val<int32_t> myFunc(val<int32_t> x) {
    return x + 1;
}

auto compiled = engine.registerFunction(myFunc);
int32_t result = compiled(5); // Returns 6
```

### Lambdas

Lambdas work the same way. Wrap the lambda in a `std::function` with the appropriate signature:

```cpp
std::function<val<int32_t>(val<int32_t>)> increment = [](val<int32_t> x) {
    return x + 1;
};

auto compiled = engine.registerFunction(increment);
int32_t result = compiled(5); // Returns 6
```

### Void Return Type

Functions that return void are also supported:

```cpp
void writeResult(val<int32_t*> output, val<int32_t> value) {
    output[0] = value;
}

auto compiled = engine.registerFunction(writeResult);
int32_t buffer = 0;
compiled(&buffer, 42); // buffer is now 42
```

### Registration Source Location

`registerFunction` (and `NautilusFunction`, `NautilusModule::registerFunction`) captures the call site it was written at via a defaulted `std::source_location` parameter -- no cost to the caller, no debug info required. Diagnostics raised while tracing the function name it (e.g. a rejected `region()` body), and `debug`, `perf` and `perf.sample` record it in the debug sections of the module.

This is where the function was *registered*, not necessarily where its body is *defined*. For `NautilusFunction{"f", fBody}` the two usually coincide; for `engine.registerFunction(myKernel)` the location is the call site in setup code, which may be far from `myKernel`'s own definition. Symbolising the callee's address to recover the true definition site would need debug info and a resolver lookup; that is a separate, opt-in enrichment (see `tracing.sourceLocations` in [options.md](options.md) and `SourceLocationResolver`), not what this parameter provides.

## Backend Selection

Nautilus supports three compilation backends. Set the backend through the `engine.backend` option.

### MLIR (Default)

The MLIR backend compiles through MLIR and LLVM to native machine code. It produces the best runtime performance and is the recommended backend for production use.

```cpp
options.setOption("engine.backend", "mlir");
```

### C++

The C++ backend generates compilable C++ source code. It is useful for debugging because you can inspect the generated code directly.

```cpp
options.setOption("engine.backend", "cpp");
```

### Threaded bytecode (`tbc`)

The `tbc` backend compiles to threaded bytecode (the former `bc` backend was removed in 0.4). Where the build and the system support it (Clang 19 or newer, x86-64 or AArch64, executable memory), it then copies pre-compiled machine code for each instruction together and runs that; otherwise it interprets the bytecode, which needs no native code generation and is portable across platforms. `tbc.mode=interp` always interprets: it compiles fastest and generates no machine code.

```cpp
options.setOption("engine.backend", "tbc");
```

## Disabling Compilation

For debugging purposes, you can disable compilation entirely. When compilation is disabled, registered functions execute directly through the `val<T>` wrappers without tracing or code generation. This is useful for verifying that a function produces correct results before investigating compilation issues.

```cpp
options.setOption("engine.compilation", false);
```

## Tiered Compilation and Promotion

Without `engine.backend`, the engine compiles in two tiers. `compile()` returns a module that runs on a fast **tier 0**
executable (`asmjit`, else `tbc`, else the interpreter). **Tier 1** code (`mlir`) is compiled in the background and
swapped in; the `ModuleFunction` handles you hold pick it up on their next call. By default this happens function by
function: a function is promoted when it was called often enough, and the others stay where they are
([Policy](#policy)). A call that is running when the swap happens finishes in the tier it started in, and superseded
code lives as long as the handles that resolved it. `engine.backend=<x>` pins one backend and compiles single-tier,
synchronously.

The tiers are set with `engine.tier0.backend` and `engine.tier1.backend`, each alone or both; a backend that is not built
fails when the engine is created.

### The promotion service

Each engine owns a **promotion service**: a pool of `engine.tiered.promotionThreads` worker threads (default a quarter
of the hardware threads, but at least two unless there is only one) that compile the tier 1 of all of the engine's modules. The workers are created
with the first promotion, run at a lower OS priority than your threads, and live as long as the engine, so the number
of threads stays the same however many modules you compile, and the state a backend keeps per thread (the MLIR context
and target machines) is reused by every promotion after a worker's first. `engine.tiered.maxQueuedPromotions` caps how
many promotions may wait: a module beyond the cap stays on tier 0 with the status `skipped`. With the
[cache plugin](cache-plugin.md) the promotion is queued again when an equal module is compiled.

A promotion whose module is dropped is cancelled: it is dropped when a worker dequeues it, and a running one ends at the
next stage boundary of the backend (after the MLIR generation, after the LLVM optimization), installing nothing.
Destroying the engine cancels the queued promotions and waits only for the compiles that are running, at most one per
worker. No lock is held while waiting, so `compile()` on other threads is never held up by a wait.

With the policy `eager` the promotion is queued right after the trace was converted, **before** the tier-0 code
generation, so a tier 1 that finishes first is installed and the late tier-0 executable is dropped.

### Tier 0 with the optional passes

The compile that `compile()` waits for runs no optional passes, such as the [loop vectorizer](vectorization.md). If one
that you turned on has something to do in a module, the promotion of the module (the policy `eager`, `promote()`, or
the only function of a module becoming hot) first compiles the module again with the tier-0 backend and the passes, and installs that as the new tier 0. This takes a fraction of a millisecond, where tier 1 takes
10 or more, and it goes ahead of all tier-1 compiles that wait. Then tier 1 follows as usual. The status stays `queued`
and the tier `tier0` meanwhile; the statistics say `tier0-optimized`. `engine.tiered.optimizeTier0=false` turns the
step off.

If both tiers have the same backend, for example in a build without MLIR, only the modules for which an optional pass
has something to do are promoted: from that backend without the passes to the same one with them. All others are
compiled once.

### Policy

`engine.tiered.promotion` selects what is promoted, and when:

- `hot` (default): each **function** alone, once it was called `engine.tiered.hotThreshold` times (32) through its
  handles. The promotion compiles the function and what it calls, not the module, so a function that is never hot costs
  no tier-1 compile, and a module that is used twice costs none at all.
- `eager`: the whole module, right after conversion. Use it if every function should be optimized as soon as possible,
  whether it is called or not, or to measure tier-1 code.
- `manual`: nothing on its own; nothing is counted.

With every policy `CompiledModule::promote()` promotes the whole module in one compile; `promote()` from several
threads at once queues one job. With `hot` and `manual`, `promote(name)` promotes one function. A function that is
promoted by hand gets no variants ([below](#specialized-variants)): those come from the calls that made it hot.

While a function runs tier 0 under `hot`, its handle counts the call and records the integer arguments, which costs a
few stores per call. Promoted code is not counted. Calls from one function of a module to another, calls through an
import, and calls through a raw function address are not counted: promote such a module with `promote()`, or use
`eager`. Calls through the [C API](c-api.md) are counted like those of a handle.

`engine.tiered.promotionDelayMs` holds the tier-1 compile of an `eager` promotion back. Set it if many modules live
only for a few milliseconds: one that is dropped within the delay costs no tier-1 compile, whereas without the delay it
may be cancelled halfway. `waitForPromotion()` and `waitForPromotions()` wait for the delay as well. With the other
policies there is no delay. The engine keeps the IR of a module that waits, so do not set more than you need: some
100 ms are plenty.

### Specialized variants

A function that becomes hot is also compiled for the arguments it was called with (`engine.tiered.specialize`, on by
default). The handle recorded every integer and `bool` argument of the counted calls. An argument that had the same
value on all of them becomes a constant in a second compile of the function, a **variant**, in which the branches that
the value decides are gone:

```cpp
val<int64_t> scale(val<int32_t> mode, val<int64_t> x) {
    if (mode == 0) { return x + 1; }
    if (mode == 1) { return x * 2; }
    return x - 7;
}
// called with mode == 1 every time: the variant is `return x * 2`
```

- The handle checks the arguments before every call (one comparison per bound argument) and runs the variant only if
  they match; every other call runs the promoted, unspecialized code. A variant therefore never changes a result.
- Only arguments that **steer** the function are bound: those that decide a branch or a `select`. `x` above stays free
  even if it was `5` on every counted call, so the variant serves every `x`.
- Arguments that keep missing the variants with the same values (`engine.tiered.hotThreshold` calls in a row) get a
  variant of their own, up to `engine.tiered.maxVariants` (2) per function. Values that alternate get none.
- With the [specialization plugin](specialization.md) linked, an argument that varied but always had the same sign
  (positive, not negative, negative) gets a variant for that sign: comparisons that the sign decides fold, and a
  division by an argument that is positive is not checked for zero.
- Pointers and floating-point arguments are never bound. Up to eight parameters are looked at.
- A function that calls itself, directly or through the functions it calls, gets no variant: its own calls would not
  pass the check.

To specialize for values you know before the first call, use `nautilus_assume_constant` or a
[specialized module](specialization.md) instead; variants are for what only the calls show.

### Status

<!-- example: given engine::NautilusModule& module -->

```cpp
auto compiled = module.compile();

compiled.tier();             // Tier::interpreted, Tier::tier0 or Tier::tier1
compiled.promotionStatus();  // {PromotionState::queued, ...}: none, queued, running, done, failed, cancelled, skipped
compiled.waitForPromotion(); // waits for this module only; with a timeout, returns false if it passed
compiled.promote();          // queue the promotion of the whole module now
compiled.promote("sum");     // queue the promotion of one function

// one function: .tier, .promotion, .calls (counted before it was promoted),
// .variants (the constraints of each: {parameter, low, high}), .guardFailures (calls that no variant accepted)
auto status = compiled.functionStatus("sum");

engine.waitForPromotions();  // waits until no promotion of the engine is queued or running
```

With the policy `hot`, `tier()` is `tier1` once every function was promoted, and `promotionStatus()` adds the functions
up: `queued` or `running` while one of them is compiled, `done` when all are promoted, the status of the first one that
failed, and `none` while the rest is simply not hot. `waitForPromotion()` waits for what is queued or running; right
after `compile()` that is nothing. `functionStatistics(name)` has the statistics of a function's own compiles
(`tiering.function`, `tiering.calls`, and `tiering.variant`, `tiering.foldedBranches` for a variant), and `explain()`
lists every function with its tier, calls and variants.

A promotion that throws leaves the module, or the function, on tier 0 with the status `failed` and the message in
`promotionStatus().error`; it is logged and not retried, except by the [cache plugin](cache-plugin.md), which tries it
again when an equal module is compiled, up to three times in total. `engine.logStatistics` and `NAUTILUS_STATISTICS_FILE`
report a promotion as its own compile: the unit ID is the tier-0 one plus `_tier1`, `compilation.tier0UnitId` links the
two, and `promotion.queueMs`, `promotion.compileMs`, `promotion.timeToTier1Ms` and `promotion.status` (with
`promotion.error` on failure) describe it.

`engine.tiered.backgroundPromotion=false` is a deprecated alias that compiles single-tier with the tier-1 backend; it
wins over `engine.tiered.promotion` when both are set, with a warning. Prefer `engine.backend`.

## Modules

When you need to compile multiple functions together into a single compilation unit, use modules. All functions registered with a module share one IR graph and are compiled by the same backend in one pass.

```cpp
auto module = engine.createModule();

module.registerFunction<val<int32_t>(val<int32_t>)>("inc",
    [](val<int32_t> x) { return x + 1; });

module.registerFunction<val<int64_t>(val<int64_t>, val<int64_t>)>("sum",
    [](val<int64_t> a, val<int64_t> b) { return a + b; });

auto compiled = module.compile();

auto inc = compiled.getFunction<int32_t(int32_t)>("inc");
auto sum = compiled.getFunction<int64_t(int64_t, int64_t)>("sum");

int32_t r1 = inc(5);      // Returns 6
int64_t r2 = sum(10, 20); // Returns 30
```

The `registerFunction` template parameter specifies the val-typed function signature (e.g., `val<int32_t>(val<int32_t>)`), while `getFunction` uses the corresponding raw C++ signature (e.g., `int32_t(int32_t)`).

### Reusing One Engine for Many Modules

A single engine is designed to be reused to compile many modules over its lifetime. The engine owns the
compiler infrastructure (and shared arenas); each `CompiledModule` owns its executable and frees it — together with
its JIT-allocated code memory — when the module is destroyed, while the engine stays alive and ready to compile more
modules.

<!-- example-context
val<int32_t> myFunc(val<int32_t> x);
-->

```cpp
engine::NautilusEngine engine; // build once

for (int query = 0; query < 1000; query++) {
    auto module = engine.createModule();
    module.registerFunction("execute", myFunc);
    auto compiled = module.compile();
    // use compiled ...
} // each `compiled` (and its executable) is freed here; the engine lives on
```

### Named Modules and Imports

A module with a name is registered with its engine when it is compiled, and modules compiled after it can call its
functions. Use this to compile a library of functions once and share it among many queries:

```cpp
auto math = engine.createModule("lib.math");
math.registerFunction<val<uint64_t>(val<uint64_t>)>("hash", [](val<uint64_t> x) { return x * 31 + 7; });
auto lib = math.compile();                       // registered as "lib.math"

auto query = engine.createModule("nes.query42");
auto hash = query.importFunction<uint64_t(uint64_t)>("lib.math", "hash");
query.registerFunction<val<uint64_t>(val<uint64_t>)>("run", [hash](val<uint64_t> x) { return hash(hash(x)); });
auto compiled = query.compile();                 // links "lib.math"."hash"
```

`importFunction` takes the *raw* signature of the function. The call is traced as a call through an import slot, a
cell that holds the entry point of the exporter's current code, so the exporter can be promoted to another tier without
recompiling the importer: the engine points the slot at the new code, and calls that are running finish in the old.

`compile()` links the imports and fails with a `link::LinkError` that names the import if the module is not
registered or not compiled, the function is not exported, its signature is not exactly the one imported (extension
kinds of narrow integers included), the export does not give the guarantees the import assumes, or the import graph
would have a cycle. Nothing is bound when a link fails, and the name of the module that failed stays free.
`importFunction` checks the signature at once if the exporter is already compiled.

* A name refers to one module of an engine; compiling a second module under a registered name fails.
* An importer pins its exporters: letting go of the exporter's `CompiledModule` keeps it (and its name) alive until the
  last module that imports from it is gone.
* Imports take over the guarantees the export gives (`module.setFunctionAttributes("hash", attributes)` declares
  them for a function, as `invoke(attributes, ...)` does for a native one). Pass `FunctionAttributes` to
  `importFunction` to assume less, or more, which the link then checks. A call that may throw goes through a thunk that
  carries the exception across the tiers, whichever the exporter's current tier is.
* Every backend links imports. An engine that interprets (`engine.compilation=false`) calls the exporter by name.

### Memory Use of a Long-Running Engine

Tracing and IR construction take their memory from arenas, which draw fixed-size chunks (64 KiB up to 1 MiB) from one
pool per engine. A request above half a chunk gets a dedicated allocation that is freed when its compilation ends.
The pool keeps at most `engine.arena.retainedBytes` (8 MiB by default) idle: chunks beyond that go back to the OS at
once, idle chunks give up their pages after 200 ms and are unmapped after 5 s. Call `NautilusEngine::trimMemory()` to
give all idle chunks back immediately, for example under memory pressure, and read the pool's counters (bytes held and
in use, peak, chunks trimmed) with `NautilusEngine::arenaStatistics()`. An embedder that wants to charge compiler
memory to its own budget passes a `common::ChunkProvider` to the engine's constructor.

### Per-Module Options

Options have two scopes (see [options.md](options.md)): engine-wide options configure the built-once compiler
(backend, tiers, promotion mode — these cannot change per module), while the per-compile *module* options
(`dump.*`, `ir.*`, `optimizationLevel`, debug info, tracing flags, ...) can be overridden for an individual
module. A module inherits all engine-wide values and overrides only what it sets.

Override options when creating the module, or with `setOption` before compiling:

<!-- example-context
val<int32_t> myFunc(val<int32_t> x);
-->

```cpp
// Engine-wide defaults
engine::Options options;
options.setOption("optimizationLevel", 3);
engine::NautilusEngine engine(options);

// Module A inherits the engine defaults (optimizationLevel = 3)
auto moduleA = engine.createModule();
moduleA.registerFunction("execute", myFunc);
auto compiledA = moduleA.compile();

// Module B overrides a single option for itself only
engine::ModuleOptions overrides;
overrides.setOption("optimizationLevel", 0);
auto moduleB = engine.createModule(overrides);
moduleB.registerFunction("execute", myFunc);
auto compiledB = moduleB.compile();

// ...or override after creation:
auto moduleC = engine.createModule();
moduleC.setOption("dump.after_nir_conversion", true);
```

## Saving, Loading and Reusing Modules

A compiled module keeps its canonical NIR, so it can be saved, inspected and compiled again on another engine, with
any backend and without tracing (design: [serialization](plans/nautilus-0.4/07-serialization.md)).

<!-- example: given engine::CompiledModule& compiled, RuntimeBindings& bindings -->

```cpp
#include <nautilus/ModuleImage.hpp>

auto image = nautilus::saveModule(compiled);               // a self-contained NIR image (std::vector<uint8_t>)
auto info = nautilus::inspectModule(image);                // names, signatures, bindings, pointers; nothing is compiled
nautilus::engine::NautilusEngine other(options);
auto loaded = nautilus::loadModule(other, image, bindings); // compiles the image: tier 0 now, tier 1 by promotion
auto sum = loaded.getFunction<int64_t(int64_t*, int64_t)>("sum");
```

* **Self-contained.** `saveModule` bundles every module the saved one imports from, as internal functions, so the image
  loads in an engine that has never seen the exporter. Saving again gives the same bytes.
* **Signatures are checked** when you ask a loaded module for a function: the width of the result and of each parameter
  and, for a narrow integer, its extension (none, zero- or sign-extended) must be those of the image. NIR records no
  other signedness, so `int64_t` and `uint64_t` are not told apart; a type NIR has no word for (an enum) is not checked.
* **`ImageError`** carries the stable `NIR-L` code of a rejected image (`code()`), or none for a missing binding.
  `nautilus-nir-opt --inspect image.nir` prints the same facts for an image file.

### Artifacts: native code in the file

`saveArtifact(compiled)` writes the image together with machine code from the `mlir` backend. `loadModule` takes the
result like an image:

<!-- example: given engine::CompiledModule& compiled, engine::NautilusEngine& engine, RuntimeBindings& bindings -->
```cpp
auto artifact = nautilus::saveArtifact(compiled, {"generic"}); // code for every CPU of this architecture; the default is this CPU
auto loaded = nautilus::loadModule(engine, artifact.bytes, bindings);
```

* **When the code is used:** the same build of the application loads it, the CPU has the features, and the optimizing
  backend of the engine is `mlir`. Then nothing is compiled, and the module starts at tier 1
  (`artifact.payload=1` in the statistics). Otherwise the image is compiled and `cache.payloadRejected` says why.
* **When there is none:** `artifact.ineligibleReason` says why. A payload needs a portable module (see below), Linux on
  x86-64 or AArch64, a module compiled without `mlir.inline_invoke_calls`, and no operation of a plugin that `mlir` reaches
  through its fallback only (`extension.legalized`).
* **An artifact is executable input.** The checksum finds damage, not manipulation. Load only files that you would also
  load as a shared library.

The [cache plugin](cache-plugin.md) stores and finds artifacts by itself.

### Native addresses: portable or process-local

The addresses a traced module calls or reads (callees, destructors, capture thunks, host objects whose address was
traced) are `pointers` entries of the module. An entry nothing names is a raw address: the module, and its image, are
**process-local** and load only in the process that wrote them (`NIR-L014` elsewhere). To make them portable:

* `NautilusEngine::setSymbolNamer(namer)` and `setSymbolResolver(resolver)`, before the engine compiles anything (a later
  call throws `std::logic_error`). The tracer asks the namer as it creates each entry; a named entry is saved by name and
  looked up with the resolver at load. `SymbolTable` implements both for a list of functions and objects you register;
  `dlSymbolNamer()` and `dlSymbolResolver()` use the dynamic symbol table of the process.
* An address the namer does not name is looked up in the loaded ELF objects: the entry becomes the GNU build id of the
  object plus an offset, which resolves in any process running the same binary. This lookup is off unless the engine has
  a namer or `engine.pointers.buildId=true`, because it walks the loaded objects. Link with `-Wl,--build-id`.
* `saveModule(compiled, namer)` names the entries that are still raw only in the copy it writes.
* `loadModule(engine, image, bindings, resolver)` resolves the names with `resolver` instead of the engine's.

`compiled.explain().persistability` says whether a module can be saved portably and why not
(`artifact.eligible` and `artifact.ineligibleReason` in the statistics): a raw address (`pointer.processLocal`), a raw
process value or an integer that is an address of this process (`constant.rawProcessValue`,
`constant.encodedAddress`), or an extension payload that is not portable. A constant table made with `constData` is
data of the image and never blocks it. The check is made when someone asks, not on every compile.

### Runtime bindings

State the application owns (a hash table, a buffer, operator state) is reached through typed handles, so the module
does not contain its address:

<!-- example: given int64_t totalStorage -->

```cpp
#include <nautilus/RuntimeBinding.hpp>

nautilus::RuntimeBindings bindings;
auto total = bindings.bind<int64_t>("operator/17/total", &totalStorage);
auto module = engine.createModule();
module.setRuntimeBindings(bindings);            // a snapshot; later changes to `bindings` are not seen
module.registerFunction<val<int64_t>(val<int64_t>)>("add", [total](val<int64_t> d) {
	*total.get() += d;
	return *total.get();
});
```

Using a handle of another registry throws `std::invalid_argument` at compile time. The image records each binding's
identity, size and alignment, never an address: `loadModule(engine, image, bindings)` binds the identities to the objects
of that load (a missing or differently sized one is an `ImageError`), and another load can bind other objects.

## Runtime Options Reference

The following table lists all available runtime options.

### Engine Options

| Option | Default | Description |
|--------|---------|-------------|
| `engine.compilation` | `true` | Enables compilation of Nautilus functions. When `false`, all functions are executed directly through `val<T>` wrappers without tracing or code generation. Useful for debugging. |
| `engine.backend` | `mlir` | Selects the compilation backend. Valid values: `mlir`, `tbc`, `cpp`, `asmjit`. |
| `engine.normalizeFunctionNames` | `false` | Generates normalized function names (`runtimeFunc0`, `runtimeFunc1`, etc.) during tracing instead of using actual function names. Useful for deterministic output and testing. |
| `engine.foldStaticConstants` | `true` | Folds operations over values C++ already knows while tracing: constant pointer offsets (`ptr + 2` traces one `ADD` of a constant), the `* 1` of byte-pointer offsets, and the `CAST` of a literal in `val OP literal`. Set to `false` to trace them unfolded. See [options.md](options.md). |
| `engine.demangleFunctionNames` | `true` | Demangles C++ function names to human-readable format during tracing. When disabled, uses mangled names as-is. Ignored if `normalizeFunctionNames` is enabled. |
| `engine.resolveFunctionNames` | `false` (`true` if `debug`, `perf` or `perf.sample` is set) | Resolves the symbol names of called runtime functions (`dladdr` + demangling, after tracing and cached process-wide). `dladdr` can cost about 1 ms per callee in large binaries and names never change the generated code, so by default they are only resolved when the compiled code will be inspected; otherwise such callees are named `fnN`. Setting it explicitly overrides the default. |

### Dump Options

These options control the output of intermediate representations at various stages of the compilation pipeline.

| Option | Default | Description |
|--------|---------|-------------|
| `dump.all` | `false` | Dumps intermediate representations at all compilation steps. |
| `dump.after_nir_tracing` | `false` | Dumps the trace, as pre-SSA NIR. |
| `dump.copySites` | `false` | Dumps `copy_sites.txt`, the copies traced per C++ call site (see [options.md](options.md)). Not part of `dump.all`. |
| `dump.after_nir_conversion` | `false` | Dumps the IR (SSA NIR) that the backends compile. |
| `dump.after_mlir_generation` | `false` | Dumps the generated MLIR (MLIR backend only). |
| `dump.after_llvm_generation` | `false` | Dumps the generated LLVM IR (MLIR backend only). |
| `dump.after_cpp_generation` | `false` | Dumps the generated C++ code (C++ backend only). |
| `dump.console` | `false` | Outputs intermediate representations to the console. |
| `dump.file` | `true` | Writes intermediate representations to a temporary folder. |

### Graph Visualization Options

| Option | Default | Description |
|--------|---------|-------------|
| `dump.graph` | `false` | Dumps a graph representation of the IR to a file. |
| `dump.graph.type` | `graphviz` | Sets the graph format. Valid values: `graphviz`, `mermaid`. |
| `dump.graph.full` | `false` | When `true`, represents both data and control flow. When `false`, shows only the control flow graph. |

### MLIR Backend Options

| Option | Default | Description |
|--------|---------|-------------|
| `optimizationLevel` | `3` | Sets the optimization level for MLIR code generation (0--3). Also used by the `cpp` backend, where the default is `1`. |
| `mlir.enableMultithreading` | `true` | Allows the MLIR backend to use multiple threads during compilation. |
| `mlir.inline_invoke_calls` | `false` | Allows the MLIR backend to inline functions tagged with `NAUTILUS_INLINE`. |

## Debugging with Dump Options

To inspect what Nautilus generates at each stage of the compilation pipeline, enable dump options. The simplest approach is to dump everything to the console:

```cpp
engine::Options options;
options.setOption("dump.all", true);
options.setOption("dump.console", true);
auto engine = engine::NautilusEngine(options);
```

This prints the trace, its SSA form, and backend-specific output (MLIR, LLVM IR, C++ source, or bytecode) to standard output.

To inspect only a specific stage:

```cpp
options.setOption("dump.after_nir_conversion", true);
options.setOption("dump.console", true);
```

By default, `dump.file` is enabled, so intermediate representations are also written to a temporary folder even without `dump.console`.

### Visualizing the IR Graph

Enable graph output to produce Graphviz or Mermaid diagrams of the control flow and data flow:

```cpp
options.setOption("dump.graph", true);
options.setOption("dump.graph.type", "graphviz"); // or "mermaid"
options.setOption("dump.graph.full", true);        // include data flow edges
```

See [graphs.md](graphs.md) for detailed examples of generated graph visualizations.
