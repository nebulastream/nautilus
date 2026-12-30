# A query in the browser

`query.cpp` traces a filter and an aggregation over columns with Nautilus and writes `query.wasm`. The
[JavaScript library](../js/) of the plugin calls it, in Node.js (`query.mjs`) and in a web page (`index.html`).

```bash
cmake --preset dev
cmake --build build/dev --target nautilus-wasm-example
cd build/dev/plugins/wasm/example

node query.mjs                          # in Node.js
python3 -m http.server 8000             # in a browser: http://localhost:8000
```

| File | |
|---|---|
| `query.cpp` | the query, and how it becomes a WebAssembly module |
| `query.mjs` | arrays as arguments, columns that stay in the memory of the module, a function that the query calls |
| `index.html` | the same query on two million rows, each time a slider moves |
| `sales.js` | the data, and the same loop in JavaScript to compare with |

[docs/wasm.md](../../../docs/wasm.md) describes the plugin and the library.
