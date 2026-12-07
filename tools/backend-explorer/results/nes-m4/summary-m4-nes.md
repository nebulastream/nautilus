# Backend explorer: NebulaStream (`nes`) workload on an Apple M4 Mac

## Setup

- **Commit:** `76ede1d202920f86b97d7b00a7eff80ab9c1cf5d` (`origin/claude/backend-explorer-nes-workload`), worktree `../nautilus-nes`, no changes.
- **Machine:** Apple M4 (4 performance + 6 efficiency cores, 10 in total), 16 GB, macOS 27.0.1 (26A434), on AC power, `caffeinate -i`, otherwise idle. No core pinning: macOS has no `taskset`, so `--cpu` is unavailable, and there is no governor setting.
- **Compiler:** Homebrew clang 21.1.8 (`llvm@21`), Release, MLIR 22.1.8. The cpp backend calls `cc` at run time, which is Apple clang 21.0.0 (clang-2100.3.34.2).
- **Smoke:** 365 configs × 6 kernels, 1 process. 11 min.
- **Full:** 132 configs × 6 kernels, `--process-reps 3`, compile reps 5, samples 10 × 5 ms, 34 reference measurements. 35 min (07:58–08:34 UTC).

## Commands

```bash
git fetch origin claude/backend-explorer-nes-workload
git worktree add ../nautilus-nes origin/claude/backend-explorer-nes-workload
cd ../nautilus-nes
export SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk
cp -R <existing>/mlir-22.1.8 cmake-build-explorer/      # instead of downloading
cmake -S . -B cmake-build-explorer -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_BACKEND_EXPLORER=ON \
      -DCMAKE_CXX_COMPILER=/opt/homebrew/opt/llvm@21/bin/clang++ -DCMAKE_C_COMPILER=/opt/homebrew/opt/llvm@21/bin/clang
cmake --build cmake-build-explorer --target nautilus-backend-explorer

# zsh does not word-split $KERNELS, so use an array
KERNELS=(--kernel nesNexmarkQ1Map --kernel nesNexmarkQ2Filter --kernel nesNexmarkQ8Join \
         --kernel nesYsbFilterGroupSum --kernel nesLrbSlidingAvg --kernel nesClusterSlidingSum)
RUNNER=cmake-build-explorer/tools/backend-explorer/runner/nautilus-backend-explorer

caffeinate -i python3 tools/backend-explorer/explore.py run --quick "${KERNELS[@]}" --runner $RUNNER --out smoke-m4.json
caffeinate -i python3 tools/backend-explorer/explore.py run --runner $RUNNER "${KERNELS[@]}" \
    --sweep backends --sweep backend-flags --sweep ir-passes --sweep asmjit-passes --sweep mlir-levels \
    --process-reps 3 --out results-m4-nes.json
python3 tools/backend-explorer/explore.py report results-m4-nes.json --out report-m4-nes.html
python3 analyze-nes.py results-m4-nes.json > analysis-m4-nes.txt   # drift-corrected summary numbers
```

## Correctness

Every configuration was `ok` with the expected checksum on all six kernels: all 365 in the smoke run and all 132 in the full run. The 34 reference measurements matched too. No configuration failed or was nondeterministic.

## Drift

The reference configuration (mlir O3) barely moved. After smoothing, the geomean drift factor stayed within 0.994–1.004 for run time (1.0% range) and 0.993–1.003 for compile time (0.9%). Raw per-kernel run-time spread was 1–4%. Compile-time spread was 4–14%, the largest on Q1, whose compile is short. The cloud VM drifted by 36%, so on this machine the correction makes almost no difference.

## Results (drift-corrected geomean over the six kernels, compile ms / run ms)

Each value is divided by the reference's drift factor at the configuration's `measuredEpoch`, using explore.py's own `drift_factors`: compile by the compile factor, run by the run factor.

| Configuration | M4 | Cloud VM (rough expectation) |
|---|---|---|
| mlir O3 default | 6.6 / 8.24 | 19.1 / 24.2 |
| mlir O3 + IR opt passes + strength reduction (fastest mlir) | 6.6 / 8.06 | – |
| mlir O1 + codegen O3 | 6.4 / 8.26 | 17.7 / 24.7 (O1 + cg O2) |
| mlir O0 (+ codegen O3) | 2.8 / 8.52 | 8.5 / 27.9 |
| asmjit O2 default | 0.1 / 9.45 | |
| asmjit best (O3 without local-cse) | 0.2 / 9.16 | 0.4–0.5 / 36–41 |
| cpp -O3 / -O3 -march=native | 379–381 / 7.97 | ~51 / ~32 |
| cpp -O1 | 374 / 8.57 | |
| tbc jit (+ LICM, CSE) | 0.1–0.2 / 63–65 | ~0.4 / ~140 |
| tbc interpreter | 0.1–0.2 / 82–86 | ~0.4 / ~230 |
| bc default | 0.1 / 156 | ~0.4 / ~420 |

