# Component: Tiered Compilation

Part of the [Nautilus 0.4 design](README.md) · Milestone M4 (with the
backends) · Builds on
`TieredJITCompiler` (0.3), #561 (MLIR state reuse), [08](08-caching.md)

## 1. Purpose

`TieredJITCompiler` returns a fast tier-0 executable (`asmjit`, `tbc` or the
interpreter) and promotes the module to a tier-1 executable (MLIR) in the
background. This document reviews how 0.3 does that, records what is wrong
with it, and proposes the 0.4 design. Per-tier IR levels, more than two
tiers and on-stack replacement stay out of scope (§9).

## 2. How 0.3 works

- **Configuration** (`TieredCompiler.cpp`, constructor):
  - `engine.backend=<x>` pins single-tier compilation with `<x>`;
  - otherwise tier 1 is `engine.tier1.backend` (default MLIR, or the
    registry's default backend if MLIR is not built);
  - tier 0 is `engine.tier0.backend`, or the first available of `asmjit`,
    `bc`, interpreter.
- **`compileModule`:**
  1. traces and converts once;
  2. compiles tier 0 on the caller's thread and installs it in
     `ModuleState`;
  3. calls `promoteAsync`, which starts **one `std::thread` per module**
     (finished ones are joined when the next promotion starts). That thread
     compiles the same IR with the tier-1 backend, then swaps
     `ModuleState::executable` under the module's exclusive lock and bumps
     its version.
- **Handles** (`ModuleFunction`) see the new version on their next call and
  re-resolve. Superseded executables stay alive for as long as the handle
  that resolved them (issue #506).
- **Waiting:** `waitForPendingPromotions()` joins every promotion thread.
  The compiler's destructor calls it.

## 3. Findings

| # | Finding | Evidence | Effect |
|---|---|---|---|
| F1 | **No bound on concurrent promotions:** one thread per module in flight | Code | N concurrent query compiles start N MLIR compiles (3–5 ms each, more for real kernels) that compete with query execution |
| F2 | **Thread per promotion defeats MLIR state reuse.** #561 reuses `DialectRegistry`/`MLIRContext` per thread | Code: every promotion runs on a fresh thread | Tier 1 pays MLIR's full fixed cost (10.2 ms per TPC-H kernel without #561, 4.9 ms with it) on every promotion |
| F3 | **No cancellation.** The promotion checks its `weak_ptr` to the module only when it swaps | Code | A module dropped right after tier 0 is still compiled to the end. Short NebulaStream queries pay a full tier-1 compile for nothing |
| F4 | **Blocking waits.** The destructor waits for every promotion, including those of dead modules. `waitForPendingPromotions()` holds `threadsMutex_` while it joins, and `promoteAsync` takes the same mutex | Code | Engine shutdown waits for all queued MLIR work. Every `compileModule` on another thread stalls behind a wait, *after* its tier-0 compile, before it returns |
| F5 | **Silent failure.** A failure is logged and the module stays on tier 0 | Code | Callers cannot see which tier runs, whether promotion failed, or wait for one module |
| F6 | **Promotion duplicates `CompilationPipeline::compileIR`** (dump handler, statistics, unit ID) | Code | Its unit ID has one-second resolution (`<date>_<time>_tier1`), so promotions within the same second share a dump directory. The tier-1 report is not linked to the tier-0 unit ID |
| F7 | `engine.tier0.backend`/`engine.tier1.backend` take effect only when **both** are set | Code, `docs/options.md` | Setting only `engine.tier1.backend=cpp` is silently ignored |
| F8 | **Always eager.** Every module is promoted immediately, however long it will live | Code | The same waste as F3, even for modules that stay alive but run only briefly |
| F9 | Tier 1 starts only after tier-0 code generation returns, though the IR is ready before it | Code | Time to tier 1 includes the tier-0 backend time (small next to MLIR, but free to remove) |
| F10 | A two-tier compile runs the IR passes of `max(tier 0, tier 1)` | Code (`irOptimizationLevel`) | `asmjit` asks for the full pipeline on the critical path; solved in 0.4 by the optimizing conversion ([03](03-conversion-and-passes.md)) |

Measured on `main` (GCC 14, Release, tier 0 `tbc`, tier 1 `asmjit`, a
200-op function): time to tier 1 is 0.38 ms on average. Superseded tier-0
executables stay resident for as long as the handles that resolved them
(#506). This is intended, and 0.4 keeps it (§4.8).

## 4. Design for 0.4

### 4.1 A promotion service with a fixed worker pool (F1, F2)

- **One `PromotionService` per engine,** owning a job queue and up to
  `engine.tiered.promotionThreads` workers (default
  `max(2, hardware_concurrency / 4)`, so that one slow compile does not
  hold up every other promotion; 1 on a single hardware thread), created
  lazily and kept for the engine's lifetime.
- **Bounded thread count** whatever the number of modules compiled or in
  flight (F1).
- **Long-lived workers make #561's per-thread MLIR state reuse effective**
  for every promotion after the first one on each worker.
- **Worker contexts own no thread pool.** `mlir.enableMultithreading`
  defaults to `true` today, so every `MLIRContext` creates an LLVM thread
  pool of `hardware_concurrency` threads; with one long-lived context per
  worker the process would hold `promotionThreads × hardware_concurrency`
  threads. Worker contexts are therefore created with multithreading
  disabled, or share one engine-owned `llvm::ThreadPool` through
  `MLIRContext::setThreadPool`, sized by `engine.tiered.promotionThreads`
  ([05 §5](05-backends.md)). The pool belongs to the `PromotionService`
  and is destroyed after its workers have joined; contexts on caller
  threads, which outlive engines, never use it.
- **Admission:** `engine.tiered.maxQueuedPromotions` (default unbounded). A
  job beyond the cap is not queued; its module stays on tier 0 with the
  status `skipped` (§4.3).
- **Workers run at lower OS priority** where the platform allows it
  (`nice` on Linux, a background QoS class on macOS), so promotions do not
  slow the caller's tier-0 compile or the running query.

### 4.2 Job lifecycle and cancellation (F3, F4)

- A job holds the module's `weak_ptr`, the immutable NIR module and the
  options. It records the states `queued → running → done | failed |
  cancelled | skipped`.
- **Cancellation:**
  - a job whose module is gone is dropped when dequeued;
  - while running, the backend checks a cancellation token at stage
    boundaries (MLIR: after MLIR generation and after LLVM optimization).
    That costs one relaxed load per stage. The backend interface gains the
    token: `CompilationBackend::compile` takes a
    `const CancellationToken*`, null for synchronous compiles (M4.0).
- **Shutdown:** the engine cancels queued jobs and waits only for running
  ones, at most one compile per worker. No mutex is held while waiting, so
  compiles on other threads never block on a wait.

### 4.3 Status and API (F5)

| API | Meaning |
|---|---|
| `CompiledModule::tier()` | `interpreted`, `tier0` or `tier1` |
| `CompiledModule::promotionStatus()` | `none`, `queued`, `running`, `done`, `failed`, `cancelled` or `skipped`, plus the error message on failure |
| `CompiledModule::waitForPromotion(timeout)` | Waits for this module only |
| `CompiledModule::promote()` | Requests promotion now (policy `manual`, §4.4) |
| `NautilusEngine::waitForPromotions()` | Replaces the compiler-level `waitForPendingPromotions()` |

- **Failures** are caught with `catch (...)`, recorded in the status and in
  the statistics (`promotion.status`, `promotion.error`), and logged once.
  A failed promotion is not retried; the module keeps tier 0. Exception:
  a module that L0 hands out again (§4.6).
- **Statistics:**
  - `promotion.queueMs`, `promotion.compileMs` and
    `promotion.timeToTier1Ms`;
  - the tier-1 report links the tier-0 unit ID.

### 4.4 Promotion policy (F8)

> **Revised by [20 Function tiering](20-function-tiering.md):** the default is
> now `hot`, which counts the calls of each function and promotes functions
> one by one. What follows describes `eager` and `manual`, which are
> unchanged.

`engine.tiered.promotion` selects when a module is promoted (D8, decided):

| Value | Behavior |
|---|---|
| `eager` (default) | As in 0.3: queued right after conversion (§4.5) |
| `manual` | Only on `CompiledModule::promote()` |
| `none` | Not documented as a policy: the internal target of the deprecated alias `engine.tiered.backgroundPromotion=false` (§4.7), a single-tier compile with the tier-1 backend; set directly, it is rejected with a message naming `engine.backend` |

- **The default stays `eager`,** so behavior is unchanged unless a caller
  opts in.
- **`manual` lets the embedder decide.** For example, NebulaStream can
  promote a query once it is known to be long-running, and never promote
  one-shot queries.
- **No call-count policy in 0.4.** A `calls:<N>` policy would be the only
  change to the call hot path (the header-only `ModuleFunction`) and would
  need a threshold tuned per workload. Its benefit is small once
  cancellation (§4.2) stops promotions of dropped modules and a tier-1
  cache hit (§4.6) starts repeated queries on optimized code. It can be
  added later without a format or API break if NebulaStream data shows a
  need.

- **A delay for tier 1.** `engine.tiered.promotionDelayMs` (default 0)
  holds the tier-1 compile of an `eager` promotion back for that long. A
  module that is dropped earlier never costs a tier-1 compile, at the
  price of a later tier 1 for the others. The .NET runtime does the same
  with its call-counting delay (100 ms). It adds nothing to the call hot
  path. The job stays `queued` meanwhile and counts as pending for the
  waits; with the policy `manual` there is no delay.

### 4.4.1 Tier 0 once more, with the optional passes

The caller's tier-0 compile runs no optional passes ([03 §5](03-conversion-and-passes.md)),
so what they gain, a vectorized loop above all, came with tier 1 only:
after 10 to 20 ms of MLIR. The tier-0 backend compiles the same
module *with* the passes in a fraction of a millisecond. A promotion
therefore has a **first step**: it compiles with the tier-0 backend and the
optional passes, and installs the result as the new tier 0. The tier-1
compile follows.

- **When:** an optional pass applies to the module (`PassInfo::applies`, or
  a core pass that is turned on), the caller's compile left it out, both
  backends read the immutable NIR module (§4.5) and
  `engine.tiered.optimizeTier0` is on (the default). If the passes change
  nothing, no code is generated. With default options no optional pass is
  on, and a promotion is what it was.
- **Order:** the first steps of all jobs run ahead of all tier-1 compiles:
  they are short, and the queue of tier-1 compiles may be long. They do not
  wait for `promotionDelayMs`.
- **State:** the module stays `tier0` and its promotion `queued`; the
  version is bumped under the module's lock like for tier 1, and the caller
  drops its own tier 0 if this one came first. Cancellation, shutdown and
  admission are those of the job. A first step that throws is logged and
  the job goes on to tier 1.
- **Statistics:** its own report with `tier` = `tier0-optimized` and the
  unit ID of tier 0 plus `_tier0_optimized`.
- **It is not a third tier:** there is no further backend, no further state
  in the API, and no policy that decides between tier 0 and it.
- **One backend for both tiers** (`engine.tier0.backend` =
  `engine.tier1.backend`, or a build with one backend) compiled
  single-tier, passes included, on the caller's thread. A module for which
  an optional pass applies is now promoted from the backend without the
  passes to the same backend with them; every other module is compiled
  once, as before. `engine.backend=<x>` stays single-tier and synchronous.

### 4.5 Start tier 1 as soon as NIR exists (F9)

With `eager`, the job is queued right after conversion, *before* tier-0 code
generation. SSA-level NIR is immutable after conversion
([02](02-nir.md)), so the worker and the caller's tier-0 backend read it
concurrently without copying. A tier 1 that finishes first is installed,
and the tier-0 executable is then discarded unused:
- the caller installs tier 0 only if `ModuleState::version` is still 0,
  checked and written under the module's exclusive lock; otherwise it drops
  its tier-0 executable. Installing tier 0 does not bump the version, as
  in 0.3 (`TieredCompiler.cpp` assigns `state->executable` directly): no
  handle exists before `compileModule` returns, and new handles start
  unresolved;
- the worker installs tier 1 under the same lock and bumps the version,
  whether or not tier 0 is installed yet. The two never overwrite each
  other in the wrong order.

### 4.6 Caches and tiers ([08](08-caching.md))

- **Lookup points.** L1 is looked up **before tracing**, with the semantic
  key of [08 §2](08-caching.md): XXH3-128 over the caller's
  `engine.cache.key`, the code-affecting options block, the application
  options, the declared exports and the declared imports with each
  exporter's structural hash. Extension versions, the core and
  provider builds, and per payload the target CPU and features
  ([05 §5.1](05-backends.md)) are not in the key; they are checked on the
  stored entry at a hit. L0 and L2 are looked up after conversion.
  L1 and L2 ask for the tier-1 backend's payload first; L0 is keyed by the
  configured backends ([08 §2](08-caching.md)).
- **A hit with a usable tier-1 native payload skips tier 0 entirely.** The
  engine installs the tier-1 executable synchronously, with no tier-0
  compile and no promotion. This is what makes warm NebulaStream queries
  start on optimized code.
- **An L1 hit without a usable payload** (no payload for this backend, or
  a CPU or build mismatch) still skips tracing and conversion: the module
  is compiled from the stored NIR image, with tier 0 and promotion as
  usual. A mismatched payload is never executed.
- **What L1 stores:** the canonical NIR image of **every** compiled module,
  whatever tier ran, plus optional native payloads per backend, of tier 1
  only (below). On
  an L1 miss the image is stored right after conversion, so a later hit
  skips tracing even if only tier 0 ever ran (`manual` policy,
  `engine.backend=asmjit`, a promotion that failed or was cancelled).
- **Promotion results feed the caches:** a finished tier 1 is installed in the
  module's L0 entry (one entry for all tiers; its tier state is shared by every module that hit it, so it
  is promoted once, [08 §2](08-caching.md)) and, with a persisted native payload, its payload is added to the L1
  entry and stored in L2.
- **A promotion that did not come about is repeated.** With the policy
  `eager`, an L0 hit on an entry whose promotion was skipped (§4.1), or
  failed fewer than three times, queues it again. Otherwise the entry, and
  every module that hits it, would stay on tier 0.
- **Tier-0 executables are cached only in L0.** They embed process
  addresses and are cheap to rebuild from the NIR image, so L1 holds no
  tier-0 payload in 0.4.
- This is the same rule as [08](08-caching.md); the two documents must
  agree.

### 4.7 Configuration (F7)

- `engine.tier0.backend` and `engine.tier1.backend` can each be set alone.
  The other keeps its default.
- An unknown or unavailable backend fails at engine construction, not at
  the first compile.
- The tier-0 fallback order is `asmjit` → `tbc` → interpreter, since `bc`
  is removed ([05 §6.1](05-backends.md)).
- `engine.backend=<x>` keeps pinning single-tier compilation.
- **`engine.tiered.backgroundPromotion`** (0.3, `docs/options.md`) is a
  deprecated alias handled by the typed option registry (M1.4a):
  `false` keeps its 0.3 meaning, a single-tier compile with the tier-1
  backend and no promotion, and maps to `engine.tiered.promotion=none`;
  `true` maps to the default. When both are set, the alias wins and a
  warning is logged once. `none` is accepted as a value of
  `engine.tiered.promotion` only for this alias; `engine.backend` remains
  the documented way to pin a backend.

### 4.8 One compile path (F6)

- **Promotion calls `CompilationPipeline::compileIR`,** so dumps,
  statistics and unit IDs come from one place. The tier-1 unit ID is the
  tier-0 unit ID plus `_tier1`, so the dumps of one module sit side by
  side.
- **Retention is unchanged:** superseded executables stay resident for as
  long as the handles that resolved them (#506). Releasing them earlier
  needs in-flight call tracking on the hot path and is not in 0.4.

## 5. Where each change lands

| Change | Target | Why |
|---|---|---|
| Promotion service, cancellation, shutdown (§4.1, §4.2) | 0.4, M4 | Builds on NIR's immutability and #561 |
| Status API, statistics, one compile path (§4.3, §4.8) | 0.4, M4 | New public API |
| Promotion policy (§4.4) | 0.4, M4, opt-in `manual` (D8) | Default unchanged |
| Optimized tier 0 (§4.4.1), delay (§4.4) | 0.4 | Vectorized code without the wait for MLIR |
| Early start (§4.5), cache interplay (§4.6) | 0.4, M4/M5 | Needs NIR and the caches |
| Configuration cleanup (§4.7) | 0.4, M4 | Behavior change for half-set options |

## 6. Tests

- **Long-running engine:** 40,000 short-lived modules on one engine. It
  completes, the thread count stays at most `promotionThreads + 1` plus the
  shared LLVM pool of §4.1 (at most `promotionThreads` threads), and the
  virtual memory stays flat.
- **Cancellation:** dropping a module while its job is queued or running
  ends that job without installing anything. A running job ends at the next
  stage boundary.
- **Concurrent compiles with a wait in progress:** `compileModule` on other
  threads does not block (F4).
- **Shutdown:** engine destruction with 100 queued jobs returns after at most
  one compile per worker.
- **Failure:** a tier-1 backend that throws a non-`std::exception` value
  leaves the module on tier 0 with the status `failed`.
- **Policy:**
  - `manual` never promotes without `promote()`, and `promote()` from
    several threads at once queues one job;
  - `eager` queues exactly one job per L0 entry (per module when L0 is
    off); a module that hits an entry that is promoted or promoting queues
    none.
- **Caches:**
  - a warm L1/L2 hit with a matching payload runs tier 1 from the first
    call, with no tier-0 compile recorded in the statistics;
  - an L1 hit with `manual` policy and no promotion, and one with
    `engine.backend=asmjit`, skip tracing;
  - a payload whose target CPU does not match the host is not executed;
    the module is recompiled from the NIR image.
- **Early start:** a tier 1 that finishes before tier 0 is never
  overwritten by the tier-0 result.
- **Optimized tier 0 (§4.4.1):** it is installed while tier 1 still
  compiles, runs ahead of the tier-1 compiles of other modules, does not
  run without a pass that applies, and a failure in it does not stop the
  promotion.
- **Delay:** a module that is dropped within `promotionDelayMs` enters no
  tier-1 compile, and the end of the engine does not wait for the delay.
- **Alias:** `engine.tiered.backgroundPromotion=false` compiles single-tier
  with the tier-1 backend, and warns when combined with
  `engine.tiered.promotion`.
- **The differential fuzzer** runs with promotion forced (`eager`, one
  worker) and checks results across the swap.

## 7. Exit criteria (M4)

- No unbounded resource growth with the number of modules (the
  long-running test of §6).
- With 0.3's defaults, `ExecutionBenchmark` and TPC-H are no slower.
- With one worker per four cores, mean time to tier 1 on the NebulaStream
  suite is no worse than 0.3. The MLIR fixed cost per promotion after
  warm-up is at #561's level.
- The status API, statistics and options are documented in
  `docs/options.md` and `docs/engine.md`.

## 8. Risks

| Risk | Mitigation |
|---|---|
| A small pool delays tier 1 under load | `promotion.queueMs` makes it visible; `engine.tiered.promotionThreads` tunes it |
| Cancellation points inside MLIR/LLVM are coarse | Stage boundaries are enough: a running job costs at most one compile per worker |
| Early start (§4.5) runs tier 0 and tier 1 at once | Workers run at lower OS priority (§4.1), so the caller's tier 0 keeps its core |
| Callers relying on `waitForPendingPromotions()` | It is internal (`TieredJITCompiler`); `NautilusEngine::waitForPromotions()` replaces it without an alias (D17) |

## 9. Not in 0.4

- Per-tier IR levels and more than two tiers. (§4.4.1 compiles tier 0
  twice; it adds no tier.)
- On-stack replacement: a single long-running call stays in the tier it
  started in until it returns. NebulaStream calls a pipeline once per
  buffer, so a promotion takes effect at the next buffer.
- Releasing superseded executables before their handles are destroyed.
- Profile-guided tier-1 compilation (feeding tier-0 counters into MLIR).
- A call-count promotion policy (`calls:<N>`, §4.4). (Added after all, per
  function: [20](20-function-tiering.md).)
