# Plugins: notes for agents

Each plugin is a separate library with `include/`, `src/` and `test/`, enabled
by an `ENABLE_<NAME>_PLUGIN` option in the top-level `CMakeLists.txt`.

| Plugin | What it adds |
|---|---|
| `c-api` | building, compiling and calling functions from C (`docs/c-api.md`), and `libnautilus-c` for bindings |
| `std` | `val`-aware wrappers of standard-library functions (`docs/std-plugin.md`) |
| `simd` | vector types and operations on NIR, `val<vec<T>>` (`docs/simd.md`) and the loop vectorizer (`docs/vectorization.md`) that write them |
| `builtin` | prefetch, overflow-checked arithmetic, 128-bit integers (`docs/builtin.md`) |
| `specialization` | `assume` hints, profiles and speculative, self-specializing functions (`docs/specialization.md`) |
| `inlining` | LLVM-level inlining for the MLIR backend (needs MLIR) |
| `gpu` | kernels on CUDA and Metal devices, and on the host for tests (`docs/gpu.md`; `ENABLE_GPU_PLUGIN`, off by default) |
| `profiling` | in-process perf counters and sampling (Linux) |
| `rust` | not a library but a cargo workspace: the Rust API on `libnautilus-c` (`docs/rust-api.md`; `ENABLE_RUST_PLUGIN`, off by default) |
| `cache` | finds the code of a module again, in memory and on disk (`docs/cache-plugin.md`; `ENABLE_CACHE_PLUGIN`, off by default, on in the presets) |
| `aot` | compiles modules ahead of time into objects and C headers for programs that link `nautilus-rt` only (`docs/aot.md`): the library, `nautilus_add_aot_library()`, and the tool `nautilus-aot` (target `nautilus-aot-tool`) |
| `wasm` | WebAssembly modules from compiled modules (`docs/wasm.md`; `ENABLE_WASM_PLUGIN`, off by default, on in the presets) |
| `lint` | clang-tidy checks of the C++ code of users, no runtime library (`plugins/lint/README.md`; `ENABLE_LINT_PLUGIN`, off by default, needs `libclang-<version>-dev`) |
| `wasm/engine` | the build of Nautilus itself for WebAssembly: the backend `wasm`, and a JavaScript API on the C API (`docs/wasm-engine.md`; with Emscripten only) |

- **The C API of a plugin** is `nautilus/c/<plugin>.h`, and its source is added with `nautilus_plugin_c_api()`, which exists
  if `c-api` is built. The recorder is `nautilus/src/nautilus/tracing/nir/ModuleRecorder.hpp` in the core, a part of the tracer.
- Plugins register intrinsics and backend lowerings at static-initialization
  time (see `builtin/src/BuiltinPluginInit.cpp`). A lowering must behave
  exactly like the native fallback function.
- Each plugin's tests run as their own ctest directory:
  `ctest --test-dir build/<preset>/plugins/<name>/test --output-on-failure`.
- `simd.vec<T,N>` and `builtin.i128` are extension types: a value is an SSA value of NIR, not an address in a buffer, and
  their operations and the overflow checks are extension operations. The `extension-plugin` skill is the
  checklist for another one. A backend without a handler runs the expansion or calls the native fallback.
- The fallback defines what an operation computes, bit for bit (NaN operands and shift amounts included).
  `plugins/simd/test/VectorEquivalenceTest.cpp` compares every method of `val<vec<T>>` with its fallback in three modes.
- A plugin change must pass its tests on every backend it has a lowering for.
- A plugin can add passes on NIR with `ExtensionRegistry::registerPass(PassInfo)` from a static initializer
  (`nautilus/src/nautilus/extensions/PassInfo.hpp`): at `afterConversion`, `afterInlining`, `beforeLowering` or `legalization`, *required* (part of the program's meaning, runs in
  every compile) or *optional* (runs where the optional core passes run, not on the tier-0 compile of a promoted module).
  Registration after the first engine throws. See `nautilus/test/pass-tests/PluginPassTest.cpp`.
- An extension operation or type that keeps a process address in its payload sets `portable = false` in its
  `ExtOpInfo`/`TypeInfo`: `scanEligibility` then reports `extension.nonPortable` and the module is not saved as a portable
  image. Constants and payloads must otherwise hold no addresses (use a runtime binding or a named pointer).
