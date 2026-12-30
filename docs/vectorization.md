# Loop Vectorization

A loop that reads columns row by row can be compiled to vector instructions: 8 or 16 rows at a time with AVX-512, 4 or
8 with AVX2, 2 or 4 with NEON. The pass is part of the [SIMD plugin](simd.md). Link `nautilus-simd`, include its header
so that the plugin registers itself, write the scalar loop as before and turn on one option:

```cpp
#include <nautilus/simd/plugin.hpp>

engine::Options options;
options.setOption("simd.vectorize", true);
auto engine = engine::NautilusEngine(options);

auto select = engine.registerFunction(+[](val<int32_t*> in, val<int32_t*> out, val<int64_t> n, val<int32_t> limit) {
	val<int64_t> kept = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<int32_t> x = *(in + i);
		if (x < limit) {
			*(out + kept) = x;
			kept = kept + 1;
		}
	}
	return kept;
});
```

The compiled function has two loops: one over vectors of rows, and after it your loop, which does the last rows. When a
range of memory that the loop writes overlaps another one that it uses in a way that matters, your loop does all rows.
The results are bit by bit those of the scalar loop. In particular floats are added in the order of the rows.

The other half of the plugin is [`val<vec<T>>`](simd.md), with which you write vector code yourself. The pass writes the
same operations. In a program without the plugin the option does nothing.

## What is vectorized

Innermost loops that count rows in steps of one, with a body made of:

- **columns**: loads and stores at `base + row * size`, also through pointers that advance with the rows;
- **arithmetic, compares, casts and `select`** on them;
- **branches**, which become masks: a load, store or update under an `if` happens for the rows that take it only;
- **sums, counts, minimum and maximum** (the last two of integers) of the rows;
- **appends**: a store at a cursor that advances by one when a row is kept, for one or several output columns;
- **lookups**: loads from an address computed per row, such as `dictionary[code[i]]`.

It does not vectorize loops that call native functions which may do anything, leave early, contain another loop, or
read something that an earlier row has stored. It also leaves a loop alone when a row follows a pointer that it loads
after a store, and when a row writes to its group more than once (sums of integers may).

A loop that writes `a[i + 1]` and reads `a[i]` is not vectorized either: each row needs what the one before it has
written. This is found while compiling if the distance between two columns is a constant, and otherwise ahead of the
loop when it runs. Reading ahead of what is written (`a[i] = a[i + 1]`) is fine, and so is a distance of a step or more.

A call of a function that promises to touch no memory, to return and to throw nothing is made lane by lane, also for
rows that skip the call. Do not make this promise for a function that aborts or traps for some arguments, such as a
division that only an `if` around the call keeps from dividing by zero.

Put the hints of the [specialization plugin](specialization.md) ahead of the loop: a `nautilus_assume` inside it is a
call for every row, and the loop stays as it is.

Some loops are recognised but left alone, because vectors do not make them faster:

- loops that only add floats;
- with the `mlir` backend, loops over columns that LLVM vectorizes itself: those without a filter, append or lookup, and
  filtered sums in which all values have the same width;
- with the `wasm` backend, loops with a lookup: WebAssembly has no instruction for one, and such loops had 0.3 to 0.8
  times the speed of the scalar loop;
- on **ARM CPUs with NEON**, loops with an append, a lookup, a sum of floats, or a load or store under a filter. NEON has
  no instructions for them, so a step would go through its 2 or 4 rows one by one. Measured on the ARM machines of the
  CI, such loops had 0.3 to 2 times the speed of the scalar loop, and mostly less than 1. What is left are filtered
  counts, sums, minimum and maximum of integer columns that are read for every row, and arithmetic on columns. With
  `asmjit` a count of the kept rows is 4.9 times as fast there, a sum of the column that is filtered 3 times, and a
  product of two columns 1.2 times.

## When it pays off

The scalar loop is slow when the CPU cannot predict which rows a filter keeps, and that is where vectors help most. With
32768 rows and AVX-512, the `asmjit` backend runs these loops this many times as fast as without the pass (the program
`nautilus-simd-speed`, built with the tests, prints the table for the CPU it runs on):

| Rows kept | 0% | 1% | 10% | 50% | 90% | 99% | 100% |
|---|---|---|---|---|---|---|---|
| append the kept rows | 1.6 | 2.2 | 6.7 | 18 | 4.9 | 2.0 | 1.5 |
| append a product of two columns | 3.9 | 4.1 | 3.9 | 12 | 3.8 | 1.9 | 2.1 |
| sum of integers | 1.8 | 3.0 | 7.5 | 22 | 6.2 | 2.7 | 2.7 |
| sum of doubles | 2.0 | 1.5 | 1.7 | 6.1 | 1.8 | 1.0 | 1.0 |
| sum of doubles behind five compares on three columns | 1.4 | 1.3 | 2.1 | 5.0 | 2.8 | 2.2 | 2.0 |
| count of the kept rows | 4.7 | 4.7 | 4.7 | 4.7 | 4.8 | 4.8 | 4.7 |
| sum of the column that is filtered | 7.9 | 8.8 | 9.4 | 8.5 | 8.4 | 8.3 | 7.7 |
| product of two columns, no filter | 1.7 | 1.8 | 1.9 | 1.7 | 1.6 | 1.8 | 1.8 |

- When **no row of a step passes the filters**, the rest of the step is skipped if it is expensive: lookups, sums of
  floats, a few columns. The note of the pass then says `skips steps without a row`. A cheap rest is not worth the
  branch, which the CPU mispredicts when about one row in ten passes. If you know how many rows a filter keeps, say it
  with `setIsTrueProbability` on its condition, and the pass decides with that number.
