# Nautilus at the LLVM Meetup Berlin (20 min)

Figures and diagrams for the talk deck.

- `img/fig_*.png`: benchmark figures, built by `make_figures.py` from the CI
  benchmark data (`dev/bench/data.js` on the `pages` branch, run of commit
  6b2bb6d, GitHub Actions ubuntu-24.04, Clang 21, Release). `img/summary.json`
  holds the derived numbers quoted in the slides.
- `img/diag_*.png`: explanatory diagrams, drawn in `diagrams.html` and rendered
  by `render_diagrams.js` (Playwright).
- `img/shot_*.jpg`: screenshots of the playground at https://nautilus.grulich.me.

Regenerate:

```sh
git fetch origin pages --depth=1 && git show FETCH_HEAD:dev/bench/data.js > /tmp/data.js
python3 make_figures.py /tmp/data.js img
node render_diagrams.js
```
