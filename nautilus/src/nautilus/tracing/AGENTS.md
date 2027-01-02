# Tracing: notes for agents

The tracer turns a C++ function written with `val<T>` into pre-SSA NIR, which `../conversion/` converts to SSA. Read
`docs/tracing.md` and `docs/region.md` first.

- **Entry point:** `NirTracer::Trace` (`nir/NirTracer.cpp`), which traces the functions of a module one by one into a
  `FlatTrace` (16-byte records, tag map) and writes each into the module (`NirTracerEmission.cpp`).
- **Two tracers on one recorder.** They differ in *whether* an operation is recorded, and share *how*:
  - `ScopeTracer` is the recorder: the records of operations (`ScopeTracerOperations.cpp`), callees and calls
    (`ScopeTracerCalls.cpp`), `&&` and `||` (`ScopeTracerShortCircuit.cpp`), scopes, regions, explicit constructs,
    destructors and diagnostics (`ScopeTracer.cpp`). `ScopeTracerParts.hpp` holds, inline, what runs once per operation.
    It knows nothing of replays and merges, and has no state for them.
  - `ExplicitTracer` runs a function once and records every operation. It takes functions with
    `tracing.requireExplicitControlFlow`, those of the C API, and the bodies of all constructs.
  - `ImplicitTracer` adds native branches. `runScope` executes a body once per pass: a pass *follows* the recording up to
    the first open branch, *records* from there, and after a control-flow merge goes on through the recording or runs
    *paused*. It takes every function that may have a native branch; at the first construct `decideExplicit` rules
    them out. `ImplicitTracerCheck.cpp` is the check of whole paths, of a recording of either tracer. What it needs of a
    recording beyond a `FlatTrace` is in `ReplayTrace`: the cursor, merges, and how far each branch is explored.
  - `TracedOperations<Tracer>` is the part of the interface that both implement alike, in terms of their
    `traceOperation`: **a new operation goes there**, once. The ones that an `ImplicitTracer` can record twice (constants,
    copies, assignments, returns) have a definition in each tracer.
- **A build without `ENABLE_IMPLICIT_TRACING`** leaves out `ImplicitTracer*.cpp`, `ReplayTrace.cpp` and `PathPlan.cpp`,
  and `val<bool>` does not convert to `bool`. What only native branches need belongs in those files, not behind an
  `#ifdef` elsewhere.
- **A tracer is one scope** (`ScopeKind`): a function, a region, or an arm, header, body or step of a construct. A scope
  within another one runs on a child tracer, which a `ChildScope` makes the active one. What all scopes and functions of
  a compilation share (module, options, statistics, function tables) is the `TracingSession`; the order in which a
  scope takes its branches is the `PathExplorer`'s, the timing of the passes the `PassTimer`'s.