- **Sums of floats** gain less than sums of integers, because the values are added one after the other, in the order of
  the rows. Over nearly all rows such a sum is as fast as without vectors. With `mlir` it can be slower when about one
  row in ten passes (0.65 times the speed of LLVM's scalar loop for the sum of doubles above).
- A call with **fewer rows than one step** runs the scalar loop, and costs about a nanosecond more than without the pass.

## Which backends

| Backend | Vectors |
|---|---|
| `mlir` | whatever the CPU has, through LLVM |
| `asmjit` | AVX-512 (F, BW, DQ, VL) or AVX2 on x86-64, NEON on AArch64 |
| `wasm` ([Nautilus as WebAssembly](wasm-engine.md)) | 128-bit SIMD, two or more vectors at a time |
| `tbc`, `cpp` | none: loops stay as they are (`simd.isa=calls` vectorizes them on `tbc`, see [options](options.md)) |

The pass runs where the other optional passes do. With `engine.backend=<x>` that is the compile you wait for, which
takes the `asmjit` backend about twice as long for a small function with a loop, or 0.05 to 0.1 ms more, and `mlir` 0.8
to 1.7 times as long. Without it the engine [compiles in tiers](engine.md#tiered-compilation-and-promotion), and you do not wait for the pass:

1. `compile()` returns the scalar code of `asmjit`, as fast as without the option;
2. the vectorized code of `asmjit` replaces it a fraction of a millisecond later;
3. the vectorized code of `mlir` replaces that when it is ready.

A function without a loop costs nothing extra. `ir.runOptimizationPasses=true` puts the pass into the first compile.

## Finding out what happened

The statistics of a compiled function say for every innermost loop what was done, or why not:

<!-- example: given engine::CompiledFunction<int64_t(int32_t*, int32_t*, int64_t, int32_t)>& select -->

```cpp
const auto statistics = select.getStatistics();
if (const auto* decisions = statistics->find("irPasses.simd.vectorize.decisions")) {
	std::cout << std::get<std::string>(*decisions);
}
// vectorize: @execute loop ^b1: vectorized, 16 rows per step, filter, append, 1 overlap checks
```

`NAUTILUS_OPTIONS="simd.vectorize=true"` turns the pass on for a program without a change to it.

## Promises that make it faster

- **`simd.vectorize.noOverlap`**: no memory that a loop writes overlaps other memory the same loop uses. The ranges of
  columns are compared once ahead of a loop, which costs next to nothing. The addresses of a lookup are known only in the
  loop, so without the promise each one is compared with what the loop writes, and a loop of lookups without a filter
  or append is not vectorized at all. If you know that the output columns are memory of their own, set this option.
  If it is not true, results are wrong. `LoopAttributes {.noOverlap = true}` promises the same for one loop
  ([below](#deciding-for-one-loop)).
- **`simd.vectorize.groupUpdates`** (experimental, needs `noOverlap`, as an option or for the loop): also vectorizes loops that update memory at
  computed addresses, such as `groups[key[i]].sum += value[i]`.

## Deciding for one loop

The options speak for every loop of a module. A loop can speak for itself with the `LoopAttributes` of
[`nautilus/control_flow.hpp`](control-flow.md#explicit-control-flow). One written with `For` or `While` takes them as
its last argument:

<!-- example: given val<int32_t*> key, val<int64_t*> table, val<int64_t*> out, val<int64_t> n -->
```cpp
#include <nautilus/control_flow.hpp>

// vectorized also without simd.vectorize, and without checks that `out` overlaps `key` or `table`
For(val<int64_t>(0), n, [&](val<int64_t> i) { *(out + i) = *(table + *(key + i)); },
    LoopAttributes {.vectorize = LoopAttributes::Vectorize::Enable, .noOverlap = true});
```

| Attribute | With `simd.vectorize` | Without |
|---|---|---|
| none | the loop is a candidate | the loop stays as it is |
| `vectorize = Vectorize::Enable` | the loop is a candidate | the loop is a candidate, and the only kind there is |
| `vectorize = Vectorize::Disable` | the loop stays as it is; the decisions say `its author keeps it scalar` | the loop stays as it is |
| `noOverlap = true` | `simd.vectorize.noOverlap` for this loop | the same, if the loop also asks for vector code |

With the `mlir` backend LLVM gets the wish too, for the loops that the pass leaves to it: `Vectorize::Enable` makes it
vectorize a loop that it would not have thought worth it, `Vectorize::Disable` keeps it from vectorizing the loop, and
`unroll` says how many copies of the body a step has ([Control Flow](control-flow.md#explicit-control-flow)).

A candidate is vectorized under the rules above, and the decisions give the reason where it is not: asking does not make
a loop vectorizable. The plugin must be linked and included, and only innermost loops are candidates. In C the
attributes are set with `nautilus_set_loop_attributes` ([c-api.md](c-api.md#control-flow)).

A native `for` or `while` says the same from its body, with `annotateLoop` first in it:

<!-- example: given val<int32_t*> key, val<int64_t*> table, val<int64_t*> out, val<int64_t> n -->
```cpp
for (val<int64_t> i = 0; i < n; i = i + 1) {
    annotateLoop({.vectorize = LoopAttributes::Vectorize::Enable, .noOverlap = true});
    *(out + i) = *(table + *(key + i));
}
```

All options are in [options.md](options.md).
