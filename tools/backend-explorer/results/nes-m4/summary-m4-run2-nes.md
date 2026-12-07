# Backend explorer rerun: NebulaStream (`nes`) workload on Apple M4 (run 2)

## Setup

- **Commit:** `76ede1d202920f86b97d7b00a7eff80ab9c1cf5d` (`origin/claude/backend-explorer-nes-workload`), worktree `../nautilus-nes`, no tracked changes, kernels untouched.
- **Machine:** Apple M4, 10 cores (4 performance + 6 efficiency), 16 GB, macOS 27.0.1 (26A434). On AC power, `caffeinate -i`, otherwise idle (load ~1.2). No pinning (`--cpu` needs `taskset`, which macOS lacks) and no governor.
- **Compiler:** Homebrew clang 21.1.8 (`llvm@21`), Release, MLIR 22.1.8. The cpp backend calls `cc` at run time, which is Apple clang 21.0.0 (clang-2100.3.34.2).
- **Smoke:** 365 configs × 6 kernels, 93 reference measurements, about 11 min.
- **Full:** 132 configs × 6 kernels, `--process-reps 3`, 5 compile reps, 10 samples × 5 ms, 34 reference measurements. 13:29–14:05 UTC (35 min).
- The build in `cmake-build-explorer` comes from this morning's run of the same commit. Ninja had nothing to rebuild.

## Commands

```bash
git fetch origin claude/backend-explorer-nes-workload
git worktree add ../nautilus-nes origin/claude/backend-explorer-nes-workload   # already existed
cd ../nautilus-nes
export SDKROOT=/Library/Developer/CommandLineTools/SDKs/MacOSX26.5.sdk
cmake -S . -B cmake-build-explorer -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_BACKEND_EXPLORER=ON \
      -DCMAKE_CXX_COMPILER=/opt/homebrew/opt/llvm@21/bin/clang++ -DCMAKE_C_COMPILER=/opt/homebrew/opt/llvm@21/bin/clang
cmake --build cmake-build-explorer --target nautilus-backend-explorer   # "no work to do"

# zsh does not word-split $KERNELS, so use an array
KERNELS=(--kernel nesNexmarkQ1Map --kernel nesNexmarkQ2Filter --kernel nesNexmarkQ8Join \
         --kernel nesYsbFilterGroupSum --kernel nesLrbSlidingAvg --kernel nesClusterSlidingSum)
RUNNER=cmake-build-explorer/tools/backend-explorer/runner/nautilus-backend-explorer

caffeinate -i python3 tools/backend-explorer/explore.py run --quick "${KERNELS[@]}" --runner $RUNNER --out smoke-m4-run2.json
caffeinate -i python3 tools/backend-explorer/explore.py run --runner $RUNNER "${KERNELS[@]}" \
    --sweep backends --sweep backend-flags --sweep ir-passes --sweep asmjit-passes --sweep mlir-levels \
    --process-reps 3 --out results-m4-run2-nes.json
python3 tools/backend-explorer/explore.py report results-m4-run2-nes.json --out report-m4-run2-nes.html
python3 analyze-nes.py results-m4-run2-nes.json > analysis-m4-run2-nes.txt   # drift-corrected numbers (uses explore.drift_factors)
```

## Correctness

Every configuration was `ok` and returned the expected checksum on all six kernels: all 365 in the smoke run and all 132 in the full run. All reference measurements matched as well. No configuration failed or was nondeterministic.

## Drift

The reference (mlir O3) varied very little:

- **Runtime:** the smoothed geomean factor ranged from 0.992 to 1.003, a 1.1% range over 35 min. Raw per-kernel max/min ranged from 1% to 6%.
- **Compile:** the factor ranged from 0.988 to 1.005, a 1.7% range. Raw per-kernel max/min ranged from 6% to 10%.

The report shows no drift banner, because it only appears above 5%. The cloud VM drifted by 36%.

## Results (drift-corrected, geomean over the 6 kernels)

| Configuration | Compile ms | Run ms |
|---|---:|---:|
| mlir O3 default | 6.5 | 8.20 |
| mlir O3 + IR strength reduction (`ir.runOptimizationPasses` + `ir.enableStrengthReduction`) | 6.6 | 8.08 |
| mlir llvm O2 + codegen O2 | 6.4 | 8.16 |
| mlir llvm O0 + codegen O3 | 2.7 | 8.52 |
| asmjit O2 default | 0.1 | 9.45 |
| asmjit best variant (O3 without constant-branch-folding) | 0.2 | 9.16 |
| cpp -O3 / -O3 -march=native | ~382 | 7.96 |
| cpp -O0 (default) | 372 | 54.6 |
| tbc jit (+ LICM/CSE) | 0.1–0.2 | 62.6–65.6 |
| tbc interpreter | 0.1–0.2 | 82.6–85.7 |
| bc default | 0.1 | 156 |

