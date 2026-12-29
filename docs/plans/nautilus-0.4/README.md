# Nautilus 0.4: Design

Status: implemented on `nautilus-0.4`. These documents are the record of the design: where one differs from the
code, the code and the `AGENTS.md` files next to it are right. What is left to do is in
[19-code-quality.md](19-code-quality.md).

This is the main design document for Nautilus 0.4. Every change described
here ships together in the 0.4 release. Each component has its own
document, listed in §4; this document holds the goals, the evidence, the
architecture, the decisions, compatibility, the release plan and the risks.

**How to read this plan:**

- Start with §1–§3 for goals and architecture, and §6 for the release plan.
- [16-implementation-plan.md](16-implementation-plan.md) turns the release
  plan into ordered work packages.
- Then read the component documents in order. Each one has the same
  structure: purpose, today and what it costs, design, migration from the
  open PRs, milestone exit criteria, risks.
- [p0-baseline.md](p0-baseline.md) has the measurements every claim about
  cost refers to.

**Terms:**

| Term | Meaning |
|---|---|
| NIR | The flat intermediate representation of 0.4 ([02](02-nir.md)) |
| Pre-SSA level / SSA level | The two levels of NIR: what tracing records (variables, recording order; not yet in SSA form), and what everything after the conversion uses |
| Canonical / derived data | NIR sections that are serialized and hashed, and sections that are rebuilt after load |
| Conversion | The single optimizing pass from pre-SSA level to SSA level ([03](03-conversion-and-passes.md)) |
| Legalization | The NIR→NIR rewrite that prepares a module for one backend |
| Extension | A plugin-defined operation, type, rule or pass ([04](04-extensions.md)) |
| Artifact | A serialized module: NIR image, optional native payloads, compatibility descriptor ([07](07-serialization.md)) |
| L0 / L1 / L2 | In-process, semantic-key and structural caches ([08](08-caching.md)) |
| Re-run | A repeated execution of a traced body to explore another branch direction ([01](01-tracing-frontend.md)) |
| Cut-over | The one PR that switches the engine from the 0.3 pipeline to the 0.4 pipeline and deletes the 0.3 trace, IR and lowerings ([16 §2](16-implementation-plan.md)) |
| M1–M8, D1–D21 | Milestones (§6) and decisions (§8) |

## 1. Summary

Nautilus 0.4 is built around **one flat, extensible, serializable
intermediate representation, NIR.** Tracing, optimization, every backend,
serialization, caching and the C API all read and write it. The
user-facing C++ API (`val<T>`, `static_val`, the engine, modules,
`region()`, `nautilus::function`, `invoke`) stays source-compatible.
Internals, the plugin API and the on-disk formats change.

Goals, in priority order:

1. **Latency.** First call to native code in at most 0.75 µs per IR
   operation end to end on large linear functions, against 1.3–2.5 µs today
   (1.7–3.3x faster). The budget is about 0.25 µs/op each for tracing, the
   conversion and the backend. Tracing becomes linear in program size for
   code that uses explicit control flow.
2. **Reuse.** Compiled modules can be serialized, shipped and cached. A warm
   start skips tracing and code generation (the cache stack in #529 measured
   −67% on the NebulaStream suite).
3. **Extensibility.** Plugins add operations, types, rules and passes
   without changes to the core.
4. **One source of truth.** A single IR format for in-memory compilation,
   the wire format, the cache and the C API.

**Scope:**

- **Platforms:** Linux x86-64 and AArch64, macOS AArch64. Persisted native
  payloads target Linux ELF (x86-64 and AArch64). Every other platform reuses artifacts through the portable NIR
  image.
- **Concurrency:** concurrent compiles stay safe, as in 0.3. Each compile
  owns its trace and NIR arenas, and a finished NIR module is immutable.
  The extension registry is frozen by its first reader (engine
  construction, or an earlier image load, text parse or C API module
  creation, [13 §6.5](13-nir-spec.md)), and caches
  lock per key ([02 §3.4](02-nir.md), [08](08-caching.md)).
