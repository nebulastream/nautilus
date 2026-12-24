---
name: choose-backend
description: Choose the Nautilus backend, tiering, cache and artifact settings for an application. Use when asked which `engine.backend` to use, why compilation takes long or the first call is slow, how to reuse compiled queries between runs, or how to ship precompiled code.
---

# Choose how Nautilus compiles

Start with the defaults: no `engine.backend`. A module then runs on `asmjit` at once, and MLIR replaces its code in the
background.

| Situation | Setting |
|---|---|
| Interactive queries, a mix of short and long ones | the defaults |
| Most queries finish before the optimized code is ready | `engine.tiered.promotion=manual`, and `CompiledModule::promote()` for the long ones |
| Long-running code compiled once, or a benchmark | `engine.backend=mlir` |
| Only compile time matters | `engine.backend=asmjit` |
| An architecture without `asmjit` | nothing: the first tier is `tbc` there |
| Debugging the traced function | `engine.compilation=false` |
| Reading the generated code | `engine.backend=cpp` with `dump.after_cpp_generation=true` |

## Reuse compiled code

| Need | Use |
|---|---|
| The same module many times in one process | keep the `CompiledModule`; or the cache plugin, which finds equal modules by itself |
| Fast start of the next process | the cache plugin with `engine.cache.directory` |
| Skip tracing too | also `engine.cache.key` per module; it must change whenever the traced code would |
| Ship compiled code with the application | `saveArtifact(module, {"generic"})` and `loadModule` |
| Move code to another machine or backend | `saveModule` and `loadModule`: the image is compiled there, without tracing |

Modules that call native functions can be stored only if the addresses have names: use
`NautilusEngine::setSymbolNamer`, or `engine.pointers.buildId=true` with the linker option `-Wl,--build-id`. Reach
application state through parameters or runtime bindings, not through captured addresses.

## Measure before you change it

- `engine.logStatistics=true` prints the time per stage. If tracing dominates, change the traced code (skill
  `debug-trace`), not the backend.
- `CompiledModule::tier()` and `promotionStatus()` say which code runs.
- `cache.level` and `cache.payloadRejected` in `getStatistics()` say what the cache did.
- Call `waitForPromotion()` before you measure the run time of a tiered module.