- D10/D11 apply to plugins: an integer division in a handler or fallback throws `ArithmeticException` (register it
  without `AttrNoUnwind`, so it gets a capture thunk), and shift amounts are masked to the width. Ask the operation for
  the sign with `ext::isUnsignedOp`; the `plugins-no-signed-types` ctest rejects `Type::ui*` (except in `c-api`, a front end).
- The inliner (`plugins/inlining/src/LLVMInliningUtils.cpp`) keeps one library module per process: every function that a
  module called so far, with the marked functions it calls already inlined. A compile links the bodies that it calls
  from there. Spliced functions are internal, so nothing of them is left in the object but their inlined copies.
- The pass of the inliner (`plugins/inlining/pass/InliningUtils.cpp`) takes a body before clang vectorizes it. While
  functions are put together, a symbol of the application is named by its address; library functions get their own names
  back last (`nameLibraryFunctions`), and only if `systemSymbolAddress` finds the same address, as a saved payload must.
  A change of the bitcode needs a new version in `NAUTILUS_INLINE` (`nautilus/inline.hpp`), and the objects compiled again: no build
  system notices that the pass changed.
- State what a callee does with `invoke<no_throw, ...>` (`nautilus/effects.hpp`); see `docs/functions.md`.

## The SIMD plugin

One set of vector operations ([13 §5.12](../docs/plans/nautilus-0.4/13-nir-spec.md)) with two front ends. The core knows
nothing about vectors: a program without the plugin has no types, no operations and no passes for them.

| Path | Content |
|---|---|
| `plugins/simd/src/vector/VectorOps.*` | the types, the operations, their verifier, and the intrinsics that expansions call |
| `plugins/simd/src/vector/Vectorize.cpp` | the loop vectorizer (`simd.vectorize`): recognizes a loop once, refuses it or writes the vector loop into the function. The comment at the top is the design |
| `plugins/simd/src/vector/LegalizeVectors.cpp`, `plugins/simd/src/vector/VectorTarget.*` | expands what a target does not lower; which operations those are and how wide its vectors are |
| `plugins/simd/src/vector/VectorsInMemory.*`, `plugins/simd/src/vector/VectorFunctions.*` | the expansion for `tbc`: vectors in slots of the frame and one call of a native function per operation. A new operation needs its function there |
| `plugins/simd/src/backends/` | the lowerings for `mlir` (`vector` and LLVM intrinsics), x86-64 (AVX-512 and AVX2) and AArch64 (NEON) |
| `plugins/simd/src/VectorRecorder.hpp` | which operations each method of `val<vec<T>>` records; `NamedOperations.cpp` has them by name for the C API (`simd.add_f32x8`), and Rust uses those |
| `plugins/simd/src/vector.cpp`, `plugins/simd/src/VectorFallbacks.hpp` | `val<vec<T>>` on the recorder, and the fallbacks that it calls outside of a trace |

- **A new operation** needs: the row in the spec, `VectorOps.cpp`, a case in the reference evaluator of the tests
  (`plugins/simd/test/common/VectorEval.hpp`), an expansion, the lowerings with `VectorTarget::legal` (a lowering must do what
  `legal` promises), and a case in `VectorOpsBackendTest.cpp`, which runs every operation on every shape and backend.
- **`val<vec<T>>` computes the same bits everywhere.** The fallbacks define them; `VectorValueTest.cpp` and
  `VectorEquivalenceTest.cpp` compare them with every backend, for NaN, `-0.0`, the smallest integers and huge shifts too.
- **The library `nautilus-simd-nir`** (operations, passes, evaluator tests) needs no engine and no backend; keep it so.
- **The vectorizer changes no result.** Not the order of a float sum, not a byte outside of what the scalar loop
  writes, not an access that a branch guards. A new pattern needs a kernel in `plugins/simd/test/common/VectorKernels.hpp`,
  which runs against the evaluator with random, short and overlapping columns (`VectorizeTest.cpp`) and on every backend
  (`VectorizeBackendTest.cpp`). Check that a test notices when you remove the check that you added.
  An access that must not happen shows only when it traps: extend the test with unmapped pages in
  `VectorizeBackendTest.cpp` with it.
- **`simd.end` is a hint.** Passes after the vectorizer may move vectors across it; `LegalizeVectors.cpp`, which runs
  last, drops it where a vector is live. Do not rely on its position in between.
- **512-bit operations slow down scalar float adds beside them** (Intel, port 1 closed), so loops with an ordered float
  sum use at most 32 bytes. Measure with 0%, 1%, 50%, 99% and 100% of the rows kept: each has its own bottleneck.
