# Release validation of 0.4.0

The release criteria of [README §6](README.md#6-release-plan-everything-in-04), and what is known about each (M8.2).
**The release is not validated yet:** criteria 1, 3, 4 and 6 need machines or repositories that no run has used so far.

| # | Criterion | State |
|---|---|---|
| 1 | Core, plugin and NebulaStream suites on x86-64 and AArch64, with ASan, UBSan and TSan | Nautilus: CI. **NebulaStream: open** |
| 2 | Compile latency | Instruction counts: met. **µs/op on the reference machine: open** |
| 3 | No slower code, `ExecutionBenchmark` and TPC-H | **Open** |
| 4 | Warm NebulaStream suite in ≤ 40% of the cold time | **Open** |
| 5 | `nautilus/test/api-compat` unchanged on every backend | Met, with one exception: see "`main`" below |
| 6 | GPU suite on Metal and the emulator, CUDA compiles, performance on Metal | Emulator and CUDA compile: met. **Metal hardware: open** |
| 7 | Migration guide | Met: [migration-0.3-to-0.4.md](../../migration-0.3-to-0.4.md) |

## What is met, and how it was checked

- **Criteria 1, 5 and 6, x86-64, December 2026.** One machine without a GPU, Clang 21, Release, all backends, the GPU and
  cache plugins on, `NAUTILUS_IR_VERIFY=1`:
  - `ctest` without the fuzzers, on top of #639 and with #626: 1,996 tests, 6 skipped, one failure that only the verifier
    reports: "the status says what a version relies on and which guard failed" (#639) records an assignment to a variable
    that is defined in a later block (`NIR-V050`). Its results are right, and it passes without the verifier. They include
    `api-compat` on every backend, the GPU suite on the `cpu` and `emulator` devices, the LLVM IR references and a
    project that uses the installed package.
  - The fuzzers, all 11 CTest suites, before #639: 2,000 programs each plain, with edge arithmetic, through saved images and with the
    verifier after every pass, 500 through the caches, 500 on the types of the `simd` and `builtin` plugins, the seed and
    regression corpora, and the two GPU suites. All agree. The saved, cached and verified runs leave out `cpp`.
  - The cache tests under ASan and under TSan, without MLIR, before that merge: clean.
- **AArch64, macOS, GCC 14 and the sanitizers for the other suites** are legs of `pr.yml`. The release needs a green run
  of all of them on the commit that is tagged.
- **Compatibility fixtures** (D12): the files in `nautilus/test/nir-tests/compat/0.4.0` load and run on every backend.
- **Criterion 2 in CI.** The callgrind gate on `nautilus-0.4` (commit `ac1d6274`, December 2026) has no failure and no
  unmet target. Compared with 0.3, end to end on `tbc` and `asmjit`:

  | Case | `tbc` | `asmjit` | Target (`asmjit`) |
  |---|---|---|---|
  | `straight`, 10,000 operations | 0.078 | 0.305 | 0.583 |
  | `loopBody`, 10,000 operations | 0.111 | 0.407 | 0.426 |
  | `chainedIfExplicit`, 300 `if`s | 0.169 | 0.375 | 1.0 |
  | `calls`, 5,000 calls | 0.522 | 0.723 | 1.0 |

  Explicit `if`s trace in linear time: 154,126, 1,025,369 and 2,980,410 instructions for 10, 100 and 300 of them.

## What is open

| Needs | For | How |
|---|---|---|
| A build of NebulaStream | 1, 4 | `.github/workflows/nebulastream-nightly-0.4.yml` starts only from the default branch, so it has never run |
| The reference machine | 2, 3, 4 | [12 §5](12-validation.md); no machine is assigned |
| A TPC-H run | 3 | `.github/workflows/tpch-duck.yml` is skipped until the repository variable `TPCH_DUCK_ENABLED` is `true`, and nautilus-duck must be reachable |
| A Mac with an Apple GPU | 6 | `tools/gpu-validate/`; the suite, then the benchmarks with the targets of [17 §4.8](17-gpu.md) |
| An NVIDIA GPU | nothing (CUDA is experimental, D21) | `tools/gpu-validate/`; CUDA code has only been compiled, never run |

## `main`

0.4 takes #626, which makes `val<bool>::operator bool` explicit. That is the one change to the API which criterion 5
freezes. In `nautilus/test/api-compat`, eight lines that store a `val<bool>` in a `bool` and 120 Catch2 assertions, which
only GCC rejects, got a `static_cast<bool>`; its README and the migration guide explain it. NebulaStream needs the same
changes.

It also takes #625 (lint plugin), #627 (offsets of `ptr - n`), #629 (narrow stack arguments on Apple arm64) and #635
(deterministic inlining pass). With them, 0.4 has everything that `main` has up to `a717fa95`.

## Planned for 0.4 and not done

- The 0.3 pipeline is still there as `tracing.nirTracer=false`. The plan deletes it at the cut-over; the migration guide
  calls it a deprecated fallback.
- M2.7 (lazy copies), an investigation.

## Before the tag

1. Take what `main` got after `a717fa95`.
2. Run what the table above lists and record the results here.
3. Merge `nautilus-0.4` into `main`, remove "(unreleased)" from `CHANGELOG.md`, and tag `v0.4.0`.
4. Start the scheduled workflows once by hand; they run from the default branch only.
