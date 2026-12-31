# AGENTS.md: working on Nautilus

Nautilus is a tracing JIT compiler for C++: user code written with `val<T>`
is executed once per explored path, the recorded trace becomes an SSA IR (NIR),
and a backend turns it into executable code. It is
used for query compilation in NebulaStream. C++20; CMake + Ninja.

This file is for agents and people changing Nautilus itself. Users of the
library start at `docs/getting-started.md`. Subsystem notes live in
`AGENTS.md` files next to the code (§8).

## 1. Setup

- **Cloud sessions:** `.claude/hooks/session-start.sh` installs everything
  below. Nothing to do.
- **Elsewhere:** CMake ≥ 3.25, Ninja, Clang 21 (default) or GCC 14, ccache
  (optional), and clang-format 22 for the format check
  (`pip install clang-format==22.1.8`; `format.sh` prefers a binary named
  `clang-format-22`). Clang 18 and GCC 13 are too old.
- `.claude/settings.json` sets `CC=clang-21` and `CXX=clang++-21`.

## 2. Build

Presets (`CMakePresets.json`) build into `build/<preset>`:

| Preset | Use |
|---|---|
| `dev` | **default for iteration:** Release, every backend except MLIR, so no 500 MB MLIR download |
| `full` | what CI builds by default, MLIR included; first configure downloads MLIR |
| `debug` | Debug, no MLIR; tracing behaves differently at -O0 (#450) |
| `asan`, `tsan` | sanitizers, MLIR included; built with `-O1`, which compiles in about 30% less time than `-O3` |
| `nocompiler` | `ENABLE_COMPILER=OFF`, interpreted only (a CI leg) |
| `bench` | `ENABLE_BENCHMARKS=ON` |
| `wasm` | Nautilus itself as WebAssembly: the C API and the JavaScript API; needs an activated Emscripten SDK (`docs/wasm-engine.md`) |

```bash
cmake --preset dev
cmake --build --preset dev                                 # everything
cmake --build build/dev --target nautilus-execution-tests  # one target
```

Build only the targets you need; a full `dev` build takes about 6.5 minutes
from scratch (§9). Changing a header under `nautilus/include/` rebuilds almost everything.

## 3. Test

Test binaries (Catch2) under `build/<preset>/`:

| Binary | Covers |
|---|---|
| `nautilus/test/program-tests/nautilus-program-tests` | what traced functions compute, each on every stage: interpreter, reference trace (**Clang only**), evaluator, every backend, a saved image and artifact, a linked object, LLVM IR |
| `nautilus/test/execution-tests/nautilus-execution-tests` | the engine end to end: modules, tiers, options, threads, statistics, what single backends do |
| `nautilus/test/tracing-tests/nautilus-tracing-unit-tests` | tracer internals |
| `nautilus/test/val-tests/nautilus-value-tests` | `val<T>` semantics |
| `nautilus/test/common/nautilus-common-tests` | exception transport (arenas and the chunk pool are in the tracing tests) |
| `nautilus/test/rt-tests/nautilus-rt-tests` | `nautilus-rt` linked without `nautilus`: the helpers compiled code calls by name, the exception types |
| `nautilus/test/aot-tests/nautilus-aot-tests`, `nautilus-aot-linked-tests` | compiling ahead of time: what `aot::emit` refuses and writes; a program that links emitted kernels and `nautilus-rt`, not `nautilus` (`nautilus-<plugin>-aot-linked-tests` in `std` and `builtin`: with the runtime library of the plugin) |
| `nautilus/test/nir-tests/nautilus-nir-tests` | NIR (0.4): data structures, verifier, text form, canonical form and hash, images, option registry, conformance corpus |
| `nautilus/test/extension-tests/nautilus-extension-tests` | extensions in NIR: registry, verifier, text form, conversion |
| `nautilus/test/pass-tests/nautilus-pass-tests` | passes that a plugin adds to the pipeline |
| `nautilus/test/api-compat/nautilus-api-compat-tests` | the tests of 0.3 that use only the public API, unchanged: if one fails, the API changed |
| `plugins/c-api/test/nautilus-c-api-tests` | the C API (`docs/c-api.md`): strict C11 programs on every backend, what the builder rejects, native callees that fail, imports, images, SSA-level NIR (`nautilus/c/ir.h`) |
| `plugins/<name>/test/nautilus-<name>-tests` | each plugin (`std`, `simd`, `builtin`, `profiling`, `inlining`, …) |

The Rust API is tested with cargo (`docs/rust-api.md`), or by `ctest -R nautilus-rust-tests` with `ENABLE_RUST_PLUGIN=ON`.

```bash
ctest --preset dev -j8                                                         # everything: core and plugins
./build/dev/nautilus/test/execution-tests/nautilus-execution-tests "Tiered*"   # by test-case name
./build/dev/nautilus/test/execution-tests/nautilus-execution-tests "[tag]"     # by tag
ctest --test-dir build/dev/nautilus --output-on-failure -R Tiered              # through ctest
ctest --test-dir build/dev/plugins/std/test --output-on-failure                # one plugin
```

- **A new test is usually a `PROGRAM_TEST`**: one function and what it computes, run on every stage.
  `nautilus/test/README.md` shows it and says which other kind to write when.
- Run the tests of what you changed before pushing; CI runs all of them on
  15 configurations (`.github/workflows/pr.yml`). `tools/agent/affected-tests`
  names them: it maps changed files (arguments, or `git diff --name-only <base>`
  with `--base`) to the targets of this table and the checks to run.
- `NAUTILUS_IR_VERIFY=1` runs the IR verifier after every pass in the tests.
- **Reference dumps:** see the `regenerate-dumps` skill. Never regenerate
  dumps in the same commit as a behavior change.
- The differential fuzzer (`nautilus/test/fuzz/README.md`) checks every
  backend against a C++ oracle; `-DENABLE_FUZZER_REPLAY=ON` builds a replay
  driver that works with any compiler.

## 4. Format and style

- `./format.sh` checks, `./format.sh -i` fixes. CI uses **clang-format 22**;
  older versions report false violations and `format.sh` warns about it.
- Tabs, 120 columns, `#pragma once`. Follow the surrounding code:
  - classes and structs `PascalCase` (`TieredJITCompiler`);
  - functions, methods, locals and parameters `camelCase` (`compileTier`,
    `moduleOptions`);
  - private members of classes with a trailing underscore (`pipeline_`);
    plain structs without (`ModuleState::executable`);
  - macros and enumerators of `enum` tables `UPPER_CASE`.
  No tool checks the names; the code is the reference.
- `.clang-tidy` has a small set of checks that hold for the code as it is. CI
  runs them on the lines a pull request changes, and so does
  `tools/ci/clang-tidy-changed.sh build/dev` (needs `clang-tidy-diff`).
- Comments explain *why*; keep their density close to the surrounding code.
- **Errors** have three kinds, and the type says which:
  - *The user's code is wrong* (a traced function, a module, an option): an exception the user can catch, with a
    message that names what to change. In the tracer it is a diagnostic with a `NAUT-T` code
    (`docs/diagnostics.md`); elsewhere `RuntimeException`, or the type of the subsystem (`LinkError`, `ImageError`,
    `RegistrationError`, `ApiError`, `GPUException`). A wrong option value is `std::invalid_argument`.
  - *The input is valid and this backend or pass cannot do it*: `NotImplementedException`, which names the backend.
  - *Nautilus is wrong* (an invariant does not hold): `std::logic_error`. Never one of the above, so that a caller
    who handles the user's errors does not swallow it.

## 5. Where things are

| Path | Content |
|---|---|
| `nautilus/include/nautilus/` | public API: `val.hpp` and `val_*.hpp`, `Engine.hpp`, `Module.hpp`, `options.hpp`, `region.hpp`, `static.hpp`, `select.hpp`, `function.hpp` |
| `nautilus/src/nautilus/tracing/` | the tracer (`nir/`), snapshots, tags (`tag/`), diagnostics, copy attribution |
| `nautilus/src/nautilus/conversion/` | the trace (pre-SSA NIR) to SSA NIR |
| `nautilus/src/nautilus/passes/` | the optional passes on NIR, legalization of extensions, bundles (see its `AGENTS.md`) |
| `nautilus/src/nautilus/compiler/` | `CompilationPipeline`, `TieredCompiler` (tier 0 / tier 1 promotion), `Engine.cpp`, dumps and statistics |
| `nautilus/src/nautilus/compiler/backends/` | `asmjit` (x86-64, AArch64), `tbc` (threaded bytecode, optional copy-and-patch JIT), `mlir` (MLIR → LLVM), `cpp` (C++ source + system compiler) |
| `nautilus/src/nautilus/link/` | named modules, linking by signature and guarantees, import slots, the lifecycle (13 §4.4; see `compiler/AGENTS.md`) |
| `nautilus/src/nautilus/rt/`, `nautilus/include/nautilus/rt/` | `nautilus-rt`: the `nautilus_rt_*` helpers and the exception types, a library that must link without the rest (`docs/plans/nautilus-0.4/21-aot.md` §4.5) |
| `nautilus/include/nautilus/aot/`, `nautilus/src/nautilus/aot/` | `aot::emit`: a module as an object and a C header for a program without an engine (`docs/plans/nautilus-0.4/21-aot.md`); the object comes from `nautilus/src/nautilus/compiler/backends/mlir/MLIRLinkable.cpp` |
| `nautilus/src/nautilus/nir/` | NIR, the IR: data structures, verifier, text form, images (see its `AGENTS.md`) |
| `plugins/c-api/` | the C API on `tracing/nir/ModuleRecorder`; `-DENABLE_C_API_SHARED_LIBRARY=ON` builds `libnautilus-c`, `-DENABLE_C_API_RUST_TEST=ON` tests it from Rust |
| `plugins/rust/` | the Rust API on the C API (`docs/rust-api.md`); `-DENABLE_RUST_PLUGIN=ON` with `-DENABLE_C_API_SHARED_LIBRARY=ON` tests it |
| `third_party/asmjit/` | vendored AsmJit 1.25 with Nautilus patches, marked `[Nautilus]`; `NAUTILUS.md` there names the upstream commit and lists the patches |
| `third_party/xxhash/` | vendored xxHash (XXH3-128 for the NIR structural hash) |
| `plugins/` | `c-api`, `std`, `simd`, `builtin`, `specialization`, `inlining`, `gpu`, `profiling`, `cache` and `wasm` (off by default, on in the presets), `lint` (clang-tidy checks, off by default), each with its own tests; `wasm/engine` is the build of Nautilus itself for WebAssembly |
| `nautilus/test/` | tests (§3, `nautilus/test/README.md`), `common/` the harness, `data/` reference dumps, `benchmark/`, `fuzz/` |
| `docs/` | user documentation; `docs/options.md` lists every option, `docs/diagnostics.md` every diagnostic code, `docs/vectorization.md` explains `simd.vectorize`. The target `nautilus-doc-examples` compiles every C++ and C example (`tools/doc-check/doc-examples.py` describes the annotations) |
| `tools/` | playground (web UI, and an MCP server with the tools `compile`, `stages`, `run`, `benchmark`, `explain`: `tools/playground/README.md`), `tools/agent/` (`affected-tests`: the test targets for changed files), `tools/ci/` (`run-tests.sh <directory>`: the tests of a build directory in parallel, each part with its own `TMPDIR`; `clang-tidy-changed.sh <build directory>`: clang-tidy on the changed lines; `check-option-defaults.py`: the defaults that the code reads options with against the registry), stencil generator for `tbc`, perf helpers, `nir-opt` (`nautilus-nir-opt`: read, verify, print, hash NIR), `nir-run` (`nautilus-nir-run`: compile `.nir` with a NIR backend and run its `; run` directives), `gpu-validate` (validation of the GPU plugin on hardware), `aot` (`nautilus-aot`: an object and a header of a saved module, `docs/aot.md`) |

## 6. Debugging and measuring

- **Options from the environment:** `NAUTILUS_OPTIONS="engine.backend=asmjit;dump.all=true"`
  layers options over every engine (`docs/options.md`).
- **Dumps:** `dump.after_nir_tracing`, `dump.after_nir_conversion`, `dump.all`,
  `dump.console=true` (to stdout), `dump.graph`; backend dumps such as
  `dump.after_asmjit_generation` and `dump.after_asmjit_assembly`.
- **Statistics:** `engine.logStatistics=true` logs per-stage timings;
  `NAUTILUS_STATISTICS_FILE=<path>` appends one JSON line per compile.
- **Performance work:** see the `perf-investigation` skill (callgrind recipes,
  what the benchmark bot's numbers mean). `tools/latency/run-callgrind-local.sh` runs the instruction-count gate of
  the `callgrind-gate` CI job (NIR against `main`, thresholds in `nautilus/test/baselines/callgrind-gates.json`).
- `NAUTILUS_DETERMINISTIC=1` makes two runs execute the same instructions (measurement only, `docs/options.md`).
- `engine.backend=<x>` pins a single backend; without it the engine compiles
  tier 0 (`asmjit` where available) and promotes to MLIR in the background.

## 7. Changes, commits, pull requests

- 0.4 work branches from `nautilus-0.4` and targets it; `main` takes only
  fixes and is merged into `nautilus-0.4` regularly.
- One logical change per commit; imperative commit subjects ("Fix …",
  "Add …"), with the why in the body.
- Format before committing; run the affected tests.
- CI (`pr.yml`) builds GCC 14, Clang 19/21, Debug, macOS, ARM, ASan, TSan,
  `ENABLE_COMPILER=OFF`, FFI closures, GPU and short-circuit-bool variants,
  plus the format check and the fuzzer smoke corpus. The benchmark bot
  comments with ratios against `main`: shared runners vary by ±30%, and only
  the 200% alert is a signal. Compare suspicious ratios with code your
  change cannot affect before acting on them.
- The 0.4 design is in `docs/plans/nautilus-0.4/`.

## 8. Skills and subsystem notes

Project skills in `.claude/skills/`:

| Skill | Use it to |
|---|---|
| `build-and-test` | pick a preset, build the right targets, run and interpret the tests |
| `ir-change` | add or change an IR operation everywhere it must be handled |
| `extension-plugin` | add an extension type, operation or intrinsic from a plugin, with its fallback, lowerings and tests |
| `perf-investigation` | measure compile time or generated-code quality before and after a change |
| `regenerate-dumps` | update `nautilus/test/data` reference dumps correctly |
| `memory-check` | check retention and leaks of a long-running engine: arena-pool counters, the 40,000-module probe, ASan/LSan |
| `asm-diff` | compare the machine code of the `asmjit` backend before and after a change, or with the 0.3 baseline |
| `nautilus-review` | review user code written with `val<T>` for tracing and codegen quality |

Subsystem notes: `nautilus/src/nautilus/nir/AGENTS.md`, `nautilus/src/nautilus/tracing/AGENTS.md`,
`nautilus/src/nautilus/compiler/AGENTS.md`,
`nautilus/src/nautilus/compiler/backends/AGENTS.md`, `plugins/AGENTS.md`.

## 9. Reference numbers

Measured in a cloud session (Clang 21, `dev` preset): configure ~4 s, full
build ~6.5 min from scratch; `ctest -j4` in a build with every backend and the
LLVM IR tests (2,798 tests) ~70 s. The session hook takes ~30 s on a
fresh container and well under a second afterwards.
