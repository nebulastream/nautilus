# WebAssembly plugin

The plugin `plugins/wasm` builds Nautilus for WebAssembly, as a package for the browser and Node with a JavaScript API, and
as a library for C and C++. It runs the interpreter of the `tbc` backend: the other backends and `tbc.mode=jit` generate
native code, which a WebAssembly program cannot do.

```js
import {Engine} from 'nautilus-wasm';

const engine = await Engine.create();
const sumAbove = engine.compile(['ptr', 'i32', 'i32'], 'i64', (f, values, count, limit) => {
	const sum = f.variable('i64', 0);
	f.for(0, count, i => {
		const value = values.load('i32', i);
		f.if(value.gt(limit), () => sum.set(sum.add(value.cast('i64'))));
	});
	return sum;
});

sumAbove(Int32Array.of(1, 5, 9), 3, 4); // 14n
```

The callback runs once, when the function is compiled. It computes nothing: every method of a value adds an operation to
the function. What is JavaScript, such as a `for` over an array of filters, happens at that time and is not in the
compiled function.

## Building

It needs an activated [Emscripten SDK](https://emscripten.org/docs/getting_started/downloads.html):

```bash
source <emsdk>/emsdk_env.sh
cmake --preset wasm
cmake --build --preset wasm --target nautilus-wasm
npm install ./build/wasm/plugins/wasm/package    # in the project that uses it
```

The package is not on npm. It has no dependencies, works without a bundler, and includes types for TypeScript.
`ENABLE_WASM_PLUGIN` is on in a build with Emscripten, which needs it, and not available in any other.

## Types and values

| Type | In JavaScript |
|---|---|
| `i8`, `i16`, `i32`, `u8`, `u16`, `u32`, `f32`, `f64` | number |
| `i64`, `u64` | bigint; an argument can also be a safe integer |
| `bool` | boolean |
| `ptr` | an argument is a typed array, a buffer, an address or `null`; a result is the address, a number |
| `any` | any value: a string, an object, a function |
| `void` | the result of a function that returns nothing |

Arguments are checked, never converted: `1.5` for an `i32` is a `TypeError`, and a number that does not fit a
`RangeError`.

JavaScript cannot overload operators, so values have methods:

| Operation | Methods |
|---|---|
| Arithmetic | `add`, `sub`, `mul`, `div`, `rem`, `neg` |
| Bits, and logic of `bool` | `and`, `or`, `xor`, `not`, `shl`, `shr` |
| Comparisons | `eq`, `ne`, `lt`, `le`, `gt`, `ge` |
| Others | `cast(type)`, `condition.select(a, b)` |

The right side can be a constant, which takes the type of the left one. Both sides have the same type; `cast` converts.
`a + b` or `a < b` on values throws. `if (value)` and `value && other` cannot be recognized: they would run once, while
the function is built, so use `f.if` and `and`.

`f.const(type, value)` is a constant with a type of its own. State that changes in a branch or a loop is in a variable:
`f.variable(type, initial)`, with `set(value)`. A variable is used like a value; `get()` keeps what it holds now.

## Control flow

| JavaScript | In a function |
|---|---|
| `if (c) { … } else { … }` | `f.if(c, () => { … }, () => { … })` |
| `while (c) { … }` | `f.while(() => c, () => { … })` |
| `for (let i = a; i < b; i += s) { … }` | `f.for(a, b, i => { … }, s)`; the step is 1 if it is left out |
| `break`, `continue` | `f.break()`, `f.continue()` |
| `return x` | `f.return(x)` anywhere, or what the callback returns |

A value that was made in a branch or a loop cannot be used outside of it; use a variable from outside.

## Memory

A compiled function takes a typed array for a `ptr` and works on it in place. It is copied into the memory of the engine
for the call, and back afterwards. What a JavaScript function writes to the array during the call is overwritten by that.

A buffer is in that memory and is not copied. Use one for data that is large or used by many calls:
`engine.buffer(typedArray)` starts as a copy of an array, `engine.buffer(Int32Array, 100)` with zeros. JavaScript reads and
writes `buffer.array`. Take it again after anything that allocates, since memory that grows detaches the arrays on it.

In a function, `pointer.load(type, index)` and `pointer.store(type, value, index)` access elements,
`pointer.offset(bytes)` moves an address, and `f.alloca(bytes)` gives memory of the function. Nothing checks these
accesses: one out of bounds can overwrite the memory of the engine.

### Records

A `struct` describes records, with the layout of a struct in C. They are objects on both sides:

```js
import {struct} from 'nautilus-wasm';

const Row = struct({key: 'i32', price: 'f64'});
const rows = engine.buffer(Row, [{key: 1, price: 2.5}, {key: 2, price: 4}]);

const raise = engine.compile(['ptr', 'i32', 'i32'], 'void', (f, rows, count, wanted) => {
	f.for(0, count, i => {
		const {key, price} = rows.load(Row, i);
		f.if(key.eq(wanted), () => rows.store(Row.fields.price, price.mul(2), i));
	});
});
raise(rows, rows.length, 2);
rows.get(1); // {key: 2, price: 8}
```

`load(Row, i)` loads all fields; `load(Row.fields.price, i)` only one, which is faster if the record has many. Both
have a `store`. In JavaScript, `rows.get(i)` and `rows.set(i, record)` copy a record, and a buffer of records can be
iterated.

## Values of JavaScript

Compiled code can have any value of JavaScript, as an `any`. It can keep it in a variable, compare it with `eq` and `ne`,
and pass it on; everything else is done by JavaScript:

```js
const oldest = engine.compile(['any', 'i32'], 'any', (f, people, count) => {
	const best = f.variable('any', undefined);
	const age = f.variable('i32', -1);
	f.for(0, count, i => {
		const person = people.getProperty(i, 'any');
		const years = person.getProperty('age', 'i32');
		f.if(years.gt(age), () => {
			best.set(person);
			age.set(years);
		});
	});
	return best;
});
oldest([{name: 'Ann', age: 40}, {name: 'Bob', age: 20}], 2); // {name: 'Ann', age: 40}
```

- `object.getProperty(key, type)`, `object.setProperty(key, type, value)` and
  `object.callMethod(name, params, result, ...args)` are calls of JavaScript like [`f.invoke`](#calls).
- `eq` compares as `Object.is` does for objects and strings: two objects are equal if they are the same one, two strings if
  they have the same text.
- A value that a call gets is kept until the outermost call of compiled code returns, also in a long loop. A constant is
  kept as long as its function.

Each of these calls takes about 0.5 µs. For many rows, a buffer of records or a typed array per column is about 100 times
faster.

## Calls

`f.invoke(callee, params, result, ...args)` calls a JavaScript function when the compiled code runs. If it throws, the
compiled function stops, and its caller gets the same exception:

```js
const check = engine.compile(['i32'], 'void', (f, x) => {
	f.invoke(value => { if (value < 0) throw new Error(`negative: ${value}`); }, ['i32'], 'void', x);
});
check(-1); // Error: negative: -1
```

The function can be a built-in like `Math.hypot`, a closure, or another compiled function. A method needs its object:
`x => object.method(x)`. Compiled code cannot wait: an `async` function returns a promise, which is an `any`, and what it
does later is not part of the call.

Functions that call each other are compiled together. `declare` names one that is defined later:

```js
const {functions} = engine.compileModule(m => {
	const odd = m.declare('odd', ['u32'], 'bool', {exported: false});
	const even = m.function('even', ['u32'], 'bool', (f, n) => {
		f.if(n.eq(0), () => f.return(true));
		return f.call(odd, n.sub(1));
	});
	odd.define((f, n) => {
		f.if(n.eq(0), () => f.return(false));
		return f.call(even, n.sub(1));
	});
});
functions.even(10); // true
```

## Errors, lifetime and options

- What Nautilus reports is a `NautilusError`, whose `code` is that of the [C API](c-api.md) without the prefix, such as
  `'TYPE_MISMATCH'`, or `'EXCEPTION'` for an integer division by zero. A mistake in a function throws where it is made.
- An engine owns the functions and buffers it made. `engine.dispose()` frees all of them, `dispose()` on one of them only
  this one, and `using` does it at the end of a block. Nothing is freed by the garbage collector.
- `Engine.create({'dump.all': true})` takes the [options](options.md). `compiled.ir` is the recorded function as text.

## The C API from JavaScript

`nautilus-wasm/raw` exports the whole C API, for what the JavaScript API does not have, such as images. It has the
conventions of WebAssembly: pointers and 64-bit integers are BigInts (`_malloc` and `_free` use numbers), a struct
argument is the address of the struct, and a struct result is written to an address that is the first argument.
`plugins/wasm/js/index.mjs` shows how to call it.

## From C and C++

A program that Emscripten compiles links the library `nautilus::nautilus`, as it does elsewhere, and is compiled with
`-m64`. It uses the C API as on other platforms.

## What is different from other platforms

- **64-bit memory.** Nautilus needs a WebAssembly engine with 64-bit memories (Memory64), which Node 24 has and Node 22
  has not.
- **A JavaScript host.** Native functions and `nautilus_executable_function_pointer` go through JavaScript, so a browser
  or Node can run Nautilus, but not a standalone runtime. Such a call takes about 0.1 µs, and one through the JavaScript
  API, in either direction, about 0.25 µs: give a function many rows rather than one.
- **Exact signatures.** A native function must have the signature it is declared with, and a function pointer must be
  cast to the signature of its function. Otherwise the call ends the program with a `TypeError` or a `RuntimeError`,
  also where other platforms tolerate the difference.
- **No threads.** The library is built without them, so nothing is promoted in the background.
- **No tracing.** C++ functions with `val<T>` cannot be traced, because a program cannot read its call stack;
  registering one throws an exception that says so.
- **No other plugins.** They are off in the preset and not tested in WebAssembly.
