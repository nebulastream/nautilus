# Plugins: notes for agents

Each plugin is a separate library with `include/`, `src/` and `test/`, enabled
by an `ENABLE_<NAME>_PLUGIN` option in the top-level `CMakeLists.txt`.

| Plugin | What it adds |
|---|---|
| `std` | `val`-aware wrappers of standard-library functions (`docs/std-plugin.md`) |
| `simd` | `val<vec<T>>` vector types and operations (`docs/simd.md`) |
| `builtin` | prefetch, overflow-checked arithmetic, 128-bit integers (`docs/builtin.md`) |
| `specialization` | profiling and `assume` hints |
| `inlining` | LLVM-level inlining for the MLIR backend (needs MLIR) |
| `gpu` | CUDA and Metal backends (`ENABLE_GPU_PLUGIN`, off by default) |
| `profiling` | in-process perf counters and sampling (Linux) |

- Plugins register intrinsics and backend lowerings at static-initialization
  time (see `builtin/src/BuiltinPluginInit.cpp`). A lowering must behave
  exactly like the native fallback function.
- Each plugin's tests run as their own ctest directory:
  `ctest --test-dir build/<preset>/plugins/<name>/test --output-on-failure`.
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
