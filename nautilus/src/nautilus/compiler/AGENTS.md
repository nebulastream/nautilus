# Compiler: notes for agents

- **Pipeline** (`CompilationPipeline.cpp`): the tracer (`tracing/nir/`, `dump.after_nir_tracing`) → `conversion/`
  (SSA NIR, `dump.after_nir_conversion`) → passes that were asked for or that the module needs (`../passes/`) → a
  backend. A `CompilationUnit` (`CompilationUnit.hpp`: id, module, import link, persistence) carries the module from
  `compileToIR` to the backends. It is immutable and shared by the tiers: a pass makes a new unit with a new module.
- **Tiered compilation** (`TieredCompiler.cpp`, `PromotionService.cpp`): `engine.backend=<x>` pins one
  backend. Otherwise tier 0 (`asmjit`, else `tbc`, else the interpreter) is compiled synchronously and tier 1
  (MLIR) by the engine's `PromotionService`: a fixed pool of `engine.tiered.promotionThreads` workers (lower OS
  priority) that run `PromotionJob`s (`queued -> running -> done | failed | cancelled`, or `skipped` past
  `engine.tiered.maxQueuedPromotions`) and swap the module's executable. A job holds its module weakly; dropping
  the module cancels the job, and the backends check the token at stage boundaries. A module's job runs with the
  policy `eager` or on `promote()`; under the default `hot` it stays parked (next item). With the policy `eager` the job
  is queued right after conversion, before the tier-0 code generation, but only if both backends compile the
  immutable NIR (`canStartEarly`); tier 0 is installed only while `ModuleState::version` is 0. If an optional pass that
  the tier-0 compile left out applies to the module (`CompilationPipeline::leavesOutPasses`), the job has a first step:
  tier 0 again, with the passes. First steps run ahead of all tier-1 compiles and must stay short. The service mutex is
  never held while compiling, publishing a status, joining or waiting. Promotions turn
  `mlir.enableMultithreading` off: workers own no thread pool (11 §4.1).
- **Function tiering** (`docs/plans/nautilus-0.4/20-function-tiering.md`): with the default policy `hot` the unit of
  promotion is a function. `createPromotion` makes a `FunctionTable` (`Module.hpp`, in `ModuleState::functions`) with a
  `FunctionState` per exported function; the handles count calls and record integer arguments in it while the function
  runs tier 0, and the call that reaches `engine.tiered.hotThreshold` calls `PromotionControl::functionHot`. `JobControl`
  then submits a job with a `FunctionTarget`: it compiles a slice (`passes::sliceFunction`: the function and what it
  calls) and installs a new immutable `FunctionCode` for that function, then bumps the version. A second job compiles a
  variant for the constraints that steer the function (`passes::decisiveConstraints`): constants are folded by
  `passes::foldConstants`, sign ranges by the specialization plugin (`passes::setRangeFolder`). A module with one exported function is promoted
  by the module's job when the function is hot. Rules to keep: the control of the module owns what function jobs
  compile from (`FunctionTiering`), and nothing runs them once the promotion service is gone; a variant
  is only entered through its guard in `ModuleFunction::callVariants`, so everything the handles write may be relaxed;
  `FunctionTable::mutex` is a leaf; a promotion of the whole module keeps the variants and drops the functions' own code
  (`FunctionTable::promoted`), code installed from outside drops the table
  (`CompiledModule::setExecutable`, `releaseExecutable`); `ModuleState::executableOf(name)` is the code another module's import slot gets.
  Tests of whole-module promotion set the policy `eager`.
