# AGENTS.md: optional passes and plugin pass hooks (`nautilus/src/nautilus/passes/`)

The design is `docs/plans/nautilus-0.4/03-conversion-and-passes.md` §5. The default pipeline runs **no pass** after the
conversion (`irPasses.pipelineIterations` is 0, checked exactly by `OptionalPassesTest`); everything here is opt-in and
must cost nothing when it is off. The library is part of `nautilus-nir`, so `nautilus-nir-tests` and `nautilus-nir-run`
use it without the engine.

| File | Content |
|---|---|
| `Pass.hpp`, `PassManager.cpp` | the copy-pass interface (`run(in) -> optional<Module>`: nothing means unchanged), `PassContext`, `PassManager` (groups, rounds until a fixed point, `PipelineReport`) |
| `MutableFunction.*` | `decode`/`encode`: a function as blocks of instructions with stable uids, written back with dense ids, landing pads last in the order of their first reference, unreachable blocks dropped |
| `WordList.hpp` | the `extra` list of an `MInst`: a vector of words that holds up to six without an allocation |
| `Cfg.*` | CFG over normal edges and dominators (`nir/ControlFlow.hpp`, shared with the conversion and the verifier), `LoopNest` (natural loops, inner before outer; `body`, `latches` and `outsidePreds` are views of arrays of the nest), `Preheaders`, `layoutBlocks` |
| `Licm.cpp`, `StrengthReduction.cpp`, `Inline.cpp` | the three core optional passes; `Passes.*` builds them from the options |
| `FunctionSlice.*`, `ConstantFold.*` | not passes of the manager: what the promotion of one function compiles (`docs/plans/nautilus-0.4/20-function-tiering.md`). `sliceFunction` copies a module down to a root and what it calls, optionally with parameters bound to constants or ranges; `foldConstants` folds what constants decide in a `MutableFunction` (integers and bools only, nothing that can throw), `decisiveConstraints` says which constraints decide a branch or a `select`. Ranges are folded by the specialization plugin through `setRangeFolder` |
| `Legalization.*` | not a pass of the manager: the lowering of extension types and operations to what a backend supports, called by every NIR backend (`compiler/backends/AGENTS.md`) |

## Rules that are easy to break

- **Passes are copy passes.** The input module is immutable and shared by the tiers of a module. Start the output with
  `copyForRewrite(in)` (`copyTables` alone leaves the signatures' parameter types pointing into a body section that is
  not copied), then `encode` every function in order.
- **Edit by uid, not by index.** Inserting a block or an instruction shifts indices; `MInst::uid` and `MBlock::uid` do not
  change. A pass that inserts blocks appends them to `fn.blocks` and moves them into place at its end, as `Preheaders`
  does, so that `Cfg` and `LoopNest` stay valid until then.
- **Analyze a function once.** A pass that builds `Cfg` or `LoopNest` per loop, per call or per change is quadratic in a
  kernel with hundreds of them; `PassTest.cpp` runs the loop passes on 3,000 loops.
- **A pass is linear in its input**, in the number of instructions, loops, functions, imports and values alike. The
  ways it was not, each found by `nautilus-pass-scaling` (below):
  - *Work per loop around an instruction.* A block of a nest is in the `body` of every loop around it, so scanning the
    body of every loop, or walking from the innermost loop outwards for every instruction, is quadratic in the depth
    (`PassTest.cpp` has a nest of 20,000 loops). Scan the function once and give what is found to its loop, as the
    strength reduction does; ask `LoopNest::innermostAround` for the first loop outwards with a property.
  - *A search per item in a table that grows with the input*: the functions of an exporter per import, the names taken
    per copy, the counters of a loop per candidate, the free slots per value. Index the table once.
  - *`reserve(size() + n)` in what runs per function* (it was in `encode`): an exact reservation copies the whole
    module every time. Let the vector grow, or grow it at least twofold.
  - *A chain followed per use*: `substitute` shortens the chains of replacements once.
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
- **The loop vectorizer** and the legalizer of vector operations are passes of the SIMD plugin; their rules are in
  `plugins/AGENTS.md`.
- **Measuring.** `nautilus-pass-scaling [case]` (`-DENABLE_BENCHMARKS=ON`, `nautilus/test/benchmark/PassScalingBench.cpp`)
  runs every pass on generated modules of a size and of 2, 4 and 8 times that size and prints the exponent of the
  growth; add a case with a new pass or a new shape. Wall time is noisy: for numbers to quote, count instructions,
  `valgrind --tool=callgrind --toggle-collect='*runAction*' nautilus-pass-scaling <case> 1 --only=8` against `--only=1`.
  `--print` prints the modules the cases make, which two builds of a change that only makes a pass faster agree on.
- **Tests.** `nautilus/test/nir-tests/PassTest.cpp` (structure, `NIR_PASS_PRINT=1 ctest -V -R <name>` prints the result),
  `nautilus/test/data/nir-run/*.nir` (every file also runs with all three passes on, `nir-run-*-optional-*`),
  `nautilus/test/pass-tests/` (plugin hooks, a binary of its own because the registry is process-wide).
