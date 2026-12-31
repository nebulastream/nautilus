# WebAssembly engine

`plugins/wasm/engine` builds Nautilus itself for WebAssembly, as a package for the browser and Node with a JavaScript API,
and as a library for C and C++. It compiles functions to WebAssembly while the program runs. If you compile them ahead of
time on another machine, you need only the small library that [calls WebAssembly modules](wasm.md).

```js
import {Engine} from 'nautilus-engine';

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
cmake --build --preset wasm --target nautilus-engine
npm install ./build/wasm/plugins/wasm/engine/package    # in the project that uses it
```

The package is not on npm. It has no dependencies, works without a bundler, and includes types for TypeScript. A browser
loads about 0.5 MB of it, compressed: the module contains the functions of the C API that the JavaScript library calls.

## What a function becomes

The backend `wasm` makes a WebAssembly module of the functions that are compiled together, with the lowering of the
[WebAssembly plugin](wasm.md). The module works on the memory, the stack and the function table of the engine, so compiled
functions, functions of the engine and those of other compiled modules call each other directly.

JavaScript calls a compiled function directly too, unless it may throw: one that calls a function of JavaScript, or divides
by an integer that is not a constant. Such a call goes through the engine, which costs a few hundred nanoseconds more.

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
import {struct} from 'nautilus-engine';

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

Compiled code can have any value of JavaScript, as an `any`: in a variable, as an argument, and compared with `eq` and
`ne`. `f.object(value)` gives it the syntax of JavaScript for properties and methods:

```js
const oldest = engine.compile(['any', 'i32'], 'any', (f, list, count) => {
	const people = f.object(list);
	const best = f.variable('any', undefined);
	const age = f.variable('i32', -1);
	f.for(0, count, i => {
		const person = people.at(i);
		f.if(age.lt(person.age), () => {
			best.set(person);
			age.set(person.age);
			person.name = person.name.toUpperCase();
		});
	});
	return best;
});
oldest([{name: 'Ann', age: 40}, {name: 'Bob', age: 20}], 2); // {name: 'ANN', age: 40}
```

What `person.age` or a method gives has the type that it is used as: here `i32`, since `age` is one. It has to be a value
of that type, or the function throws a `TypeError` when it runs. Where nothing says the type, such as on the left of an
operation, `f.as` does: `f.as('i32', person.age).add(1)`.

Reads, writes and calls happen in the order in which they are written, as in JavaScript. Some syntax would run once, while
the function is built:

| Instead of | |
|---|---|
| `list[i]`, with an index of the function | `list.at(i)`; `list[0]` works |
| `person.age + 1`, `person.age < 30` | `f.as('i32', person.age).add(1)`, `….lt(30)` |
| `if (person.active)`, `person.active && …` | `f.if(person.active, …)`. This cannot be recognized, the others throw |
| `for (const person of people)` | `f.for(0, count, i => …)` |
| `key in object`, `delete object.key`, `{...object}` | `f.invoke(object => …, ['any'], …, object)` |

- `value.getProperty(key, type)`, `value.setProperty(key, type, value)` and `value.callMethod(name, params, result, ...args)`
  do the same on an `any` with the types stated, which TypeScript checks. `f.object` is an `any` of TypeScript.
- `cast` takes a value out of an `any`, and puts one in: `x.cast('i32')`, `n.cast('any')`.
- `eq` compares as `Object.is` does for objects and strings: two objects are equal if they are the same one, two strings if
  they have the same text.
- A value that a call gets is kept until the outermost call of compiled code returns, also in a long loop. A constant is
  kept as long as its function.

Every property and every method is a call of JavaScript, and takes about 0.5 µs. One `f.invoke` that does several steps
saves the others. For many rows, a buffer of records or a typed array per column is about 100 times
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
- `Engine.create({'dump.all': true})` takes the [options](options.md), and so does the last argument of `compile()` and
  `compileModule()`, for what they compile. Dumps go to the console: there are no files. `compiled.ir` is the recorded
  function as text.
- Loops over the rows of buffers are [vectorized](vectorization.md): unlike elsewhere, `simd.vectorize` is on. That
  doubles the time to compile a small function with a loop. For one that has few rows or runs once, turn it off:
  `engine.compile(params, result, build, {'simd.vectorize': false})`.
- A loop with a call is not vectorized. So in a module with `{exported: false}` functions, small functions are inlined
  (`ir.inline`), unless `ir.inline` or `simd.vectorize` is `false`.

## From C and C++

A program that Emscripten compiles links the library `nautilus::nautilus`, as it does elsewhere, and is compiled with
`-m64`. It also links the target `nautilus-wasm-backend` of this repository, which registers the backend, and uses the C
API as on other platforms. The option `simd.vectorize` is off there, as in every C and C++ program. With
`ENABLE_SIMD_PLUGIN=OFF` the library has neither the vectorizer nor vector types, and is about 200 KB smaller.

## Performance

An engine starts a WebAssembly function with a quick compiler, and replaces it with optimized code once it has run for a
while. A call that is running keeps the code it started with, so the backend shapes the code for this:

- A **long loop** becomes a function of its own, which the rest calls again and again, each time for up to twice as many
  iterations, starting with 1,024. So the optimized code takes over during the first call of a function, instead of never.
- A **small `if`** without side effects becomes `select`, which the CPU does not have to predict. With conditions that are
  nearly always true, or nearly always false, a branch would be slightly faster.
- A **loop over rows** computes several rows at once with 128-bit vectors.

Nanoseconds per row for a million rows, by the rows that a filter keeps, in Node.js 24 on an Intel Xeon with 2.8 GHz:

| | scalar, 1 % / 50 % / 99 % | vectorized, 1 % / 50 % / 99 % |
|---|---|---|
| count of the kept rows | 0.9 / 0.9 / 0.9 | 0.2 / 0.2 / 0.2 |
| append the kept rows | 1.4 / 1.4 / 1.5 | 0.3 / 0.6 / 0.6 |
| smallest value | 0.7 / 0.7 / 0.7 | 0.2 / 0.2 / 0.2 |
| sum and count of integers | 1.9 / 1.7 / 1.7 | 0.4 / 0.4 / 0.4 |
| sum of doubles | 1.8 / 1.7 / 1.6 | 0.5 / 1.7 / 1.6 |

With columns that do not fit into the cache of the CPU, the memory limits the gain.

## What is different from other platforms

- **At most 4 GB of memory.** The package has a 32-bit memory, because engines access it faster than a 64-bit one:
  they check the address of each access to a 64-bit memory. Pointers still have 64 bits, and the package runs on Node 22.
  A C or C++ program chooses when it is linked: `-sMEMORY64=2` gives it a 32-bit memory too. Without the option it has a
  64-bit one, and needs an engine with Memory64, such as Node 24.
- **A JavaScript host.** Only JavaScript can add code to a running WebAssembly program, so a browser or Node can run
  Nautilus, but not a standalone runtime. A call through the JavaScript API, in either direction, takes about 0.15 to
  0.5 µs, most of it for the conversion of the arguments: give a function many rows rather than one.
- **Exact signatures.** A native function must have the signature it is declared with, else the function that calls it
  does not compile. A function pointer must be cast to the signature of its function, else the call ends the program with
  a `RuntimeError`. Other platforms tolerate some differences.
- **No threads.** The library is built without them, so nothing is promoted in the background.
- **No tracing.** C++ functions with `val<T>` cannot be traced, because a program cannot read its call stack;
  registering one throws an exception that says so.
- **No other plugins.** They are off in the preset and not tested in WebAssembly.