Per kernel, run ms (mlir O3 / mlir O0 / asmjit O2 / cpp -O3):

| Kernel | mlir O3 | mlir O0 | asmjit O2 | cpp -O3 |
|---|---|---|---|---|
| Q1 map | 4.34 | 4.59 | 4.63 | 5.12 |
| Q2 filter | 3.83 | 3.90 | 5.07 | 4.04 |
| Q8 join | 6.89 | 7.10 | 8.6 | 6.47 |
| YSB | 8.87 | 8.97 | 9.9 | 7.73 |
| LRB | 19.83 | 20.69 | 21.3 | 18.29 |
| Cluster | 15.55 | 16.24 | 16.8 | 13.64 |

## Cheapest configuration by compile + N × run (geomean)

| N | Winner | Total | Runner-up / note |
|---|---|---|---|
| 1 | asmjit O3 without local-cse | 9.4 ms | many asmjit variants within 0.5%; best mlir is 11.3 ms (O0) |
| 10 | mlir O0 + codegen O3 (no inliner) | 87.6 ms | other mlir O0 variants +0.2–0.4%; best asmjit 91.8 (+5%) |
| 100 | mlir O3 + IR opt passes + strength reduction | 814 ms | mlir O3/O2 variants +1–2%; asmjit 916; cpp 1212 |
| 1000 | same | 8071 ms | mlir variants +1–2%; cpp -O3 8401 (+4%) |
| 10000 | cpp -O3 -march=native | 80150 ms | cpp -O3 +0.1%; best mlir +0.6% |

Crossovers on a continuous N:
- asmjit wins up to about N ≈ 4.
- mlir O0 wins from about N ≈ 4 to 11.
- mlir O3 (+ IR passes) wins from about N ≈ 11 to 4600.
- cpp -O3 -march=native wins from about N ≈ 4600.

mlir O3 default against asmjit default breaks even at about (6.6 − 0.1) / (9.45 − 8.24) ≈ 5.4 runs.

Per kernel:
- **N = 1:** asmjit wins all 6 kernels (5–21 ms).
- **N = 10:** mlir wins 5 of 6, at O0 on Q2 and YSB and at O3 on Q8, LRB and Cluster. Q1 is the exception: asmjit O2 + licm wins it, because asmjit is as fast as mlir there.
- **N = 100:** mlir wins all 6, at O1–O3.
- **N = 1000:** mlir on Q1, Q2 and Q8; cpp -O2/-O3 already wins YSB, LRB and Cluster (by 0–2%).
- **N = 10000:** cpp wins every kernel except Q1 and Q2, which stay with mlir O3 and mlir O1 respectively.

The best mlir variants differ by only 1–2%. That is about the noise level, so "O3 + IR passes + strength reduction" beating plain O3 is not a meaningful difference.

## Short runs vs long runs, compared with the cloud VM

- **Short runs:** asmjit wins, as on the VM (tie with mlir O0 at N = 1 there, 4 of 6 kernels to asmjit). On the M4 asmjit wins all 6 kernels at N = 1. mlir O0 takes over at about 4 runs.
- **Long runs:** mlir O3 wins N = 10–1000. MLIR's advantage over asmjit is small here: asmjit runs only about 1.1–1.3 ms (13%) slower per batch, compared with about 12 ms (50%) on the VM. AArch64 asmjit code is much closer to LLVM on this machine.
- **cpp:** it compiles in about 380 ms (vs about 51 ms on the VM) because it starts Apple `cc` (an xcrun shim) and dlopens the result. It runs fastest on YSB, LRB and Cluster, so it wins only from N ≈ 4600 (overall) or N ≈ 1000 (those three kernels). On the VM the Q8 join switched to cpp at N = 100; here Q8 goes to cpp only at N = 10000.
- **Interpreters:** they are about 3x faster than on the VM in absolute terms, but they lose at every N.

## Caveats

- Compare results only from the same machine and commit. The M4 and the cloud VM differ about 3x in absolute numbers and in the relative cost of asmjit and cpp.
- Keep `--process-reps` at 3 or more for final numbers; 1 is only for a quick look.
- The kernels model only the queries' hot loops. They leave out NebulaStream's generated pipelines, runtime calls (buffers, slice stores, emit) and hash map.
- This commit is not 0.4-based: `bc` and the `ir.disable*` toggles exist and were measured. On 0.4-based builds `bc` and the three `ir.disable{ConstantFolding,EmptyBlockElimination,AttributeInference}` toggles don't exist, so skip those comparisons there.
- No core pinning on macOS. The scheduler may place the runner on an efficiency core, but the flat drift timeline (±1%) suggests it stayed on performance cores.
- cpp compile times reflect Apple `cc` and `dlopen` on macOS, so they are not comparable with Linux.
