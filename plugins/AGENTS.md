# Plugins: notes for agents

Each plugin is a separate library with `include/`, `src/` and `test/`, enabled
by an `ENABLE_<NAME>_PLUGIN` option in the top-level `CMakeLists.txt`.

| Plugin | What it adds |
|---|---|
| `std` | `val`-aware wrappers of standard-library functions (`docs/std-plugin.md`) |
| `simd` | `val<vec<T>>` vector types and operations (`docs/simd.md`) |
| `builtin` | prefetch, overflow-checked arithmetic, 128-bit integers (`docs/builtin.md`) |
| `specialization` | `assume` hints, profiles and speculative, self-specializing functions (`docs/specialization.md`) |
| `inlining` | LLVM-level inlining for the MLIR backend (needs MLIR) |
| `gpu` | kernels on CUDA and Metal devices, and on the host for tests (`docs/gpu.md`; `ENABLE_GPU_PLUGIN`, off by default) |
| `profiling` | in-process perf counters and sampling (Linux) |
| `rust` | not a library but a cargo workspace: the Rust API on `libnautilus-c` (`docs/rust-api.md`; `ENABLE_RUST_PLUGIN`, off by default) |
| `cache` | finds the code of a module again, in memory and on disk (`docs/cache-plugin.md`; `ENABLE_CACHE_PLUGIN`, off by default, on in the presets) |
| `lint` | clang-tidy checks of the C++ code of users, no runtime library (`plugins/lint/README.md`; `ENABLE_LINT_PLUGIN`, off by default, needs `libclang-<version>-dev`) |

- Plugins register intrinsics and backend lowerings at static-initialization
  time (see `builtin/src/BuiltinPluginInit.cpp`). A lowering must behave
  exactly like the native fallback function.
- Each plugin's tests run as their own ctest directory:
  `ctest --test-dir build/<preset>/plugins/<name>/test --output-on-failure`.
- `simd.vec<T,N>` and `builtin.i128` are extension types: a value is an SSA value of NIR, not an address in a buffer, and
  their operations and the overflow checks are extension operations. The `extension-plugin` skill is the
  checklist for another one. A backend without a handler runs the expansion or calls the native fallback.
- The fallback defines what an operation computes, bit for bit (NaN operands and shift amounts included).
  `plugins/simd/test/VectorEquivalenceTest.cpp` compares every operation with it in three modes.
- A plugin change must pass its tests on every backend it has a lowering for.
- A plugin can add passes on NIR with `ExtensionRegistry::registerPass(PassInfo)` from a static initializer
  (`nautilus/src/nautilus/extensions/PassInfo.hpp`): at `afterConversion` or `beforeLowering`, *required* (part of the program's meaning, runs in
  every compile) or *optional* (runs where the optional core passes run, not on the tier-0 compile of a promoted module).
  Registration after the first engine throws. See `nautilus/test/pass-tests/PluginPassTest.cpp`.
- An extension operation or type that keeps a process address in its payload sets `portable = false` in its
  `ExtOpInfo`/`TypeInfo`: `scanEligibility` then reports `extension.nonPortable` and the module is not saved as a portable
  image. Constants and payloads must otherwise hold no addresses (use a runtime binding or a named pointer).
- D10/D11 apply to plugins: an integer division in a handler or fallback throws `ArithmeticException` (register it
  without `AttrNoUnwind`, so it gets a capture thunk), and shift amounts are masked to the width. Ask the operation for
  the sign with `ext::isUnsignedOp`; the `plugins-no-signed-types` ctest rejects `Type::ui*`.
- State what a callee does with `invoke<no_throw, ...>` (`nautilus/effects.hpp`); see `docs/functions.md`.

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
the runtime. Kernels exist in the NIR pipeline only; with `tracing.nirTracer=false` a launch throws.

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
- **Reference files** in `plugins/gpu/test/data/gpu-tests/`: delete the changed ones, run the test twice, read the diff, and commit
  them on their own.
- Nothing here can run CUDA. Do not claim more than "compiles with NVRTC, right results on the emulator".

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
  methods that call the operations by name (`plugins/extension.rs`). What may throw is an intrinsic of the plugin instead.
- Tests run each case on every backend that the library has (`tests/common/mod.rs`). A library with MLIR finds more:
  the lowerings of the plugins are used there only.