- **Tags** (`tag/`): every recorded operation is identified by a frame-pointer
  walk (`TagRecorder`) up to the frame of `runScope` plus static values, as a
  `Snapshot`. Equal snapshots mean a control-flow merge. One stack has many `Tag`s, a new one per operation: compare
  snapshots, which compare the stacks, never the addresses of tags. The build therefore
  uses `-fno-omit-frame-pointer`, and flags that keep the calls on both sides of a branch apart
  (`docs/tracing.md`, "Compiler Flags"); inlining differences change traces:
  tracing behaves differently at `-O0` (#450, the `debug` preset).
- **What runs per operation** (`createTag`, `TagMap::find`, `FlatTrace::recordOperation`, `ReplayTrace::consumeOperation`,
  `acquireValRef`, `ConstPool::intern`) is a leaf function or close to one. Clang saves the registers of a rare path at
  the start of the function, so a rare path (growth, errors, conversions) is an out-of-line function that is called
  last. An operation of one instruction goes through `ScopeTracer::record`, others through `emit` and `finish`.
- **Changing what is recorded changes the reference dumps** in
  `nautilus/test/data/*/nir`, which `nautilus-program-tests -c nir`
  compares in builds with Clang. Regenerate dumps in a separate
  commit (`regenerate-dumps` skill).
- **Copies:** `val<T>` copy construction records a `var`;
  `dump.copySites=true` shows where copies come from.
- **Constants:** a literal that initializes a `val` is a `var`, since the `val` can be assigned to. A literal operand
  (`x + 1`) is a `constant_operand` (`val_details.hpp`) and part of the operation: `constantOperand` returns a reference
  of the constant pool, which nothing may hold, copy or assign to. While the tracer follows a recording it is a
  placeholder. Paths with different constants for one operation are joined by `ReplayTrace::mergeAt`
  (`RecConstant`).
- **The cost of a `val<T>`** outside a trace is one thread-local test per constructor and operator: its reference is 0,
  which its holder (`ValueRefHolder`) does not count, so holder and destructor fold away. Keep it so: what a constructor needs
  while tracing goes behind one out-of-line call (`holdCopy`, `holdConstant`), not into the header. Do not mark those
  calls or the traced branches cold: the compiler may merge calls there, and a tag is the address of its call. For the
  same reason an assignment writes the native value also while tracing (`traceAssignment`).
- **The size of a `val<T>`** is that of the value and a reference of 4 bytes: 8 bytes up to `val<int32_t>`, 16 up to a
  pointer (`ValIntrospectionTest.cpp` checks it). `StaticValueRefHolder<Type>` therefore does not store the type of the
  traced value; only the value of an extension type has one that is known at run time (`TypedValueRefHolder`). There are no
  virtual functions: `any_val.hpp` keeps the functions of a type next to a pointer to the val.
- **A move records a copy**, since the moved-from `val` is a variable that can be assigned again (`std::swap`, a loop);
  taking its reference over would give the variable another one in every iteration of a loop. Operators that take a `val`
  by value do so for `sum += c ? x : y` (`ValAliasingTest.cpp`).
- **Tests:** `nautilus-tracing-unit-tests` for internals, `nautilus-program-tests`
  for dumps and behavior, the differential fuzzer for
  mixed control flow.
- **Statistics:** the tracer counts iterations, replayed and paused operations, snapshots and copies by kind
  (`TracingStatistics.hpp`) and times the first pass and the re-runs, split into follow, record and paused time. The
  compilation pipeline reports them as `tracing.*` (`engine.logStatistics=true`).
- **Verification:** `tracing.verifyNir=true` runs the NIR verifier on every trace
  (`NAUTILUS_OPTIONS="tracing.verifyNir=true" ctest --preset dev` checks the whole suite), as does `NAUTILUS_IR_VERIFY=1`
  in the tests.
- **Whole paths:** `tracing.checkPaths` runs a finished function again on paths through its recording (`PathPlan`) and
  compares every step (`ImplicitTracerCheck.cpp`): an operation goes through `follow`, a construct through `checkIf`,
  `checkLoop`, `checkUnrolledLoop` or `checkRegion`. Every test process switches it on (`nautilus/test/common/CheckPaths.cpp`), so a new
  traced construct needs its case there, and a `NAUT-T006`/`NAUT-T007` in a test of valid code is a bug in one of the
  two. `NAUTILUS_CHECK_PATHS=0` tells which.

## The recording (`tracing/nir/ScopeTracer`, `FlatTrace`)

When the layout puts an assigning block before the block that declared a variable (a constant reached again on the second
path), `emitFunction` hoists the declaration to the entry block and leaves an assign at the original site (for a pointer
constant, its `ptr.const` and the assign).

**Debug sections (D14).** With `debug`, `perf` or `perf.sample` the tracer writes the optional debug sections of the
module (13 §4.9) in `TracingSession::emitDebugData`, once per function: the region table (`debugRegions`: name, call-site
location, parent; the flat trace already keeps it for `region()`), the location of the function (`debugFunctions`) and the
region of every instruction, which is that of its block (`debugInstRegions`); `debugInstLocations` is `NONE` (DWARF
points at the NIR text). `tracing.sourceLocations` fills it, and only it: `noteSource` keeps the tag of every operation,
`noteSourceStacks` its call stack, and `resolveSourceLocations` (`SourceLocations.cpp`) replaces the stacks by lines after
tracing. The dumps name them in comments (`nir::printAnnotated` and each backend). The
conversion copies the regions and locations of the instructions it emits from their pre-SSA block (`FunctionConverter::emit`) and the
passes that rebuild a function must do the same or the backends lose the regions. Off, a trace pays one branch per
function.

The thread keeps the tables of the NIR tracer between traces (the flat trace, the symbolic execution context, the
write-out scratch of `emitFunction`), so a trace allocates only what it outgrows; anything new that is per trace belongs
there too, bounded so that one huge trace does not tax the small ones after it. Measure with `nautilus-compile-bench`
and callgrind on `nautilus-tracing-corpus` (the `perf-investigation` skill).

## Exploring branches (`nir/PathExplorer.hpp`)

`PathExplorer` decides the direction of every branch of a scope. A pass
replays the path to the first open branch, flips it and records; where it merges, it goes on through the recording
(`Mode::Continue`) and flips every open branch it reaches, so a chain of N branches takes two passes and a loop one.
What to keep in mind when changing the tracer:

- `isFollowing()` is true in a replay *and* after a merge. A replay cannot miss the recording; a pass after a merge can
  (host state that no `static_val` tracks): the merge was wrong then, so everything that follows calls `leaveRecording`,
  which fails with `NAUT-T007`, or ends the pass without `tracing.checkOperands`. Never throw an internal error there.
  A valid loop can use up the recording or the sides of a branch, which is no reason to fail (see below).
- A snapshot does not contain operands, so every operation states a hash of its own, which is compared at a merge and in
  what follows it (`checkOperands`, `NAUT-T006`). A new traced operation passes one to `traceOperation`. The hash leaves
  constants out: a merge makes a variable of them, and `follow` compares the ones behind it (`compareConstant`).
- An open branch is flipped after a merge only if its snapshot is the recorded one. `traceBool` takes both at one
  unconditional call (`branchSnapshot`): the tag holds the address of the call, and a compiler may copy a conditional one.
- A traced operation handles a merge with `continueAfterMerge()`, never with `pauseAndUnwind()` alone.
- **Every pass has to bring the body to its end**, also through `while (true) { if (c) break; }`: `NativeLoopExitTest.cpp`.
  A paused pass on the recording takes the directions from it, per branch and not per operation
  (`ImplicitTracer::pauseOnWayOut`, `ReplayTrace::findWay`); nothing is kept for this while a pass records or follows. If the
  recording has no way to the end yet, the pass cannot be paused and follows on, to an open branch. If there is none
  either, the loop never ends, and the tracer leaves the body by an exception (`finishPass`). A pass that left its recording
  asks a `BranchWalk` (`nir/BranchWalk.hpp`), after a few branches answered `false`.
- A pass that took both sides of a branch goes to the nearest open branch it can get to (`PathExplorer::setRoute`), and
  is paused if there is none.
- `tracing.continueAfterMerge=false` ends passes at their first merge; the fuzzer compares both.

## `&&` and `||` (`traceShortCircuit`, `traceShortCircuitEnd`)

With `tracing.shortCircuit` (off by default: the operator is then `traceBinaryOp` of both operands, and no marker is
recorded) the right operand of `&&` and `||` is skipped as in C++. The option is the only switch. The operators of `val<T>` are overloads, so C++
evaluates both operands while tracing. `details::ShortCircuitOperand` (val_bool.hpp), the parameter of the left operand, is constructed when the
left operand is evaluated, which C++17 guarantees to be before the right one. Its constructor records the *marker*, a
`var` that copies the left operand, and the operator then calls `traceShortCircuitEnd` with the marker and the right
operand. Everything recorded in between is the right operand.

- **Speculated:** if those records are few, pure (`OpPure`, which NIR defines for all operands) and in the marker's
  block, the operator is `and`/`or` of the left operand and the right one, and the marker stays unused.
- **Split:** otherwise `FlatTrace::splitShortCircuit` moves the records behind the marker to a new block and ends the
  marker's block with a `condbr` on it (`CondInfo::shortCircuit`). The right operand's path assigns the marker and jumps
  to the join block; the marker is the result. `PathExplorer` never sees this branch: both sides exist after one pass.
- The marker has a snapshot like any operation, so a second path that reaches the operator merges in front of the
  branch. Do not record it without one.
- A replay steps over the marker and enters the block of the right operand (`ReplayTrace::enterShortCircuit`);
  `ReplayTrace::atBranch` is false at such a `condbr`.
- A right operand with a native branch reaches `traceShortCircuitEnd` once per path. The first splits; the others only
  assign the marker and record on until their snapshot is a recorded one, like any two paths.
- A value that is made in the split operand and used behind the join does not dominate its use. Temporaries do that:
  C++ destroys them at the end of the full expression. `FlatTrace::operandThatIsUsedLater` looks for one in a finished
  trace that has such a branch, and the function fails with `NAUT-T011`.
- **Interpreted functions** have no trace. `ShortCircuitOperand::skip` installs a tracer that ignores every operation
  (`OperandSkip.cpp`) if the left operand decides, until the operator is called. `Module.hpp` says per call whether the
  function's module has the option (`InterpretedShortCircuit`). A `val` that makes storage or runs native code on its own
  has to ask `skipsOperand()`, as `val<Class>` does.

## Features of the tracer

- **Paused passes (R3, R4, R2).** A paused scope publishes `detail::pausedFast` (`syncAlive`), so the holders of `val<T>`
  skip the reference counting; any new code that relies on `allocateValRef` while paused must say so there.
  `tracing.unwindPausedPasses` makes `pauseAndUnwind` throw `LeaveBody` (derived from nothing), which `runScope`
  catches; a body that returns after the throw swallowed it (`tracing.unwindFallbacks`). Every place that finishes a pass
  calls `pauseAndUnwind`, except `traceScopeExit`, which runs after the body. A region or construct in a replay is found
  by its entry block (`ReplayTrace::seekBlock`, `FlatBlock::scopeExit`), not by a snapshot.
- **One kind of control flow per function** (`TracingSession::controlFlow`, reset per function). A
  function starts `Undecided`; `traceBool` makes it `Implicit` (`enterImplicit`), `traceIf`, `traceLoop` and a `Return`
  make it `Explicit` (`enterExplicit`), and the other kind then fails with `NAUT-T010`. Regions are part of their function.
  `tracing.requireExplicitControlFlow` starts every function as `Explicit`. So the two mechanisms never meet: only an
  implicit function is run again, and only an explicit one has construct scopes. Keep it that way: nothing in the
  constructs has to handle a replay, and nothing that was recorded is ever taken back.
- **Explicit constructs (`control_flow.hpp`).** `traceIf`/`traceLoop` run the arms, header, body and step as child scopes
  (`runChildScope`, kinds in `ScopeKind`) between blocks the construct creates, once each. `recordSnapshot()` returns
  the tag-less snapshot, which `TagMap` ignores, from the first construct on. Only constructs and regions take a snapshot,
  their key: call stack and static values, without the alive values. A key that is met twice is a native loop around the
  construct and fails (`constructSnapshot`); without this check `while (true) { If(c, Return) }` would be traced forever.
  In a function that is not implicit every pass is the first, so a merge can only be a constant loop (`NAUT-T001`).
  Without tags a native loop over operations alone is not seen to repeat, so after `MAX_UNTAGGED` records every operation
  takes a tag again (`operationWithoutSnapshot`), and one that repeats fails with `NAUT-T001`. The C API has no such limit.
  What the author of a loop says about it (`LoopAttributes`) is recorded in `FlatBlock::loop` of the header block and
  written out with the block (`BlockRecord.loop`, 13 §4.3.1). It changes nothing that is recorded otherwise.
  A native loop has no header while its body is recorded, so `annotateLoop` records an operation where it is called
  (`loop.attributes`, pre-SSA only), which merges and replays like every other one. The conversion finds
  the loop: the tracer never decides which loop a block is in.
- **Unrolled loops** (`traceUnrolledLoop`: `StaticFor`, `StaticForEach`) are one construct like the others, so they make the
  function explicit, with a scope of kind `LoopBody` and a `LoopFrame` per iteration. `Continue` goes to the entry block of
  the next iteration and `Break` to the exit of the construct. The condition and the step are C++ that runs in the
  enclosing scope and records nothing. The iterations need no `static_val`, since each has a tag recorder of its own.
  Nothing is unrolled behind an iteration that every path leaves. The conversion removes the blocks between the iterations.
- **The C API records without tracing** (`nir/ModuleRecorder.*`): `FunctionRecorder` drives an `ExplicitTracer`,
  and opens and closes the constructs itself with the helpers of `traceIf`/`traceLoop` (`emitBranch`, `jumpTo`).
  A change to the records those emit is a change to both; `nautilus-c-api-tests` covers the recorder.
- **Non-local exits** record the destructor calls of the owned values above the loop frame's depth (`emitExitDestructors`),
  then a jump (`Break`, `Continue`) or `ret` (`Return`), and pause the pass. They never touch `activeDestructors`.
- **Diagnostics.** `TracingDiagnostics.*` defines `NAUT-T…` codes (`docs/diagnostics.md`); the tracer raises errors through
  `ScopeTracer::fail` and collects the warnings of a session in `NirTraceResult::diagnostics`. A new user-facing tracer
  error gets a code, a catalog entry and a test in `TracingDiagnosticsTest.cpp`.
- **Constant data.** `traceData` interns a data object; the conversion folds loads from `data.addr` plus constant adds
  (`FunctionConverter::simplify`, `Op::Load`).