### Cheapest by compile + N × run

| N | Cheapest overall (geomean ms) | Runner-up / note |
|---|---|---|
| 1 | asmjit O3 variants, 9.4 (asmjit O2 default about the same) | best mlir is 11.2 |
| 10 | mlir llvm O0 + codegen O1, 87.3 | ~20 mlir O0/O1 variants within 1%; asmjit is 91.8 (+5%) |
| 100 | mlir O3 + IR strength reduction, 816 | mlir O3 default ~826 (+1.3%); asmjit 916 (+12%); cpp 1213 |
| 1000 | mlir O3 + IR strength reduction, 8093 | cpp -O3 8394 (+3.7%); asmjit 9159 (+13%) |
| 10000 | cpp -O3, 80070 | mlir O3 + IR strength reduction 80857 (+1.0%) |

**Where the winner changes** (geomean, N varied continuously):

- N < 3.7: asmjit
- N from 3.7 to about 13: mlir with llvm O0
- N from about 13 to about 3600: mlir O3 (with IR strength reduction)
- N above about 3600: cpp -O3

**Break-even points:**

- **asmjit vs mlir O3 default:** asmjit saves about 6.4 ms of compile but runs about 1.25 ms (about 15%) slower per call, so mlir O3 pays off after about 5 runs.
- **asmjit vs mlir O0:** mlir O0 pays off after about 3 runs.
- **cpp -O3 vs mlir:** cpp needs about 375 ms more compile time to gain about 0.12 ms per run, so it only pays off after thousands of runs.

### Per kernel

| Kernel | N = 1 | N = 10 | N = 100 | N = 1000 | N = 10000 |
|---|---|---|---|---|---|
| Q1 map | asmjit | asmjit | mlir llvm O1/O3 | mlir | mlir |
| Q2 filter | asmjit | mlir O0 | mlir (no inliner) | mlir | mlir |
| Q8 join | asmjit | mlir O0 | mlir O3 + SR | mlir O3 + SR | cpp -O3 |
| YSB | asmjit | mlir O0 | mlir O3 + LICM | cpp -O3 | cpp -O3 |
| LRB | asmjit | mlir llvm O2 | mlir llvm O2 | cpp -O3 -march=native | cpp -O3 -march=native |
| Cluster | asmjit | mlir O3 + SR | mlir O3 + SR | cpp -O3 | cpp -O3 |

Within each winning backend, the gaps between the top configurations are mostly below 1%. The full lists are in `analysis-m4-run2-nes.txt`.

## Reproducibility vs this morning's run (same machine, commit and build)

- Per-config geomeans agree within about 1%. For example, mlir O3 default was 6.6 / 8.24 then and is 6.5 / 8.20 now.
- The winner at each N is the same, and the crossovers are close: 3.9 / 11.5 / 4600 then, 3.7 / 13 / 3600 now.
- The N = 10000 winner flips between cpp -O3 and cpp -O3 -march=native. They differ by 0.1%, which is noise.

## Compared with the cloud-VM reference (rough expectation only)

- **Speed:** the M4 runs the mlir code about 3× faster (8.2 vs 24 ms) and compiles it about 3× faster (6.5 vs 19 ms).
- **Same ordering:** asmjit wins at N = 1, and mlir O3 or a near-equivalent wins from about N = 10 up to the thousands.
- **asmjit is relatively stronger here:** it is 15% slower than mlir O3, against 50–70% on the VM. Interpreters are relatively weaker: tbc is 8× slower than mlir and bc 19×.
- **cpp compiles much more slowly here:** about 380 ms against about 51 ms. This is the run-time `cc`, Apple clang, so cpp only wins at very large N. On the VM the Q8 join already preferred cpp from N = 100; here only at N = 10000.

## Caveats

- Compare results only from the same machine and commit.
- Keep `--process-reps` at 3 or more for final numbers; 1 is only a quick look.
- The kernels model only the queries' hot loops, not NebulaStream's generated pipelines, runtime calls or hash map.
- Unpinned macOS run: the scheduler may move work between P- and E-cores. The low drift suggests this did not matter much.
- On 0.4-based builds `bc` and the three `ir.disable{ConstantFolding,EmptyBlockElimination,AttributeInference}` toggles don't exist, so skip those comparisons.
- `--sweep llvm-ablation` was not run.