- **Modules and linking** (`../link/`, 13 §4.4): `createModule(name)` registers a module with the engine's
  `ModuleRegistry` when it is compiled; `NautilusModule::importFunction` declares a call into another compiled module.
  `NautilusModule::compile` opens a `LinkSession` (the thread's current one), `CompilationPipeline::traceToNir` hands the
  converted module to it (`link::prepareModule`: module name, declared export attributes, link), and the resulting
  `ImportLink` rides on the `CompilationUnit` to the backends as `HostEnvironment::imports`. `ModuleState::link` owns the handle,
  so releasing a module releases its name and pins; `ModuleState::version.fetch_add` is the one point where a new
  executable is announced, and the registry's observer there republishes the slots of the importers. Anything that
  installs an executable in a `ModuleState` must bump the version while holding `ModuleState::mutex` (the tiered compiler
  does). Rules to keep: lock order is the state's mutex, then a handle's `dependentsMutex_`, then an `ImportLink`'s; the
  registry's mutex is never held while taking the state's.
- **IR:** `../nir/`. Adding or changing an operation touches many places: use the `ir-change` skill.
- **Dumps and statistics:** `DumpHandler` writes the `dump.*` options;
  `CompilationStatistics` collects per-stage timings (`engine.logStatistics`,
  `NAUTILUS_STATISTICS_FILE`). Both sit on the path of every compile, so they must stay free when unused: see
  "Fixed cost per compile" in `backends/AGENTS.md` before adding a lookup or a `set` to the pipeline.
- **Options:** documented in `docs/options.md`; add new options there. An option that goes away moves to `removedOptions()`
  (`common/OptionRegistry.cpp`) and to the table "Removed options" of the document; `RemovedOptions.cpp` then warns about it.
- **`explain()`:** `CompiledModule::explain()` (`nautilus/src/nautilus/link/ModuleExplain.cpp`) reads what a compile has
  already recorded: the statistics, the registry's NIR and the promotion's tier backends. A new thing worth showing to
  a user goes into the statistics or the module, then into the report, never into extra work on the compile path.
  `persistability` reads the eligibility scan of `persist::Persistence` (`ModuleState::persistence`); `inlining` reads `irPasses.inline.*` of the statistics.
- **Optional passes and plugin pass hooks** (`../passes/AGENTS.md`): `runLoweringPasses` in `CompilationPipeline.cpp` runs
  them in `compileIR` on a copy of the unit's module (which the tiers share), required
  `afterConversion` plugin passes run once in `traceToNir`. The default compile must stay free: one `hasIrOptions()`
  test, and `ExtensionRegistry::hasPassesFor`, which asks `PassInfo::applies` of every plugin pass (so `applies` has to
  be cheap: `usesExtensions` first), decide that nothing runs, and `irPasses.pipelineIterations` is 0 (the conversion's statistics
  group sets it).
- **Caches** (`ModuleCache.*`): `TieredJITCompiler` asks a `CacheRequest` at fixed points of a compile (before tracing,
  after conversion, before and after the tier-1 compile). The core has no cache; `plugins/cache` implements the
  interface. Modules that share code point to one owner (`ModuleState::sharedWith`), so read the tier, the promotion
  and the statistics through `CompiledModule`, not from the state.
- **Persistence** (`../persist/`, `../passes/Bundle.*`): the front end gives every unit a `persist::Persistence` (the SSA
  module and a lazy eligibility scan), `TieredJITCompiler::keepPersistence` stores it in the `ModuleState`, and
  `saveModule`/`inspectModule`/`loadModule` (`include/nautilus/ModuleImage.hpp`) read it. `loadModule` enters the tiered
  compiler through `compileLoaded`, which wraps the loaded module in the unit a traced compile makes
  (`CompilationPipeline::unitFromNir`) and runs the same tiers and promotion. The resolver of the named pointers and the
  addresses of the runtime bindings reach the backends through `nirbackend::hostEnvironmentFor(importLink, options)`: a
  per-load resolver or binding set is a copy of the module options, never engine state. Do not run the eligibility scan
  on the compile path: it cost the callgrind `[ir]` rows 0.3% to 2%; anything that statistics defer must not touch
  `persistence->module` before the front end has set it (a plugin pass reads the statistics mid-compile).
