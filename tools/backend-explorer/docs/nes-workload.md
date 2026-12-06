# NebulaStream workload

The `nes` kernels in `runner/BenchmarkKernels.hpp` model the hot pipelines of NebulaStream's systest benchmark
queries (`nes-systests/benchmark_small` and the queries `.github/nebulastream/benchmark.toml` measures). They use the
same tuple schemas and row layout as the systest sources. The inputs are synthetic, generated once with fixed seeds.

| Kernel | Query | Input | One run on mlir -O3 |
|---|---|---|---|
| `nesNexmarkQ1Map` | Nexmark Q1: `SELECT price * 89 / 100 FROM bid` | 8M bids | ~24 ms |
| `nesNexmarkQ2Filter` | Nexmark Q2: `SELECT * FROM bid WHERE auctionId % 123 = 0` | 8M bids | ~25 ms |
| `nesNexmarkQ8Join` | Nexmark Q8: `bid JOIN auction ON auctionId = id`, 10 s tumbling window | 128k auctions, 1M bids | ~18 ms |
| `nesYsbFilterGroupSum` | YSB: `WHERE event_type < 1`, `SUM(user_id)` per campaign, 30 s tumbling window | 2M events | ~29 ms |
| `nesLrbSlidingAvg` | Linear Road Q1: `AVG(speed)` per (highway, direction, position / 5280), `HAVING avg < 40` | 1M reports | ~42 ms |
| `nesClusterSlidingSum` | Cluster monitoring: `SUM(cpu)` per jobId | 1M events | ~34 ms |

Times are from a 4-core cloud VM (Xeon @ 2.30 GHz). Unlike the built-in kernels, which are sized to well under a
millisecond, these are sized to tens of milliseconds per run on mlir -O3, about one NebulaStream query's worth of
tuples. The `NES_*_COUNT` macros at the top of the header change the sizes.

What the kernels do not model: NebulaStream's runtime calls (buffer management, slice stores, emitting to the next
pipeline), its own hash map implementation, and the window trigger. A sliding-window query is modelled as its
per-slice build (1 s slices) plus a pass over the slices. Window state lives in open-addressing tables that the kernel
resets on every run, so every run produces the same checksum. Checksums are uint64, because MLIR marks signed
`int32`/`int64` arithmetic `nsw`, so a wrapping signed checksum would be undefined behaviour.

## Reproducing

```bash
# Build (Clang 21, Release). MLIR is downloaded on the first configure.
cmake -S . -B cmake-build-explorer -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_BACKEND_EXPLORER=ON \
      -DCMAKE_CXX_COMPILER=clang++-21 -DCMAKE_C_COMPILER=clang-21
cmake --build cmake-build-explorer --target nautilus-backend-explorer

RUNNER=cmake-build-explorer/tools/backend-explorer/runner/nautilus-backend-explorer
KERNELS="--kernel nesNexmarkQ1Map --kernel nesNexmarkQ2Filter --kernel nesNexmarkQ8Join \
         --kernel nesYsbFilterGroupSum --kernel nesLrbSlidingAvg --kernel nesClusterSlidingSum"

# Smoke test: every configuration must report ok, with the same checksum per kernel.
tools/backend-explorer/explore.py run --quick $KERNELS --runner $RUNNER --out smoke.json

# Full run (resumable: re-run the same command to continue). Keep the machine otherwise idle.
tools/backend-explorer/explore.py run --runner $RUNNER $KERNELS \
    --sweep backends --sweep backend-flags --sweep ir-passes --sweep asmjit-passes --sweep mlir-levels \
    --process-reps 3 --out results-<machine>-nes.json
# Add --sweep llvm-ablation for the per-pass LLVM study (long).

# Report, optionally against other results from the same machine and commit.
tools/backend-explorer/explore.py report nes=results-<machine>-nes.json --out report-<machine>-nes.html
```

Compare results only from the same machine and commit, and keep `--process-reps` at 3 or more for final numbers.