- **The pass runs where compile time counts.** Look at a loop once, keep per-value data in the flat tables of `Table.hpp`
  and refuse a loop before writing any code for it. Measure a change with callgrind (skill `perf-investigation`).
- **A loop that vectors make slower stays scalar** (`judge` in `Vectorize.cpp`): `VectorTarget::slowLanes` names CPUs without
  masked and compressing accesses (NEON), `vectorizesItself` the backend that does simple loops as well (`mlir`). Check a
  change with `nautilus-simd-speed`; CI prints its table for ARM. `simd.isa=neon` turns the first rule off for tests.
- **A new operation in a step needs a cost** (`costOf`): `findSkip` leaves a step early if no row passes a filter and what
  follows is worth the branch. Measure at 0%, 3%, 10% and 25% of the rows kept: the branch is mispredicted most at 10%.
- **Masks are cheap, not free:** build them with `maskAnd` and `maskOr`, which leave out what cannot change a mask.
- **Reference IR** (`plugins/simd/test/data/llvm-ir`, `-DENABLE_LLVM_IR_TEST=ON`, `nautilus-simd-llvm-ir-test`): update it
  with `s/update-test-references.sh`, read the diff, and commit it on its own.

## The specialization plugin

- **Assume hints** are calls of empty stubs. `specialization/src/AssumptionPass.cpp`, a required `beforeLowering` pass, turns
  them into facts on the SSA NIR and removes them; it returns early for `mlir`, whose handlers emit `llvm.assume`.
  A fact holds in the blocks its call dominates, so the pass walks the dominator tree and undoes what it learned on the
  way up. Do not fold hints in the tracer: a path without the hint may merge into code recorded behind it.
- A rule for a new operation goes into `binaryFact`/`castFact` (`ValueFacts.hpp`); the test "derived facts contain
  every result" checks them against the reference evaluator.
- **Speculation** is a tracing technique: a failed guard sets a `static_val` (`SpeculationScope`), so what follows is
  recorded as operations of its own. Two rules keep replays consistent: a profile is read once per compile
  (`SpecializationContext::decisionFor`), and a guard in a nested tracer (region, arm) does not change the outer scope.
- `missedValue`, `missedRange` and `missedCondition` are known to the pass, so that specialized code is folded even without
  hints. A new kind of guard needs its function in the table of `assumeCallees`.
- **The life of a function** is in `specialization/src/SpecializedModule.cpp`. Rules to keep: a call never waits for a compilation or
  fails because of one (`specializeForCall` is `noexcept`), and costs one atomic load and two compares on top of the code; the
  lock order is the ticket's mutex, `compileMutex_`, `stateMutex_`; `stateMutex_` is never held while compiling or calling the listener;
  a queued task refers to the `Ticket`, not to the module, which may be gone. A version is published by `current_` and freed only
  by the destructor and `releaseReplacedVersions`. Run the tests with `tsan` after a change.

## The GPU plugin

It is not a backend: the required pass `gpu.partition` (`plugins/gpu/src/partition/`) finds the launches in the SSA NIR and moves
the kernels, with the functions they call, into a device module. The host module goes on to the normal backend and calls
the runtime.

| Path | Content |
|---|---|
| `plugins/gpu/include/nautilus/gpu/` | `nautilus/gpu/gpu.hpp` (kernels, device operations, launch), `parallel.hpp` (`parallelFor` and `parallelReduce`, built on it), `memory.hpp` (buffers), `runtime.hpp` (devices, errors), `intrinsic_targets.hpp` (the C functions behind them) |
| `plugins/gpu/src/partition/` | the pass, the rules `NAUT-G001`…`G009` (`DeviceProgram.cpp`), the in-process cache of device modules |
| `plugins/gpu/src/codegen/` | NIR → CUDA C++ / MSL: `Structurizer` (blocks → loops and ifs), `DeviceEmitter`, `DeviceBuiltins` (what each operation is in each dialect) |
| `plugins/gpu/src/runtime/` | `Device` and its implementations: `CudaRuntime` (driver and NVRTC through `dlopen`), `MetalRuntime.mm`, `Emulator` (fibers) for `cpu` and `emulator` |

- **A new device operation** needs: the C function and its fallback (`intrinsic_targets.hpp`, `plugins/gpu/src/gpu.cpp`), registration in
  `registerDeviceOperations()`, a spelling per dialect in `DeviceBuiltins.cpp`, a kernel in `plugins/gpu/test/common/DeviceFunctions.hpp`
  with its check in `deviceBehaviorTest`, and the shims in `plugins/gpu/test/shim/`.
