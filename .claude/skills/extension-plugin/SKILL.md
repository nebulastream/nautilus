---
name: extension-plugin
description: Add an extension type, an extension operation or an intrinsic to Nautilus from a plugin, with its native fallback, expansion, backend lowerings and tests. Use when a plugin needs a value type the core does not have (a vector, a wide integer, a decimal), an operation that has to be folded, merged or lowered specially, or a runtime function a backend should inline.
---

# Writing an extension plugin

Background: `docs/plans/nautilus-0.4/04-extensions.md` (design), `docs/plans/nautilus-0.4/13-nir-spec.md` §4.6.1 and
§5.11 (format). Copy from the plugin nearest to yours: `plugins/builtin/src/int128/int128.cpp` (a type of two 64-bit parts),
`plugins/simd/src/vector/VectorOps.cpp` (a parameterized type, operations for every instance of it, and a pass that expands them), `plugins/builtin/src/overflow/overflow.cpp` (operations on
core types), `plugins/specialization/src/assume.cpp` (operations without a result).

## 1. Which kind

| You need | Register | Notes |
|---|---|---|
| a runtime function that a backend may inline | an intrinsic, `ext::registerIntrinsicFor` | may throw; NIR sees a call with attributes |
| an operation that is merged, hoisted, folded or dropped | an operation, `ExtensionRegistry::registerOp` | never throws and is never a terminator |
| a name for the C and Rust APIs, if a call needs flags, immediates or several operations | a composed operation, `ExtensionRegistry::registerComposedOp` | exists only while code is recorded (04 §3.3.1); `plugins/simd/src/NamedOperations.cpp` |
| a value of a new layout | a type, `ExtensionRegistry::registerType` | at most 240 of them in a process |
| a rewrite of whole functions | a pass, `ExtensionRegistry::registerPass` | see `plugins/AGENTS.md` |

An operation that can fail (a checked division) is an intrinsic, not an operation: `extensionInvoke` calls it.

## 2. Register

From a static initializer: the first engine, parse or image load freezes the registry, and a later registration throws.

- [ ] Names are `<plugin>.<name>`, `<plugin>.<ctor><args>` for a type, and permanent: they are what an image stores.
      Raise `version` for a change; `minCompatibleVersion` says which old images still load.
- [ ] Register **every** instance of a parameterized type on every host. One the CPU lacks has `available = false`: an image
      with it loads and runs on the fallbacks, except in the signature of an exported function (`NIR-L017`).
- [ ] `TypeInfo::regClass`: `MultiPart` with `parts` 64-bit words, which the expansions work on, or a slot type (`Vector`, …)
      whose values are addresses after legalization.
- [ ] An intrinsic that can stay a call has a `linkName`, and its fallback is `extern "C"`, called `nautilus_<plugin>_rt_*`
      and in the library that `nautilus_plugin_runtime()` makes; without one, code that calls it cannot be compiled ahead
      of time (`NAUT-A005`).
- [ ] `ExtOpInfo::sig` states the operand and result types; `shape` the fields that hold them.
- [ ] The **native fallback defines the semantics**. (An operation without one, nor an `expand`, needs a required pass at
      `legalization` that replaces it where a target lacks it, and `ExtOpInfo::legalizedByPass`; see `simd.legalize`.) It has the pointer convention: `void f(R* out, const A* a, int64_t b)`,
      with a pointer for each value of an extension type and the result first. `out` never aliases an operand.
- [ ] `traits`: `TraitPure` only if the result depends on the operands alone and an unused one may be dropped;
      `TraitCommutative` only if swapping gives the same bits. An operation that reads or writes memory sets `effects`.
      An operation that has to stay although nothing uses it (an assumption) is not pure and has `EffectClass::None`.
- [ ] Optional: `expand` (core instructions, used where the backend has no handler; the only choice that needs no code per
      backend) and `simplify` (algebraic rules, pure operations only).
- [ ] `portable = false` if a payload or constant can hold a process address. It must not otherwise.

## 3. The C++ side

`nautilus/include/nautilus/val_ext.hpp`: hold the value as `ext::ExtensionValue<Data>` in your `val<...>` specialization and record with
`ext::extensionValue` (result of the extension type), `ext::extensionCall` (core result or none) and
`ext::extensionInvoke` (a function that may throw). They also cover running without a trace. Values
are ordinary SSA values: never keep them in a buffer that is reused, and never hand out the address of one except as
`address()`, a copy.

## 4. Lower

Every backend runs the operation without more work: from the handler, else the expansion, else the call of the fallback
(`nautilus/src/nautilus/conversion/Conversion.hpp`). Add a handler only where a measurement asks for one:

- `mlir`: `NirExtensionHooks::registerType` for the type, then `registerExtensionLowerings`
  (`nautilus/src/nautilus/compiler/backends/mlir/intrinsics/MLIRExtensionLowering.hpp`), operands to result.
- `asmjit`: a handler for the address of the fallback (`AsmJitIntrinsicPlugin`), whose arguments are addresses. Return
  `false` if the CPU lacks the instruction. Write the x86-64 and the AArch64 variant. Values in registers need an
  `ExtensionLowering` (`AsmJitExtensionLowering.hpp`), as `plugins/simd/src/backends/` has.
- `tbc` and `cpp` have no handlers: write an `expand` if the call is too slow there.
- [ ] Call the registration from `include/nautilus/<name>/plugin.hpp` as well as from the plugin's `PluginInit.cpp`: a static
      link drops the latter.

A handler gives **the same bits as the fallback**, corner cases included: NaN operands of `min`/`max`, shift amounts of the
width or more, an operand that is `INT_MIN`. The sign comes from the operation (`ext::isUnsignedOp`), never from a type.

## 5. Test

- [ ] Every operation against the interpreter on every backend, in three modes: handlers; fallbacks only
      (`mlir.enableIntrinsics=false`, `asmjit.enableIntrinsics=false`, `ir.expandExtensions=false`); traits ignored
      (`ir.extensionTraits=false`, which finds a wrong `TraitPure`). `plugins/simd/test/VectorEquivalenceTest.cpp` does it.
- [ ] More live values than any register file, a value across a loop back edge and a call, and one in both arms of an `if`.
- [ ] Run with `NAUTILUS_IR_VERIFY=1`. `dump.after_nir_legalization=true` shows what the backend receives.
- [ ] A value of the type in an image (`nautilus::saveModule`), if `portable`.
- [ ] Without a plugin at hand, `nautilus/test/execution-tests/ExtensionTypeTest.cpp` and `nautilus/test/extension-tests/`
      show how to write the module as NIR text.

## 6. Document

`docs/<plugin>.md` (its examples are compiled by the target `nautilus-doc-examples`), the table in `plugins/AGENTS.md`, a row in
`docs/options.md` for an option, and a section in `docs/diagnostics.md` for a diagnostic code
(`python3 tools/doc-check/diagnostics-check.py`).
