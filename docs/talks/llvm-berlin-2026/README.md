# Nautilus at the LLVM Meetup Berlin (20 min)

Figures and diagrams for the talk deck.

- `img/fig_*.png`: benchmark figures, built by `make_figures.py` from the CI
  benchmark data (`dev/bench/data.js` on the `pages` branch, run of commit
  6b2bb6d, GitHub Actions ubuntu-24.04, Clang 21, Release). `img/summary.json`
  holds the derived numbers quoted in the slides.
- `img/diag_*.png`: explanatory diagrams, drawn in `diagrams.html` and rendered
  by `render_diagrams.js` (Playwright).
- `img/fig_mlir_breakdown.png`: where the MLIR backend's compile time goes, built
  by `make_mlir_figures.py` from `data/mlir-backend.json`. Those timings, the
  IR/MLIR dumps and the gdb session on the MLIR slides come from
  `data/mlir-demo/MlirDemo.cpp` (the `conditionalSum` kernel), built against
  main @ 6b2bb6d and run in one 4-core container (Clang 21, Release).
- `img/shot_*.jpg`: screenshots of the playground at https://nautilus.grulich.me.

Regenerate:

```sh
git fetch origin pages --depth=1 && git show FETCH_HEAD:dev/bench/data.js > /tmp/data.js
python3 make_figures.py /tmp/data.js img
python3 make_mlir_figures.py data/mlir-backend.json img
node render_diagrams.js            # or name sections, e.g. diag_mlir_gdb
```