- **Not in 0.4:**
  - per-tier IR levels, more than two tiers, on-stack replacement
    ([11 §9](11-tiered-compilation.md));
  - lazy per-function compilation;
  - a new optimizing tier;
  - a new native backend, a second AsmJit mode or a custom register
    allocator (`asmjit` keeps AsmJit's allocator);
  - any TPDE backend or adapter.

  TPDE, Flying Start, MIR, copy-and-patch and the Wasm baseline compilers
  are related work only.

## 2. Evidence: what P0 measured

From [p0-baseline.md](p0-baseline.md) (`main` and #561, six scalable corpus
functions, two backends measured (`bc`, `asmjit`; MLIR numbers from CI and
#561), callgrind profiles), plus #561's TPC-H analysis from nautilus-duck.

| Finding | Consequence |
|---|---|
| **IR passes are the largest stage on linear code:** 62–68% of the compile on `main`, still 44–53% with #561. Building `FunctionRewriter` tables is 44% of all instructions | Optimization moves into the conversion, and the fixed-point pipeline leaves the critical path ([03](03-conversion-and-passes.md)) |
| **Replay dominates branchy code:** 69–78% of the compile; 270,300 replayed ops for 300 `if`s, 900 with `region()` | Explicit control flow that can be mixed with implicit control flow; a cheaper replay cursor ([01](01-tracing-frontend.md)) |
| **On TPC-H (#561), 61% of tracing is re-runs** (4,687 re-runs replaying 631,000 recorded ops), and **39% of recorded ops are `val` copies** | Cheaper follow and paused paths, early end of paused passes, fewer copies ([01 §4](01-tracing-frontend.md)) |
| **Tag-trie fan-out costs about 3x tracing per op** with many distinct call sites | Hashed trie children ([01](01-tracing-frontend.md)) |
| **3–5 heap allocations per IR op on linear code, 18–25 on branchy code;** every op materialized twice | Flat trace and NIR in recycled arrays ([02](02-nir.md)) |
| **AsmJit is superlinear on call-heavy code** (~4 µs per call at 5000 calls); the cause was a quadratic loop in Nautilus's own AsmJit liveness patch, now fixed (−46% compile time at 5000 calls, identical code) | `asmjit` keeps AsmJit's allocator; its remaining costs drop with NIR ([05](05-backends.md)) |
| **MLIR has a fixed cost of 3–10 ms per compile** | #561's per-thread state reuse becomes part of the MLIR backend ([05](05-backends.md)) |

## 3. Architecture

```
            ┌──────────── C++ frontend ────────────┐      ┌── other frontends ───┐
 user code ─┤ implicit tracing (replay, tags)      │      │ C API builder        │
            │ explicit If/While/For (region-based) │      │ deserializer         │
            └──────────────┬───────────────────────┘      └──────────┬───────────┘
                           ▼                                         │
                 NIR, pre-SSA level (flat trace)                     │
                           ▼                                         │
      optimizing conversion: SSA + fold + CSE + use counts           │
                           ▼                                         ▼
     ┌──────────────────────── NIR, SSA level ────────────────────────────┐
     │ insts · extra · ConstPool · pointers · blocks · functions · names   │
     └───┬───────────────┬──────────────────┬────────────────┬────────────┘
         │               │                  │                │
   legalization,     backends           serializer        IR-hash cache key
   optional passes   asmjit ·            artifacts:            │
                     tbc · MLIR ·        NIR image +           │
                     cpp · GPU           native payloads       │
                         │                  │                  │
                         ▼                  ▼                  ▼
                 executable module ◄── loader ◄── caches (L0 · L1 · L2)
                 + runtime bindings
```

The extension registry sits beside all stages: every stage looks up
operations and types through it.

### 3.1 Why one IR, and where unification stops

| Option | Meaning | Decision |
|---|---|---|
| One encoding and infrastructure | trace and IR share the instruction format, ids, side tables, extension registry, verifier, printer and serializer | **Yes** |
| One level | tracing writes SSA directly | **No.** Two levels of one format, trace and SSA. Implicit tracing needs variables, recording order and stable ids during block splits, which SSA must not have. Direct SSA emission for fully explicit functions is a later option |
| In-memory layout = wire layout | zero-copy loads; the cache key hashes bytes; the C API reads records | **Yes, for canonical sections only.** Derived data (use counts, loop info, snapshots, CSE tables) is rebuilt after load |
| One IR for every backend | no backend-specific IR in core | **Yes, up to legalization**, a NIR→NIR rewrite. Bytecode, MLIR and machine code stay internal to each backend |
| MLIR as the core IR | Nautilus IR as an MLIR dialect | **No.** Its fixed and per-op costs miss the latency budget by an order of magnitude; MLIR stays a backend |
| Host and GPU | kernels are NIR with extension ops | **Yes** |

Details and rationale: [02-nir.md](02-nir.md).

## 4. Components

| # | Document | Content | Built on |
|---|---|---|---|
| 01 | [Tracing frontend](01-tracing-frontend.md) | Cheaper implicit tracing; fewer and cheaper re-runs and copies; explicit `If`/`While`/`For` on region scopes, mixable with implicit control flow; the flat trace | #300, #561 (statistics) |
| 02 | [NIR](02-nir.md) | Instruction format, sections, levels, canonical vs. derived data, mutation model, unified-IR rationale | #532 (format rules) |
| 03 | [Conversion and passes](03-conversion-and-passes.md) | Optimizing trace→SSA conversion, legalization, optional and plugin passes | — |
| 04 | [Extensions](04-extensions.md) | Extension operations, types, rules and passes; registry lifecycle; migration of the in-tree plugins | — |
| 05 | [Backends](05-backends.md) | Backend roles; the `asmjit` backend on NIR with AsmJit's allocator; MLIR; `tbc`; C++; GPU; removal of `bc` | #561 (MLIR state reuse) |
| 06 | [Semantics](06-semantics.md) | Declared call effects and cheaper exception handling (exception default unchanged); signless integers | — |
| 07 | [Serialization](07-serialization.md) | Artifacts, pointers, runtime bindings, provenance | #527, #529, #532 |
| 08 | [Caching](08-caching.md) | L0 in-process, L1 semantic, L2 structural caches | #528 |
| 09 | [C API](09-c-api.md) | The C interface to NIR and the engine | #531 |
| 10 | [Observability](10-observability.md) | Statistics, the latency corpus, dumps, tooling | #561, #524 |
| 11 | [Tiered compilation](11-tiered-compilation.md) | Review of `TieredJITCompiler`; a promotion service with a worker pool, cancellation, status API, opt-in promotion policy, early tier-1 start, cache-aware tiering | 0.3 tiered compiler, #561 |
| 12 | [Validation](12-validation.md) | How each component is tested; performance-gate method; new test infrastructure | #544 (fuzzer), the corpus |
| 13 | [NIR specification](13-nir-spec.md) | Normative definition of NIR: types, encoding, operations and semantics, level invariants, canonical form, binary image, versioning | #532 (format rules) |
| 14 | [IR comparison](14-ir-comparison.md) | NIR compared with LLVM IR, MLIR, WebAssembly, Cranelift, QBE, SPIR-V, LuaJIT IR and Zig AIR; gaps and lessons | — |
| 15 | [Agent experience](15-agent-experience.md) | Contributors: `AGENTS.md`, skills, doc check, NIR text parser, error codes; users: diagnostics with codes and hints, readable compile errors, `explain()`, playground MCP server, user plugin, docs that compile | agent tooling on `nautilus-0.4`, `tools/playground` |
| 16 | [Implementation plan](16-implementation-plan.md) | Work packages per milestone with files, tests and done-when checks, grouped into 19 PRs; build alongside, one cut-over, no bridge; recorded 0.3 baselines and the API-compat suite; CI legs; dependency graph, tracks and effort | 01–15, 17 |
| 17 | [GPU backends](17-gpu.md) | The GPU plugin rebuilt last (M7); Metal production ready, CUDA experimental: device compilers (NVRTC, Metal) plus a host runtime instead of generated host code; `gpu` extension ops with CPU fallbacks; `gpu.launch`; a memory model with device buffers (D20); errors as exceptions; shared memory, atomics, warp ops; caching; validation without a GPU runner (D21); division on the device (D19) | 0.3 GPU plugin |
| 18 | [Rust API](18-rust-api.md) | Implemented: a Rust crate on the C API, as a plugin: `Val<T>`, `Var<T>`, control flow with closures, `invoke` of Rust functions, safe slices, an optional macro for native syntax, the plugins | 09 |
| 19 | [Code quality after the cut-over](19-code-quality.md) | Plan: what an audit of every component found, and the order of the work: gates and hygiene, one source of truth for the encoding of NIR, for names, options and errors, then the split of the large files, then plugins and tests | all |
| 20 | [Function tiering](20-function-tiering.md) | Implemented: functions are promoted one by one when they are hot (`engine.tiered.promotion=hot`, the default), from a slice of the module; specialized variants for the integer arguments that steer a function, with guards in the handles | 11, 03, the specialization plugin |
| 21 | [Ahead-of-time compilation](21-aot.md) | Proposal, outside the 0.4.0 release plan: a traced module as a relocatable object and a C header that link without the engine; link-symbol policy on the payload lowering, bindings as a context argument, `nautilus-rt`, `NAUT-A` diagnostics, the generator pattern for builds | 07, 05 |
| — | [Validation of 0.4.0](validation-0.4.0.md) | The release criteria of §6: what holds, what is open and what it needs | — |
| — | [P0 baseline](p0-baseline.md) | Measurements behind this design | design study (closed #562) |

## 5. Compatibility and versioning

| Surface | 0.4 |
|---|---|
| `val<T>`, `static_val`, `region()`, `nautilus::function`, `invoke`, engine, module, options | **Source-compatible.** Renamed options keep deprecated aliases through 0.4.x |
| Explicit control flow | **New**, opt-in, mixable with implicit control flow |
| Named modules and imports | **New:** modules can import exported functions of other modules by name, linked by reference; inlining across modules is an optional pass; saved images bundle their imports and are self-contained ([13 §4.4, §8.5](13-nir-spec.md)) |
| Exception default of `invoke` | **Unchanged** (D4 = b). New, optional: `invoke<no_throw>`/`nothrow` and effect declarations ([06](06-semantics.md)) |
| Plugin intrinsic API (`IntrinsicRegistry`, `MLIRIntrinsicPlugin`, `AsmJitIntrinsicPlugin`) | **Replaced** by the extension API, without a shim: the plugin API is internal surface, and the migration guide covers it. The in-tree plugins are migrated |
| `IRGraph`, `ir::Operation`, IR passes | **Removed** (internal) |
| IR text dumps, `test/data` | **New format** |
| `bc` backend | **Removed** (D6). `tbc` covers its roles; `engine.backend=bc` fails with an error that names `tbc` ([05 §6](05-backends.md)) |
| Serialization, artifacts, cache entries | **First persisted formats.** The PRs are ported onto NIR, not released on the 0.3 IR |
| C API | **New**, on NIR; source- and ABI-compatible within 0.4.x (append-only enums, no struct layout changes, `nautilus_c_api_version()` checked at load); a NIR major version is a C API major version ([09 §6](09-c-api.md)) |
| Artifacts and cache entries across 0.4.x (D12) | **NIR images stay loadable** within 0.4.x: patch releases do not change the format, and minor format bumps only add feature bits and wider strides. **Native payloads are tied to the exact build** and are recompiled from the NIR image after an upgrade. A 0.5 image is rejected by 0.4 with a clear error |
| Integer edge cases (D10) | **Defined:** division by zero and `MIN / -1` throw `nautilus::ArithmeticException`; shift amounts are masked. Undefined in 0.3. Every backend lowers them from its M4 port ([06 §4, §4.2](06-semantics.md)) |
| Floating point (D11) | IEEE strict, no fast-math; float→int casts saturate instead of being undefined ([06 §4.1](06-semantics.md)) |

Version identities recorded in every artifact: the core version (semver),
the NIR format (major.minor + feature bits), the artifact format, and each
extension's `name@version`.

## 6. Release plan: everything in 0.4

All changes ship together as Nautilus 0.4. There are no interim feature
releases and no temporary formats.

- **Development happens on `nautilus-0.4`.** `main` takes only fixes;
  merge `main` into `nautilus-0.4` weekly.
- **The open PRs are ported onto NIR:**

  | PR | Lands as | Milestone |
  |---|---|---|
  | #300 explicit control flow | region-based constructs | M2 |
  | #527 / #528 / #529 | artifacts, L1 cache, runtime bindings | M5 |
  | #532 IR serialization | the canonical-section serializer | M1 |
  | #531 C API | the C API on NIR | M5 |
  | #561 | MLIR state reuse (M4); tracing statistics (M2) | M2, M4 |

- **The milestones are internal checkpoints.** Work lands as the 19 PRs of
  [16 §4](16-implementation-plan.md); a milestone is reached when its exit
  criterion holds on `nautilus-0.4`, measured with the CI matrix and the
  latency corpus.

| Milestone | Content | Exit criterion |
|---|---|---|
| **M1 Foundations** | NIR specification 1.0 ([13](13-nir-spec.md)) implemented: format with levels, the core opcode set, exceptions and the canonical/derived split; verifier with stable diagnostic codes, printer (with a normative grammar), parser and serializer, and the conformance material of [13 §11](13-nir-spec.md); a typed option registry with code-affecting options; `ExtensionRegistry` with backend-independent intrinsic identities; latency corpus driver added and running in CI; recorded 0.3 baselines and the frozen API-compat suite ([16 §2](16-implementation-plan.md)); bounded chunk pool for arenas ([02 §4.1](02-nir.md)); `bc` backend removed (D6); CI (`pr.yml`, benchmarks, NebulaStream) running on `nautilus-0.4`, with ASan, UBSan and TSan legs; validation infrastructure of [12 §5](12-validation.md): loader/verifier fuzzer, reference machine, NebulaStream CI job against `nautilus-0.4` (D16) | Every opcode round-trips through builder, printer, parser, serializer and loader; golden images load or are rejected as specified; every in-tree intrinsic visible through the registry in every preset, including `dev` and `nocompiler` |
| **M2 Frontend** | The NIR tracer, a second `TracingInterface` implementation that writes the flat trace, with the tag-trie, tag-map, replay-cursor and value-ref fixes; re-run and copy reductions (R1–R5, C1–C3); explicit control flow (port of #300); tracing statistics; replay diagnostics | Checked by the M2 gate (M2.8): tracing ≥ 30% cheaper on `distinctSites1024` (callgrind ratio); TPC-H re-run share ≤ 35% of tracing with the shipped default of `tracing.unwindPausedPasses`; explicit `chainedIf` traced in one pass with zero replayed ops; mixed functions correct under the fuzzer |
| **M3 Conversion** | Optimizing conversion; legalization; optional copy passes; plugin pass hooks | No IR pass runs on a default compile (`irPasses.pipelineIterations` = 0); op counts ≤ today's after the full pipeline; fuzzer clean |
| **M4 Backends** | `tbc`, `cpp` and MLIR on NIR (GPU in M7), each lowering the defined semantics of D10/D11; `asmjit` on NIR with AsmJit's allocator and fewer virtual registers; **the cut-over:** the engine switches to the 0.4 pipeline and the 0.3 trace, `IRGraph`, passes and lowerings are deleted ([16 §2](16-implementation-plan.md)); modules and linking; the promotion service of [11](11-tiered-compilation.md); decision D3 | End to end ≤ 0.75 µs/op on linear code (reference machine; callgrind ratios in CI, D9); execution benchmarks no worse than 0.3 per backend |
| **M5 Reuse** | Artifacts and loader; provenance classes; runtime bindings; L0/L1/L2 caches; C API | Warm NebulaStream suite ≥ 60% faster than cold, i.e. warm wall time ≤ 40% of cold ([08 §5.1](08-caching.md)); every #527/#528 negative test ported and failing closed |
| **M6 Semantics and extensions** | Declared call effects and cheaper exception handling; edge-case folding and the plugin side of D10/D11 (the backends lower them from M4; safe constant divisors and shift masks fold from M3); plugin API on signless widths (NIR itself is signless from M1); extension types (`simd.vec`, `builtin.i128`); in-tree plugins migrated; SIMD and int128 ring buffers removed | Plugin suites green; SIMD tests pass on every backend without the 32-value lifetime rule, int128 tests without the 64-value rule |
| **M7 GPU** | The GPU plugin rebuilt on NIR; Metal production ready, CUDA experimental ([17](17-gpu.md)); off from the cut-over until here | [17 §6](17-gpu.md): gaps G1–G9 closed; GPU suite clean on Metal hardware and the emulator; Metal performance targets met |
| **M8 Release** | Migration guide; user documentation (§6.2); NebulaStream on the release candidate; x86-64 and AArch64; sanitizers; the API-compat suite on every backend | Release criteria below |

**Order and parallelism:**

- M1 comes first: everything else writes or reads NIR. Within M1, the
  extension registry (M1.7) is on the critical path; the binary image is
  not, because `tbc` (M4.0) needs only the parser and the registry.
- **The new pipeline is built next to the old one and replaces it in one
  cut-over;** there is no bridge between the 0.3 IR and NIR
  ([16 §2](16-implementation-plan.md)). The only compatibility requirement
  is the user-facing API of §5.
- The new tracer (M2), the conversion (M3) and the `tbc` port (M4) are
  built and tested on their own before the cut-over; the cut-over needs
  only `tbc`. The other backends, frontend features and passes follow.
- M5 needs M4; M6 needs M3 and M4.
- M7 (GPU) needs M4, the plugin pass hooks of M3 and the division
  semantics of M6 (M6.1); its caching WP (M7.6) needs M5's caches. It runs
  beside M5 and M6.
- M8 closes.
- **Critical path and elapsed time** ([16 §6, §15](16-implementation-plan.md)):
  NIR core → extension registry → NIR tracer → conversion → cut-over →
  MLIR → promotion service → M4 exit → M6.1 → GPU → release. Summed from
  the work-package sizes it is about 45.5–95 weeks elapsed (about 70 with
  mid-range sizes), for 111.5–251 engineer-weeks of work in 72 work
  packages.

**Release criteria:**

1. All core, plugin and NebulaStream suites green on x86-64 and AArch64,
   with ASan, UBSan and TSan (separate legs).
2. Latency corpus (µs/op on the reference machine; CI gates as callgrind
   instruction-count ratios against the recorded 0.3 baselines, D9):
   - end to end ≤ 0.75 µs/op on linear code;
   - tracing linear in the number of `if`s when written explicitly;
   - no case slower than 0.3.
3. No execution-time regression per backend on `ExecutionBenchmark` and on
   TPC-H (nautilus-duck), `asmjit` included ([05 §4.3](05-backends.md)).
4. Warm NebulaStream suite ≥ 60% faster than cold: warm wall time ≤ 40%
   of cold, cold being the cache plugin on an empty directory and warm a
   second fresh-process run on it, on the reference machine
   ([08 §5.1](08-caching.md)).
5. `test/api-compat/` passes on every backend, unchanged except for the
   conversions of `val<bool>` to `bool` that #626 rejects: 0.3's user-API
   tests that include public headers only and neither name a backend nor
   parse IR or dump text, and the examples, each on the backends it
   supports, frozen after `bc` was removed (its GPU tests enabled from M7;
   [16 §2](16-implementation-plan.md)).
6. The GPU suite passes on Metal (with validation layers) and on the grid
   emulator in CI, every kernel compiles for CUDA, and the Metal
   performance targets of [17 §4.8](17-gpu.md) are met; CUDA ships as
   experimental (D21).
7. Migration guide: plugin intrinsics → extensions, signless integers in
   plugins, renamed options, the GPU memory model.

### 6.1 Testing and validation

[12-validation.md](12-validation.md) has the tests per component and the
measurement method (D9). These rules apply to every milestone:

- **The differential fuzzer** (production-ready since #544) compares
  backends and the interpreter on every change. It is extended with:
  - mixed implicit and explicit control flow;
  - extension ops with handlers enabled and disabled;
  - serialization round trips and cache hits;
  - signless-integer edge cases.
- **Recorded 0.3 baselines** (corpus counts and timings, op counts,
  `asmjit` assembly, `ExecutionBenchmark`, TPC-H), refreshed from `main`,
  replace side-by-side comparison with 0.3; **the frozen API-compat suite**
  (0.3's user-API tests and examples) proves the API is unchanged
  ([16 §2](16-implementation-plan.md)).
- **Reference dumps** (`test/data`) are regenerated in isolated and
  reviewed commits, once per format change or behavior-changing work
  package, never together with the behavior change.
- **The latency corpus and benchmarks** run on `nautilus-0.4` with the 200%
  alert. Each milestone's exit criterion is checked on them.
- **The CI matrix of `main`** runs on `nautilus-0.4` from M1.11 on (GCC 14,
  Clang 19/21, macOS, ARM, ASan, UBSan and TSan), plus NebulaStream and
  nautilus-duck (TPC-H).

### 6.2 User documentation

M8 updates the user-facing documents in `docs/` to 0.4:

| Document | Update |
|---|---|
| `tracing.md`, `graphs.md` | the new pipeline and the NIR dumps |
| `control-flow.md`, `loops.md`, `region.md` | explicit control flow |
| `functions.md` | the `invoke` exception default |
| `options.md`, `engine.md` | options, caches, artifacts |
| `simd.md`, `builtin.md`, `std-plugin.md` | extension types; the ring-buffer lifetime rule disappears |
| `exception_handling.md` | landing pads in NIR |
| `getting-started.md` | the default backend |

New documents: the extension API, serialization and caching, the C API, and
the migration guide from 0.3.

## 7. Risks

| Risk | Mitigation |
|---|---|
| One release concentrates risk | Internal milestones with exit criteria; release criteria gate 0.4; the new chain runs every execution-test function before the cut-over; recorded 0.3 baselines and the API-compat suite check each milestone against 0.3 |
| `nautilus-0.4` drifts from `main` | `main` takes fixes only; weekly merges; full CI and corpus on the branch |
| Region-based explicit control flow has corner cases | `region()`'s rules and diagnostics; fuzzer with mixed functions; #300's tests as the base |
| In-memory = wire layout constrains evolution | Per-section strides and feature bits; derived data never serialized |
| Provenance classes miss a raw-address path | Fail closed by default; #527's negative tests |
| Wrong `nothrow`/`pure` declarations | Debug-mode checks (terminate handler, shadow effect checks) ([06 §3.3](06-semantics.md)) |
| L2 hash collisions | 128-bit hash plus a full image comparison on hit |

## 8. Decisions

| # | Question | Decision or proposal |
|---|---|---|
| D1 | Order of the work | As in §6: foundations first, then frontend and conversion (the measured hot spots) |
| D2 | Native backend | **Decided:** one `asmjit` backend on NIR that keeps AsmJit's register allocator; no custom allocator in 0.4 (a later, data-driven option), no second mode, no new backend, no TPDE |
| D3 | Default backend | **Decided at the M4 exit (M4.10): `asmjit` is the default, as tier 0 and single-tier, on x86-64 and AArch64; `tbc` elsewhere.** The criterion of [05 §9](05-backends.md) held on the instruction-count gates of D9, measured on the head of the M4.10 PR (callgrind, pinned image, ratios against 0.3 from `main`): `asmjit`'s backend costs 0.31 of 0.3's on `straight` from N = 1000 (target 0.58, i.e. 0.25 µs/op), end to end 0.18 (target 0.275, i.e. 0.75 µs/op), `calls` costs 15.9k, 14.6k and 14.5k instructions per call at N = 100, 1000 and 5000 (linear), `asm-diff` finds no code-size regression and no loop longer than in 0.3's lowering, and the `asmjit` tests pass on the x86-64 and AArch64 CI legs. Open: the µs/op figures on the reference machine; a miss there reopens this decision and makes `tbc` the default ([16 §10, M4.10](16-implementation-plan.md)) |
| D4 | Exception default of `invoke` | **Decided: (b)** keep 0.3's default; add optional `nothrow` and effect declarations; cheaper exception handling ([06 §3](06-semantics.md)) |
| D5 | Cache and serialization PRs | **Decided:** ported onto NIR; no separate 0.3 formats |
| D6 | Keep `bc` beside `tbc` | **Decided:** drop `bc` in 0.4, in M1, so it is never ported to NIR; `tbc` is the interpreting backend ([05 §6](05-backends.md)) |
| D7 | Scope of the unified IR | **Decided:** as in §3.1: one encoding with trace and SSA levels; in-memory = wire layout for canonical sections (little-endian, 8-byte-aligned); NIR down to legalization only; MLIR stays a backend |
| D8 | Promotion policy | **Decided, then revised:** `eager` stayed the default with opt-in `manual` and no call-count policy ([11 §4.4](11-tiered-compilation.md)); [20](20-function-tiering.md) makes `hot` the default, which counts calls per function and promotes functions one by one |
| D9 | How performance gates are measured | **Decided:** gates are callgrind instruction counts in a pinned CI container image, expressed as ratios against the recorded 0.3 baseline of the same function in the same container; µs/op targets are checked on one dedicated reference machine at milestone exits only; shared runners report wall clock only ([10 §2](10-observability.md)) |
| D10 | Integer edge cases | **Decided:** wrap on overflow; division by zero and `MIN / -1` throw `nautilus::ArithmeticException` (a cold-path call to a runtime helper through the capture thunk); shift amounts masked, emitted only where the target does not mask; lowered by every backend in its M4 port ([06 §4](06-semantics.md)) |
| D11 | Floating-point semantics | **Decided:** IEEE strict, no fast-math in 0.4; saturating float→int casts ([06 §4.1](06-semantics.md)) |
| D12 | Compatibility across 0.4.x | **Decided:** NIR images loadable across 0.4.x; native payloads tied to the exact build and recompiled from the image (§5) |
| D13 | Extensions registered after the registry freezes | **Decided:** the registry freezes at the first `NautilusEngine` construction; a later registration is an error naming the extension; register everything before the first engine is built ([04 §3.7](04-extensions.md)) |
| D14 | Debug info and profiling on NIR | **Decided:** source locations in the optional `debug` section, recorded only on request; `asmjit` and `tbc` register their code so `perf.sample` works with the default backend ([05 §7](05-backends.md)) |
| D15 | GPU testing without GPU CI | **Decided:** CUDA compile-only in CI; Metal executes on the hosted macOS runner; a manual Metal run on an Apple-silicon Mac on the M8 checklist ([12 §4](12-validation.md)). Extended by D21 for M7 |
| D16 | NebulaStream migration | **Decided:** the NebulaStream CI job runs against `nautilus-0.4` from M1 on; it reports until the M4 exit and gates from then on. The user-facing API does not change, so only behavior changes and NebulaStream's own plugins need patches, shipped by the PR that needs them |
| D17 | Deprecated surfaces | **Decided:** deprecated aliases exist only for the user-facing API (renamed options); each keeps a test that checks it still works and warns once ([12 §2](12-validation.md)). Internal surfaces (the plugin intrinsic API, `TieredJITCompiler::waitForPendingPromotions`) are replaced without shims |
| D18 | Agent experience | **Decided:** `AGENTS.md` as the contributor guide (imported by `CLAUDE.md`); skills, presets and a session hook on `nautilus-0.4` first; in 0.4 a NIR text parser, diagnostic codes with hints, `explain()`, a playground MCP server and a user plugin ([15](15-agent-experience.md)) |
| D19 | Integer division on the GPU | **Decided:** inside device functions, division and remainder by zero and `MIN / -1` give defined, non-throwing results (`x / 0 = 0`, `x % 0 = x`, `MIN / -1 = MIN`, `MIN % -1 = 0`), emitted in NIR so the CPU fallback matches ([17 §4.7](17-gpu.md)) |
| D20 | GPU memory model | **Decided:** `gpu::DeviceBuffer<T>` and `gpu::ManagedBuffer<T>`; kernel pointer arguments must point into device-accessible memory and are checked; 0.3's Metal host-pointer copy kept as a compatibility path with a declared size, never past it ([17 §4.4](17-gpu.md)) |
| D21 | GPU validation without GPU hardware | **Decided:** no GPU runner and no NVIDIA hardware. Metal executes in CI on the hosted macOS runner with validation layers and is **production ready**. CUDA is validated by a CPU grid emulator and an NVRTC/`ptxas` compile leg on every PR and ships as **experimental**, marked in `docs/gpu.md`; a recorded run on NVIDIA hardware can lift the label later ([17 §5](17-gpu.md)) |

## References

- T. Schwarz, T. Kamm, A. Engelke. *TPDE: A Fast Adaptable Compiler Back-End
  Framework.* CGO 2026. [arXiv:2505.22610](https://arxiv.org/abs/2505.22610)
- A. Engelke, T. Schwarz. *Compile-Time Analysis of Compiler Frameworks for
  Query Compilation.* CGO 2024. [PDF](https://home.cit.tum.de/~engelke/pubs/2403-cgo.pdf)
- T. Kersten, V. Leis, T. Neumann. *Tidy Tuples and Flying Start.* VLDB
  Journal 2021. [DOI](https://link.springer.com/doi/10.1007/s00778-020-00643-4)
- A. Kohn, V. Leis, T. Neumann. *Adaptive Execution of Compiled Queries.*
  ICDE 2018. [PDF](https://db.in.tum.de/~leis/papers/adaptiveexecution.pdf)
- V. Makarov. *MIR.* [Repository](https://github.com/vnmakarov/mir)
- H. Xu, F. Kjolstad. *Copy-and-Patch Compilation.* OOPSLA 2021.
  [arXiv:2011.13127](https://arxiv.org/abs/2011.13127)
- M. Braun et al. *Simple and Efficient Construction of Static Single
  Assignment Form.* CC 2013.
- LuaJIT IR, Cranelift, Zig AIR: flat, index-based IR designs.
