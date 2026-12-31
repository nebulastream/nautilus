# 19. Code quality after the cut-over

Status: plan · Audited at `130d4cc` (#666) by reading the code of every component; nothing was measured or run.

The 0.4 pipeline is complete, and its tests are unified (#666). What is left is the cost of having built it fast: the
same knowledge written down in several places, a few very large files, and gates that do not cover everything. This
document lists what was found and orders the work so that the safety nets and the shared vocabulary come before the
large moves. It changes no behavior and adds no feature.

## 1. What was found

| Problem | Evidence |
|---|---|
| The encoding of an instruction is decoded by hand | About 160 literal flag tests (`flags & 7`, `& 15`) and raw offsets into the operand list (`list[3 + tc]`) in the middle end, every backend and three plugins, although `nir::CastKind` exists |
| Tables with more than one copy | 110 option specifications in the registry, and about 137 call sites that repeat the default. The names of types, cast kinds and predicates exist two to four times. The parser finds an opcode with a chain of 285 lines of `if`; 20 switches over opcodes have a `default:` that hides a missing case |
| Two copies of one lowering | `X64NirLowering.cpp` (4,569 lines) and `A64NirLowering.cpp` (3,301) share 102 method names; about 65% of the lines of the shared methods of A64 are identical. One host compiles one of them, and they drift. The recognizers for inlining, range checks, if-conversion and constant division exist three times (asmjit twice, tbc) |
| Files of one class and 2,400 to 4,600 lines | the two lowerings, `Conversion.cpp`, `TBCNirLowering.cpp`, `NirTracer.cpp`, `TBCStitcher.cpp`, and `Vectorize.cpp` of the simd plugin |
| No rule for errors | `RuntimeException`, `std::runtime_error`, `std::logic_error` and diagnostics with a code are mixed; messages that users read name milestones of the plan |
| Gates with gaps | The tests of the `specialization` and `cache` plugins were built and not run. No job runs clang-tidy, and `.clang-tidy` describes another code base. `-fpermissive` is set for everything. `format.sh` skips the C headers |
| Plugins reach into the core | Every plugin has all of `nautilus/src` on its include path; there are four ways to register one |

## 2. Phase 0: gates and hygiene

Small changes of low risk, each a commit of its own.

1. Run the tests of every plugin in CI.
2. Create the folder of the dumps when the first file is written, instead of from a list of the names of dumps that
   four dumps are missing from; make `DumpHelperTest` set the option that exists.
3. Rewrite `.clang-tidy` to a small set of checks that hold, and run it in CI on the files a pull request changes.
4. Drop `-fpermissive`; format `.h` and `.c`.
5. Delete what nothing uses: `nir/Rewriter`, the scripts for the `bc` backend,
   `third_party/CMakeLists.txt`, `DEDUCT_RETURN_TYPE`, the `<iostream>` includes of public headers.
6. Take the milestone numbers out of the messages that users read; say in the plans that they are the record of the
   design and not the description of the code.
7. Small leftovers: the minimum version of CMake that the build really needs, a variable of the tests with a wrong
   path, sections of `.editorconfig` for another project, documents missing from `llms.txt` and test binaries missing
   from `AGENTS.md`.

Two things the audit proposed are not done, on purpose:

- **An interface target for the warnings.** The flags are in one place already, and the four vendored targets switch
  them off. A target that every library, plugin, test and tool has to link changes each compile command, and a target
  that forgets it loses its warnings without a sign. What would pay is more warnings (`-Wshadow`, `-Wconversion`), and
  that is work on the code, not on CMake.
- **A sweep over the codes of the plan in comments.** There are about 450. A sample shows that the comments do give
  the reason, and add the code as a reference: most name a section of the specification (`13 §5.10`), the rest a
  decision or a milestone of the README. They stay. The `milestone` field of `ModuleExplanation`, which users did
  read, is removed from the struct, from its text and from its JSON.

## 3. Phase 1: one source of truth

Mechanical for the most part; `asm-diff` and the reference files show that the output is the same.

1. **Accessors of NIR** in `Inst.hpp`: named flags, `castKind()`, `cmpPredicate()`, and views of the operand lists of
   calls and conditional branches. Replace the literals file by file. *Done. A few places that pass an offset
   into the list on still compute it.*
2. **Opcodes handled exhaustively:** the parser reads the table of operations; a switch tells core operations from
   those of extensions before it dispatches, and has no `default:`. *Done for the parser and for the main dispatch
   of the five backends. The smaller switches that ask a question of some operations keep their `default:`.*
3. **`nir/Names.hpp`** for the names of types, cast kinds, predicates and attributes. *Done.*
4. **Options read through the registry:** typed accessors, `NAUTILUS_OPTIONS` and the C API through
   `parseOptionValue`, the three options that are read and not registered. The test of `docs/options.md` checks the
   defaults too. *Done as a check and not as a new accessor: `tools/ci/check-option-defaults.py` (the test
   `option-defaults`) compares the default of every read with the registry. The 137 reads agree. An accessor that
   takes the default from the registry would change `nautilus/options.hpp`, which is public (§6). Two of the three
   options are hooks of the tests and are listed in the script; the third is the deprecated alias.*
5. **A rule for errors:** an error of the user with a diagnostic code, input that is not supported, a broken
   invariant. The errors of the tracer and of the conversion that have no code get one in `docs/diagnostics.md`.
   *The rule is in `AGENTS.md` §4. The code does not follow it yet: 177 places throw `RuntimeException`, and many of
   those in the tracer report a broken invariant ("the instruction numbering of a block moved"). New codes are not
   assigned. The candidates are the errors of the tracer that a user can cause: an invalid `region()`, a trace
   function called outside of a trace, an import declared twice with another signature. A code changes the message
   that users and tests match, so it is a change of its own.*

## 4. Phase 2: structure

One component per pull request. Each step moves code and changes nothing else, with the callgrind gate and `asm-diff`
before the next.

| Component | Change |
|---|---|
| asmjit | A CRTP base `NirLoweringBase` for what X64 and A64 share, then each split along its sections. An `asm-diff` leg for A64 comes first: today only x86 has one. *The base is not done: the A64 lowering is compiled and run by the ARM leg of CI only, so a base that both share cannot be checked where it is written. Both lowerings are split into parts (below)* |
| Backends | `backends/analysis/` for the recognizers that asmjit and tbc share; one backend interface and registry instead of two. *The three analyses that are shared today (loop invariants, edges, division by a constant) are in `backends/analysis/`. The recognizers that each backend still has for itself, and the two registries, are as they were* |
| Conversion | `FunctionConverter` split into CFG, SSA construction, simplification, CSE and emission over one state. *Split into parts (below)* |
| Tracer | `NirTracer.cpp` split into emission, calls, scopes and diagnostics; unit tests of `PathExplorer` and of the block layout first. *Split, as a move: 2,767 lines became five files of at most 1,030, and the members that run once per operation are inline in `NirTracerParts.hpp`. `PathExplorerTest.cpp` tests the explorer alone; the layout of the blocks has no unit test yet.* |
| Driver | Methods of `ModuleState` that install an executable, instead of six places that write its fields (*done: `setInitialExecutable`, `installExecutable`*); a configuration read from the options once; one place that reports statistics instead of four (*done: `reportStatistics` in `TieredCompiler.cpp`*). *The configuration read once is not done* |
| tbc | The stitcher split; what depends on the architecture behind `TBCEmitter`; tests of the encoders. *The stitcher and the lowering are split into parts (below); the rest is not done* |
| Public API | A base for what `ENABLE_TRACING` switches in `val_*.hpp`; `ModuleState` out of `Module.hpp`; macros with a prefix and an `#undef`. *`ModuleState` and the tier types are in `nautilus/ModuleState.hpp`. The four macros of `val_arith.hpp` that had no `#undef` have one. `SHOULD_TRACE` keeps its name: it is used in 21 places of the public headers, and code outside of this repository may use it (§6). The base for `ENABLE_TRACING` is not done.* |

**How a file with one class is split.** `FunctionConverter` was first moved into four files and a shared header,
unchanged. Under callgrind the frontend then ran 1.2% more instructions in the median of the 60 cases of the latency
corpus, and 2.5% in the worst. The class has internal linkage in one file, so the compiler puts a function with one
caller into that caller whatever its size; shared between files it has external linkage and the compiler does not.
The `Lowerer` of the asmjit backend, the `Lowering` of tbc and the `Stitcher` are declared the same way.

So these five files are split into *parts*: `X.inc.hpp` files that the one `.cpp` includes, in the middle of the class
where the class has its members in its body. It stays one translation unit, and the object files of
`Conversion.cpp`, `X64NirLowering.cpp`, `TBCNirLowering.cpp` and `TBCStitcher.cpp` disassemble to what they were
before. `A64NirLowering.cpp` is not compiled on x86; with the parts put back, its text is the text it was.

| File | Lines before | now | Parts |
|---|---|---|---|
| `conversion/Conversion.cpp` | 2,964 | 1,015 | `ConversionCfg`, `ConversionSsa`, `ConversionInstructions`, `ConversionEmission` |
| `asmjit/X64NirLowering.cpp` | 4,588 | 915 | `X64Lowering{Analysis,Arithmetic,Compare,Memory,ControlFlow,Calls}` |
| `asmjit/A64NirLowering.cpp` | 3,312 | 894 | `A64Lowering{Analysis,Arithmetic,Compare,Memory,ControlFlow,Calls}` |
| `tbc/TBCNirLowering.cpp` | 2,887 | 740 | `TBCLowering{Addresses,Conditions,Arithmetic,ControlFlow,Calls}` |
| `tbc/jit/TBCStitcher.cpp` | 2,391 | 640 | `TBCStitcher{Registers,Loops,Code}` |

A part is not a header and no other file includes it. The formatter sorts includes that follow each other, so those
are between `clang-format off` and `on`: their order is the order of the declarations. clang-tidy has no command for
a part, so `tools/ci/clang-tidy-changed.sh` checks its changed lines through the file that includes it. `NirTracer` is
declared in a header and was split into files of their own without a cost (median 1.000, worst case 1.016).

## 5. Phase 3: plugins and tests

1. One convention for plugins: `registerPlugin()` that may be called twice, `nautilus_add_plugin()` in CMake, and a
   set of headers that a plugin may include instead of all of `nautilus/src`.
2. The utilities on NIR that simd and specialization each wrote (removal of dead instructions, cleanup of the CFG)
   move to `passes/`.
   *The cleanup of the CFG of the assumption pass is `passes::removeUnreachableBlocks` and `mergeStraightLines` now.
   The removals of dead instructions stay: the one of the legalization asks the extension registry, the one of the
   vectorizer works on its own lists.*
3. The wrappers of `cmath` in the std plugin, their registration and the table for MLIR come from one table; 30 of
   126 functions are registered as pure today.
4. The rest of the migration of #666: `ExplicitControlFlowTest`, the `RegionTest` of the execution tests and the
   tests of simd and specialization still compare per backend by hand. One `testing::backends()` replaces 11 lists.
   *The lists: `test/common/Backends.hpp` has `availableBackends()`, and the benchmarks that are tests use it. The
   stand-alone benchmark drivers, the fuzzer and the GPU harness keep theirs: they are built without the test
   harness, or name their variants differently. `ExplicitControlFlowTest` is migrated: its programs are in
   `program-tests/`, its checks of the trace in `tracing-tests/`. The other tests are not.*
5. `test/common/` owns the headers with the test functions; 14 of its headers forward into `api-compat/` today.
6. The tests of the cache plugin run on Linux only, and stay so: the cache on disk on macOS is out of scope for 0.4
   (decided in #670). The tests name native functions by the build id of the ELF object, which macOS does not have,
   so no module of theirs is stored there and 9 of the 31 fail. `docs/cache-plugin.md` says so.

## 6. Risks

- **Hot paths.** The conversion, the tracer and the asmjit lowering are behind the callgrind gate. A move of code
  across translation units can change inlining.
- **A64.** The functional ARM leg is the only check of the A64 lowering until it has an `asm-diff` leg.
- **Public API.** Removing the two overloads of `JITCompiler::compile` that only the cache plugin calls, renaming
  `getBitWith`, and one name for `detail`/`details` need a look at NebulaStream first.

## 7. Open

- Whether plugins outside of the repository are a goal. If not, the set of headers for plugins is a list in
  `plugins/AGENTS.md` and no target.
- Whether `api-compat/` shrinks to a compile against the public headers and one backend: about 347 of its 375
  functions run in `program-tests` too.

## 8. State

What #670 did, and what is left. The notes in italics above have the details.

| Phase | Done | Left |
|---|---|---|
| 0 | all of it, except the two things §2 names | |
| 1 | flags by name, lists through views, `Names.hpp`, operations handled exhaustively, the check of option defaults, the rule for errors in `AGENTS.md` | the rule applied to the code, with codes for the errors of the tracer that a user can cause |
| 2 | the installation of an executable, one report of statistics, the split of the tracer with a test of the path explorer, `backends/analysis/`, `ModuleState.hpp`, the `#undef`s, the conversion, both asmjit lowerings, the tbc lowering and the stitcher split into parts | the asmjit base, the A64 `asm-diff` leg, one backend registry, the configuration read once, the base for `ENABLE_TRACING`, a test of the block layout |
| 3 | `Backends.hpp`, the cleanup of the CFG in `passes/`, the decision on the cache tests | the convention for plugins and the table for `cmath` (both change names or attributes that users see), the rest of the migration of the tests that compare per backend, who owns the headers that `api-compat/` has |
