# AGENTS.md: optional passes and plugin pass hooks (`nautilus/src/nautilus/passes/`)

The design is `docs/plans/nautilus-0.4/03-conversion-and-passes.md` §5. The default pipeline runs **no pass** after the
conversion (`irPasses.pipelineIterations` is 0, checked exactly by `OptionalPassesTest`); everything here is opt-in and
must cost nothing when it is off. The library is part of `nautilus-nir`, so `nautilus-nir-tests` and `nautilus-nir-run`
use it without the engine.

| File | Content |
|---|---|
| `Pass.hpp`, `PassManager.cpp` | the copy-pass interface (`run(in) -> optional<Module>`: nothing means unchanged), `PassContext`, `PassManager` (groups, rounds until a fixed point, `PipelineReport`) |
| `MutableFunction.*` | `decode`/`encode`: a function as blocks of instructions with stable uids, written back with dense ids, landing pads last in the order of their first reference, unreachable blocks dropped |
| `Cfg.*` | CFG over normal edges, dominators, natural loops (innermost first), `ensurePreheader` |
| `Licm.cpp`, `StrengthReduction.cpp`, `Inline.cpp` | the three core optional passes; `Passes.*` builds them from the options |
| `Vectorize.cpp`, `InstEmitter.hpp` | the loop vectorizer (`ir.vectorize`): two rounds of recognition (the first finds the widest element), then the loop. The comment at the top is the design |
| `LegalizeVectors.cpp`, `VectorTarget.*` | expands vector operations a target does not lower; which ones and how wide its vectors are |

## Rules that are easy to break

- **Passes are copy passes.** The input module is immutable and shared by the tiers of a module. Start the output with
  `copyForRewrite(in)` (`copyTables` alone leaves the signatures' parameter types pointing into a body section that is
  not copied), then `encode` every function in order.
- **Edit by uid, not by index.** Inserting a block or an instruction shifts indices; `MInst::uid` and `MBlock::uid` do not
  change. A pass that inserts a block (`ensurePreheader`, inlining) recomputes the `Cfg` afterwards.
- **`encode` is the layout.** It orders non-pad blocks as given and pads by first reference, and throws if a reachable
  instruction uses a value with no definition. A pass that breaks dominance is found by the verifier
  (`ir.verifyAfterEachPass` verifies after every pass that changed the module), not by `encode`.
- **Unwind entries when inlining.** `NO_CLEANUP` in a callee's normal block becomes the call's own entry; a `resume` in a
  callee pad becomes a `br` to the call's pad. Pads are never inlined into.
- **`bind.addr` stays with its module.** Across modules only a closure without `bind.addr`, extension operations and imports
  is copied (`Transplant` in `Inline.cpp`); the importer records the exporter hash for the cache key (13 §7.3).
- **Pipeline wiring is in `compiler/CompilationPipeline.cpp`** (`runLoweringPasses`, `runRequiredPluginPasses`). Required
  `afterConversion` plugin passes run once in `traceToNir`; everything else runs per compile in `compileIR`, on a copy,
  so tier 1 can run what tier 0 (latency-critical) skipped.
- **The vectorizer changes no result.** Not the order of a float sum, not a byte outside of what the scalar loop
  writes, not an access that a branch guards. A new pattern needs a kernel in `nautilus/test/common/VectorKernels.hpp`,
  which runs against the evaluator with random, short and overlapping columns (`VectorizeTest.cpp`) and on every backend
  (`VectorizeBackendTest.cpp`); every operation on every shape is in `VectorOpsBackendTest.cpp`. Check that a test
  notices when you remove the check that you added.
  An access that must not happen shows only when it traps: extend the test with unmapped pages in
  `VectorizeBackendTest.cpp` with it.
- **`core.vend` is a hint.** Passes after the vectorizer may move vectors across it; `LegalizeVectors.cpp`, which runs
  last, drops it where a vector is live. Do not rely on its position in between.
- **512-bit operations slow down scalar float adds beside them** (Intel, port 1 closed), so loops with an ordered float
  sum use at most 32 bytes. Measure with 0%, 1%, 50%, 99% and 100% of the rows kept: each has its own bottleneck.
- **Masks are cheap, not free:** build them with `maskAnd` and `maskOr`, which leave out what cannot change a mask.
- **Tests.** `nautilus/test/nir-tests/PassTest.cpp` (structure, `NIR_PASS_PRINT=1 ctest -V -R <name>` prints the result),
  `nautilus/test/data/nir-run/*.nir` (every file also runs with all three passes on, `nir-run-*-optional-*`),
  `nautilus/test/pass-tests/` (plugin hooks, a binary of its own because the registry is process-wide).