- **Tests:** `deviceBehaviorTest` runs the same kernels and checks everywhere. `nautilus-gpu-execution-tests` runs it
  interpreted, on `cpu` and `emulator` with every host backend, and on the GPU of the machine;
  `nautilus-gpu-source-tests` compiles the generated CUDA and Metal sources with the host's Clang and runs them on the
  emulator; `nautilus-gpu-codegen-tests` compares reference files and compiles the CUDA source with NVRTC if it is found
  (`pip install nvidia-cuda-nvrtc-cu12`, its `lib` directory on `LD_LIBRARY_PATH`; `NAUTILUS_GPU_REQUIRE_NVRTC=1` in CI).
- **Fuzzer:** `nautilus-gpu-fuzz-replay` (`plugins/gpu/test/fuzz/GpuHarness.hpp`) runs the programs of the differential
  fuzzer as kernels on every device; ctest runs a small corpus. Options and replay as `nautilus/test/fuzz/README.md`.
- **Hardware validation:** `tools/gpu-validate/gpu-validate.py`, with its benchmark `nautilus-gpu-benchmark` and
  hand-written kernels; reports go to `plugins/gpu/validation/`. Without a GPU only `--dry-run` works, which measures
  nothing. Never write a report by hand.
- **Reference files** in `plugins/gpu/test/data/gpu-tests/`: update them with `s/update-test-references.sh`, read the diff, and
  commit them on their own.
- Nothing here can run CUDA. Do not claim more than "compiles with NVRTC, right results on the emulator".

## The WebAssembly plugin

Not a backend: it reads the SSA NIR that a compiled module keeps (as `saveModule` does) and writes a binary for another
engine. `plugins/wasm/src/WasmLowering.hpp` describes the lowering, `WasmWriter.hpp` has the opcodes and encodings.
Two passes run right before it, `IfConversion.*` (small ifs become `select`) and `LoopFunctions.*` (long loops become
functions, because an engine cannot replace the code of a running call); `VectorWriter.*` writes the operations `simd.*`.

- **Every operation is written by hand** in `WasmLowering.cpp`: a new operation of NIR needs a case in `emitExpression`, and
  in `movable` if it reads no memory and cannot throw. A value that `movable` allows is computed where its user is.
- **Small `if`s are replaced before the lowering** (`IfConversion.cpp`): the engines keep every branch of the binary. What a side
  may do is in `costOf`; an operation that can trap, call or be noticed does not belong there.
- **Long loops are functions of their own** (`LoopFunctions.cpp`): engines do not replace the code of a call that is running, so
  a loop returns after a number of iterations and is called again. Measure the first call of a function, not only the later ones.
- **Narrow integers are kept zero-extended.** What can set an upper bit is masked (`mask`), and what needs the sign extends
  first (`emitSigned`).
- **A `ptr` is an `i64` inside a function in both modes**, unless only the lower 32 bits of it are read. `analyzeWidths` finds
  such values, integers as well, and they are computed in `i32`. An operand is read with `emitValue` (all bits) or `emitLow`,
  and `forEachWideRef` has to say the same of it. `emitAddress`, `emitAbiValue` and `fromAbi` are the only places that know the
  width of an address.
- **No recursion over blocks or long chains of values**: the structure is written with a stack of actions, inlined values
  are cut at `MAX_INLINE_DEPTH`.
- **An intrinsic with an instruction** goes into `KNOWN_INTRINSICS`, if the instruction gives the bits of the fallback.
- **The JavaScript library** (`plugins/wasm/js`, no build step, no dependencies) learns the types from the section
  `nautilus`, which `interfaceJson` writes: change both, `index.d.ts` and, if an old library cannot read it, the version.
- **An intrinsic that a plugin adds** needs its fallback in `plugins/wasm/js/intrinsics.js` as well; `WasmIntrinsicsTest.cpp` calls all
  that are registered here and there, and fails for one that is missing or computes something else.
- **Tests:** ctest runs `run-nir.mjs` in Node.js on the corpus of `nautilus-nir-run` and on `plugins/wasm/test/data`, each with 32-
  and 64-bit addresses, own and imported memory, all through the JavaScript library; `library.test.mjs` tests what the corpus does not
  reach of it, and `wasm-example` runs the example. `WasmTest.cpp` compares traced functions with their native results. An
  engine without a needed feature is a skip, or a failure with `NAUTILUS_WASM_REQUIRE_NODE=1` (CI).

## The Rust API

