# Changelog

## 0.4.0 (unreleased)

[Migration guide](docs/migration-0.3-to-0.4.md)

### Changed behavior

- `val<bool>` converts to `bool` only in a condition or with a `static_cast` (#626). It converts to an arithmetic `val`
  without a branch.
- Integer division by zero and `MIN / -1` throw `nautilus::ArithmeticException`. Shift amounts are masked, and casts from
  floating point to integers saturate. All of this was undefined.
- `ptr - n` with a traced 32-bit unsigned `n` steps back; it moved the pointer forward by almost 2^32 elements (#627).
- A moved or cast `val` is a new variable: assigning to its source no longer changes it (`std::swap(a, b)` gave both the
  same value). A `std::vector<val<T>>` that grows inside `If`, `While`, `For` or `region()` therefore fails with
  `NAUT-T004`; `reserve` its capacity before.
- An operation that two paths reach with different operands fails with `NAUT-T006`; it used those of the first path on both.
  This is `1 + (c ? x : y)` with a native `?:` between two `val`s: use `select`, or copy into a `val` first. So does an
  `If(c ? a : b, …)`, and a call of another `NautilusFunction` per path.
- Traced code whose plain C++ state (a `bool`, a counter, a container) differs between two paths fails with `NAUT-T007`
  where the tracer sees it; it used what the first path did on both. `tracing.checkPaths=true` finds more of it, also in
  the arms of `If` and in `region()`, and is meant for tests.
- Promotions to tier 1 run on a few threads of the engine instead of one per module, and can be started by hand
  (`engine.tiered.promotion=manual`, `CompiledModule::promote()`).
- A function is promoted to tier 1 alone, once it was called 32 times through its handles, instead of its whole module
  right after `compile()` (`engine.tiered.promotion=hot`, the new default; `engine.tiered.hotThreshold`). A module whose
  functions are not called stays on tier 0, and `waitForPromotion()` right after `compile()` has nothing to wait for.
  `engine.tiered.promotion=eager` or `promote()` promote the module as before.
- The CMake option `ENABLE_SHORT_CIRCUIT_BOOL` is gone. The option `tracing.shortCircuit=true` of an engine or a module
  makes `&&` and `||` skip their right operand, without a branch of the tracer and also in interpreted functions
  ([migration](docs/migration-0.3-to-0.4.md#short-circuit-evaluation)).
- An installed Nautilus with the `mlir` backend looks for MLIR and warns if it is missing.
- `engine.compilation=false` works in the documented spelling, not only as `engine.Compilation`.
- Compiled code touches every page of a large stack frame, so that one that does not fit ends at the guard page of the
  stack and not in other memory. Stack objects of more than 1 GiB in one function are refused (`asmjit` on AArch64: 16 MiB).

- A `val<T>` is smaller, 8 bytes for a `val<int32_t>` and 16 for a pointer (24 before), and has no virtual functions:
  `val_base` is gone. `nautilus/any_val.hpp` has `val_view` and `any_val` for vals of several types behind one, with `isa`,
  `cast` and `dyn_cast` ([migration](docs/migration-0.3-to-0.4.md#vals-behind-val_base)).

### Added

- Array elements (`p[i]`, `*p`, a `val<T&>`) take every operator of the value: with a literal on the left, shifts, unary
  operators, `++` and `--`, `x &= p[i]`, and those of `bool` and pointer elements. Assignments return the reference.
- Operators that C++ has and `val` did not: all of `static_val`, `!`, `&&`, `||` and conditions on numbers, the order of
  `bool` and enum values, `select` of two types or with literals, comparisons and differences with raw pointers, and
  conversions of the arguments of `invoke`, `NautilusFunction` and `val<R(*)(Args...)>`.
- A new intermediate representation, NIR, and a compiler pipeline on it. Tracing, conversion and all backends use it.
- Specialized variants: a hot function is also compiled for the integer arguments that steered it, and a handle runs
  that code after it checked the arguments (`engine.tiered.specialize`, `engine.tiered.maxVariants`,
  `CompiledModule::functionStatus`, `promote(name)`). With the specialization plugin, also for the sign of an argument.
- Explicit control flow: `If`, `While`, `For` (`nautilus/control_flow.hpp`), and `ForEach` over a range or iterators whose
  `!=` is a `val<bool>`, such as a `val<std::vector<T>>`. The bounds of `For` can be numbers and have different types:
  `For(0, 2 * size, ...)`. `StaticFor` and `StaticForEach` are unrolled while tracing, also with `Break()` and
  `Continue()` in them. A function uses either these or native branches on `val`s; both in one function are an error
  (`NAUT-T010`). With the module option `tracing.requireExplicitControlFlow`, every native branch on a `val` is one.
- Loop attributes: `For`, `ForEach` and `While` take a `LoopAttributes` (`nautilus_set_loop_attributes` in C), with which
  one loop asks for vector code or refuses it, promises that its accesses do not overlap, and says how often LLVM should
  unroll it ([control-flow.md](docs/control-flow.md#explicit-control-flow)). A native `for` or `while` says the same with
  `annotateLoop` in its body.
- Named modules that import functions of other modules, and inlining across modules.
- Saving, inspecting and loading compiled modules (`nautilus/ModuleImage.hpp`), portable pointers and runtime bindings.
- Artifacts with native code (`saveArtifact`), on Linux x86-64 and AArch64.
- The cache plugin (`ENABLE_CACHE_PLUGIN`): compiled modules are reused in memory and between processes. With
  `engine.cache.relink` modules that differ only in addresses share native code without a cache directory.
- Declared effects of callees (`invoke<no_throw, pure, …>`), and `engine.checkDeclarations` to test them.
- Constant data objects (`constData`).
- Tracing diagnostics with stable codes (`engine.diagnostics`), and `CompiledModule::explain()`.
- A C API (`nautilus/c/`) in the library `nautilus-c-api`, and `libnautilus-c`.
- Extension types and operations for plugins. `val<vec<T>>` and `val<__int128>` use them, and work on every backend.
- The GPU plugin on NIR: parallel loops, launches, device memory and an emulator. CUDA is experimental.
- The WebAssembly plugin (`ENABLE_WASM_PLUGIN`): a compiled module or its image as a WebAssembly module, and a
  JavaScript library that calls it with typed arrays, strings and numbers ([guide](docs/wasm.md),
  [example](plugins/wasm/example/README.md)).
- Nautilus itself as WebAssembly, with a JavaScript API to compile functions in the browser and in Node, to WebAssembly
  ([guide](docs/wasm-engine.md)).
- The lint plugin (`ENABLE_LINT_PLUGIN`): clang-tidy checks for code that is traced wrongly or inefficiently (#625). Its
  check `nautilus-untraced-state-in-traced-branch` finds plain C++ state that a traced branch or an arm of `If` changes.
- A Claude Code plugin for users of Nautilus (`tools/claude-plugin/`), and an MCP server that compiles, runs and explains
  kernels in the sandbox of the playground (`tools/playground/`).

### Removed

- The `bc` backend; use `tbc`.
- The compiler pipeline of 0.3 with its trace, its IR and its passes, and their options: `ir.disable*`,
  `ir.enableLocalCSE`, `dump.after_tracing`, `dump.after_ir_creation`, `tbc.registerAllocator`, `tbc.coalescing`,
  `tbc.superinstructions`, `tbc.immediates`. Setting one logs a warning ([options](docs/options.md#removed-options)).
- `log::options` (`setLogAddresses`, `setLogStaticVars`, `setLogSourceLocations`), which configured the dumps of that IR.
- The plugin API of 0.3 (`IntrinsicRegistry`, `MLIRIntrinsicPlugin`, `AsmJitIntrinsicPlugin`), replaced by the extension
  registry.

### Deprecated

- `engine.Compilation`, `engine.tiered.backgroundPromotion`, `engine.Blob.CacheDir`, `engine.Blob.CacheKey`,
  `engine.backend=cuda` and `engine.backend=metal`.
