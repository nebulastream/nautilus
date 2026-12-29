# nautilus-wasm

Calls the WebAssembly modules of `nautilus::wasm` from JavaScript, in browsers and in Node.js. No dependencies, no build
step: copy the directory, or install it with `npm install <path>`.

```js
import { instantiate } from 'nautilus-wasm';

const query = await instantiate(fetch('query.wasm'), {
	functions: { hash: (x) => x * 31n }, // the native functions that the traced code calls
});
const sum = query.functions.total(BigInt64Array.of(1n, 2n, 3n), 3); // 6n
```

The guide is [docs/wasm.md](../../../docs/wasm.md), "From JavaScript"; `index.d.ts` has the types and a description of
each function, and [`../example`](../example/) a program and a web page.

| File | |
|---|---|
| `index.js` | `instantiate`, and the conversion of arguments and results |
| `memory.js` | `Memory` and `Block`: the allocator, typed views, strings |
| `intrinsics.js` | the fallbacks of the intrinsics that the traced code calls |
