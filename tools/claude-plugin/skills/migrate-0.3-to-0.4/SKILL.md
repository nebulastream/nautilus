---
name: migrate-0.3-to-0.4
description: Move an application or plugin from Nautilus 0.3 to 0.4. Use when a project upgrades Nautilus, when a build or test fails after the upgrade, or when code uses the bc backend, IntrinsicRegistry, MLIRIntrinsicPlugin, AsmJitIntrinsicPlugin or renamed engine options.
---

# Migrate from Nautilus 0.3 to 0.4

The guide is `docs/migration-0.3-to-0.4.md` in the Nautilus repository. Work in this order, one commit per step.

1. **Baseline.** Run the project's tests on 0.3 and note failures. Do not start from a red build.
2. **Upgrade and build.** Code that only uses `val<T>`, the engine and modules should compile. If it does not and is not a
   plugin, that is a bug in Nautilus: report it with a small example.
3. **Options.** Search the project:
   ```bash
   grep -rnE '"engine\.Compilation"|backgroundPromotion|engine\.Blob\.|"bc"|bc\.|ENABLE_BC_|"(cuda|metal)"' .
   ```
   Replace `engine.Compilation` by `engine.compilation`, `backgroundPromotion=true` by `engine.tiered.promotion=eager`,
   `backgroundPromotion=false` by `engine.backend=<tier-1 backend>`, `engine.Blob.CacheDir` and `CacheKey` by
   `engine.cache.directory` and `engine.cache.key`, `bc` by `tbc`, and `engine.backend=cuda` or `metal` by `gpu.device`.
4. **Arithmetic.** Look at each integer `/` and `%` on `val`s whose divisor can be 0. It throws
   `nautilus::ArithmeticException` now. Decide per place: test the divisor in the traced code, or catch the exception at
   the call. Casts from floating point saturate, and shift amounts are masked.
5. **Dumps and removed options.** Tests that compare trace or IR text need new expected files, from
   `dump.after_nir_tracing` and `dump.after_nir_conversion`. Remove the options that `docs/options.md` lists under "Removed
   options"; the engine warns about each one that is still set.
6. **Plugins.** The old plugin classes are gone. Follow `plugins/AGENTS.md`; port one intrinsic with its native fallback
   first, run the tests on every backend, then add the backend handlers. Integer types have no sign: take it from the
   operation.
7. **Test on all backends** the project uses, and with the default tiers.

If a result differs, run the function with `engine.compilation=false`, which interprets it, and on another backend. If only
one backend differs, or the interpreter disagrees with all of them for a reason that is not in step 4, reduce it to a
small function and report it.
