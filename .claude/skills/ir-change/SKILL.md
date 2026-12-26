---
name: ir-change
description: Checklist for adding or changing an operation of NIR, the Nautilus IR, so that the tracer, every stage and every backend handle it. Use when adding an operation kind, changing an operation's operands, types or semantics, or adding a flag to an existing operation.
---

# Add or change a NIR operation

An operation is a line in the one opcode table (`nautilus/src/nautilus/nir/Opcodes.def`) plus a case in each `switch` over
`Op`. The compiler points at some of the missing cases; others fail only on one backend or in one configuration. Find all
places for a similar operation first:

```bash
grep -rln "Op::Select\b" nautilus/src nautilus/test plugins
```

Change the spec first (`docs/plans/nautilus-0.4/13-nir-spec.md` §5, and §6 for new verifier rules, §11 for change
control). A plugin that needs an operation of its own does not add one here: see the `extension-plugin` skill.

## Checklist

**NIR** (`nautilus/src/nautilus/nir/`)
- [ ] `Opcodes.def`: code, text name, operand kinds of a/b/c, flags. Codes are never reused.
- [ ] Verifier: `VerifierFunction.cpp` (`FunctionChecker::instruction`: operand and result types, flags); a new
      rule gets a code in the spec's table in §6.6 and in `Diagnostics.def`, with a positive and a negative test in
      `nautilus/test/nir-tests/Verifier*Test.cpp`.
- [ ] Printer and parser: `Printer.cpp` (`instruction`), `Parser.cpp` (`op`); `Graph.cpp` if it is a new kind of
      terminator or may unwind.
- [ ] If it has an `extra` list or a table operand: `Operands.hpp` (`forEachRef`), `Rewriter.cpp` (`rewriteList`),
      `Canonicalize.cpp` (`list`, `field`), `Builder.cpp` (use counts), `VerifierFunction.cpp` (`listLength`).

**Frontend**
- [ ] The `val<T>` operator or function that records it, the hook in `tracing/TracingInterface.hpp`, and `NirTracer`
      (`tracing/nir/`; `TypeMapping.cpp` maps the opcodes of `tracing/Operations.hpp`).
- [ ] `conversion/`: emit it, and fold it where its operands are constants.

**Passes** (`nautilus/src/nautilus/passes/`)
- [ ] The effect tables (does it read, write, or throw?), and the passes that have to know it.

**Backends** (each one)
- [ ] `asmjit`: `X64NirLowering.cpp` and `A64NirLowering.cpp`.
- [ ] `tbc`: `TBCNirLowering.cpp`; for a new bytecode also `TBCOpcodes.hpp`, `TBCHandlers.hpp`, `jit/TBCStencilOps.hpp`,
      `jit/TBCStencilSource.cpp`, then `tools/stencils/build_stencils.py` (a commit of its own).
- [ ] `mlir`: `MLIRNirLowering.cpp`.
- [ ] `cpp`: `CPPNirLowering.cpp`.

**Tests and tools**
- [ ] `RecordTest.cpp` counts the opcode table; `TestModules.hpp` builds a module that uses every opcode, so add the new
      one there; add a `.nir` file under `nautilus/test/data/nir-conformance/text/` (canonical form via
      `nautilus-nir-opt`) and, if the format changes, regenerate the golden images in a commit of their own.
- [ ] A file in `nautilus/test/data/nir-run/`, which ctest runs on every backend.
- [ ] An execution test in `nautilus/test/execution-tests` that runs on every backend.
- [ ] Reference dumps if traces change (`regenerate-dumps` skill).
- [ ] The differential fuzzer: generator and both evaluators in
      `nautilus/test/fuzz` (`Ast.hpp`, `EvalNative.hpp`, `EvalNautilus.hpp`),
      then `nautilus-fuzz-seedgen --check`.
- [ ] Docs: the table in spec §5, `nautilus/src/nautilus/nir/AGENTS.md` if a rule changed, and `docs/` for user-visible
      operations.

## Verify

Build `dev` and `full` (MLIR), run `nautilus-nir-tests`, `nautilus-execution-tests` with `NAUTILUS_IR_VERIFY=1`, the
`nir-run-*` tests and the fuzzer replay; build `nocompiler` if you touched headers that it compiles.