`plugins/rust/` uses the C API only. What it lacks is added to the C API, not worked around.

| Path | Content |
|---|---|
| `plugins/rust/nautilus-jit-sys/` | the bindings, written by `bindgen/generate.sh` and committed, and a build script that finds or builds `libnautilus-c` |
| `plugins/rust/nautilus-jit/src/context.rs` | the function that is being built, in a thread-local stack; where a mistake was made; what the code has to keep alive |
| `plugins/rust/nautilus-jit/src/{val,control_flow,slice,ptr,invoke}.rs` | what staged code uses |
| `plugins/rust/nautilus-jit/src/{engine,module,executable,function}.rs` | what host code uses |
| `plugins/rust/nautilus-jit/src/plugins/` | one file per plugin, each behind a feature of its name |
| `plugins/rust/nautilus-jit-macros/` | `#[nautilus_jit::function]`: syntax only, it emits calls of the crate |

- After a change of a header in `nautilus/c/`, run `plugins/rust/bindgen/generate.sh`. CI compares the result.
- A safe function must not be able to cause undefined behavior, in the program or in the compiled code. If the caller has to
  promise something, it is `unsafe`.
- A type of a plugin (`simd.vec<T,N>`, `builtin.i128`) has a Rust type of its own that holds the value, a variable for it, and
  methods that call the operations by name (`plugins/extension.rs`; a composed operation if one is not enough, 04 §3.3.1). What may throw is an intrinsic of the plugin instead.
- Tests run each case on every backend that the library has (`tests/common/mod.rs`). A library with MLIR finds more:
  the lowerings of the plugins are used there only.

## The engine in WebAssembly

`plugins/wasm/engine` adds no operations; it makes the core run in WebAssembly, with the preset `wasm` and an activated Emscripten SDK.

| Path | Content |
|---|---|
| `plugins/wasm/engine/cmake/NautilusEngine.cmake` | what has to be set before the libraries are defined: none of the backends of the core, WebAssembly exceptions |
| `plugins/wasm/engine/src/WasmBackend.cpp` | the backend `wasm`: lowers with `WasmLowering.cpp` (`HostProcess`: addresses are constants), instantiates the binary on the memory and stack of the program (a 64-bit memory, or a 32-bit one if the program is linked with `-sMEMORY64=2`, as the package is), and puts its functions into the function table. Their indices are the function pointers; they are reserved before the lowering and given back with the executable |
| `plugins/wasm/engine/js/` | the JavaScript API, by hand on the exported C API, and its types. Everything that is specific to the ABI is in the helpers at the top of `index.mjs` |
| `plugins/wasm/engine/CMakeLists.txt` | the package `nautilus-engine`, and the options that every program with Nautilus links with |
| `plugins/wasm/engine/test/` | the tests of the JavaScript API, of its types (`tsc -p plugins/wasm/engine/test`), and that tracing C++ fails with an explanation |

- A change of the API needs `index.mjs`, `index.d.mts`, a case in both tests and `docs/wasm-engine.md`.
- A value of JavaScript (`any`) is a handle in compiled code (`handles` in `index.mjs`). Whoever makes one has to be in a
  call of compiled code, which frees it, or pin it. A closure in `index.mjs` that lives as long as compiled code must not
  hold the callback that built it; the test with `--expose-gc` notices.
- `f.object()` is a proxy whose reads and calls wait for their type (`Reference`). A new operation that can change what
  JavaScript sees, or that may not run, has to call `settle()` first; the test "in the same order" compares with JavaScript.
- No exception of JavaScript may unwind compiled code: `addCallback` catches it, and the call throws it again. C++ exceptions
  pass through compiled code (`NativeUnwind`).
- The tests of the C API and the `.nir` run programs of the core run there too (`ctest --preset wasm`), as targets of
  `plugins/wasm/engine/test`. `nautilus-nir-run` calls the functions through `invokeRaw` of the backend.
- The module `nautilus-engine` exports the functions of the C API that `index.mjs` names, and contains what they need. Look at
  the size of `nautilus-engine.wasm` after a change: a new use of the C API can link a part of the core that was left out.
- The core knows only two things of this build: C++ functions cannot be traced (`CompilationPipeline::compileToIR`), and
  nothing is promoted in the background (`TieredCompiler.cpp`). Keep it at that: what Emscripten lacks goes to `compat/`,
  and tests to `plugins/wasm/engine/test`.
- A function pointer must be called with the exact signature of its function: a cast that adds or drops parameters traps.
