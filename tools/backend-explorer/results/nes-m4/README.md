# NebulaStream (`nes`) workload on an Apple M4

These are two runs of the backend explorer on the six `nes` kernels (see `../../docs/nes-workload.md`). Both use the same machine,
commit (`76ede1d`) and build. Configuration: Apple M4 (4P + 6E cores), 16 GB, macOS 27.0.1, Homebrew clang 21.1.8,
Release, `--process-reps 3`, unpinned.

| Run | Measured (UTC) | Summary | Report | Results | Drift-corrected analysis |
|---|---|---|---|---|---|
| 1 | 2026-12-07 07:58–08:34 | `summary-m4-nes.md` | `report-m4-nes.html` | `results-m4-nes.json` | `analysis-m4-nes.txt` |
| 2 | 2026-12-07 13:29–14:05 | `summary-m4-run2-nes.md` | `report-m4-run2-nes.html` | `results-m4-run2-nes.json` | `analysis-m4-run2-nes.txt` |

- **Sweeps:** both runs cover `backends`, `backend-flags`, `ir-passes`, `asmjit-passes` and `mlir-levels`, which is 132 configs × 6 kernels. All results are `ok` and return the expected checksums. `--sweep llvm-ablation` is not included.
- **Agreement:** the two runs agree within about 1% per configuration.
- **Logs:** `*.out.txt` are the explorer's console logs.
- **Smoke runs:** `smoke-m4.json` (run 1) and `smoke-m4-run2.json` (run 2) are the `--quick` runs that came first. Each has 365 configs × 6 kernels, all `ok` with the expected checksums.
- **Partial ablation:** `results-m4-run2-nes-ablation-partial.json` is a snapshot of run 2's results file while `--sweep llvm-ablation` was still running. It holds the 132 configs above plus the first 66 of the 228 ablation configs, all `ok` with the expected checksums. It is incomplete, so don't read the LLVM pass ablation section of a report built from it as final.

`analyze-nes.py` computes the drift-corrected numbers in the summaries. It divides each result by the reference's slowdown at the time it was measured, using `explore.drift_factors`. It also checks the checksums and finds the cheapest configuration by compile + N × run:

```bash
python3 tools/backend-explorer/results/nes-m4/analyze-nes.py tools/backend-explorer/results/nes-m4/results-m4-run2-nes.json
```

Compare these numbers only with results from the same machine and commit.
