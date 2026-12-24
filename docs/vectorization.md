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
range of memory that the loop writes overlaps another one that it uses, your loop does all rows. The results are bit by
bit those of the scalar loop. In particular floats are added in the order of the rows.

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

A call of a function that promises to touch no memory, to return and to throw nothing is made lane by lane, also for
rows that skip the call. Do not make this promise for a function that aborts or traps for some arguments, such as a
division that only an `if` around the call keeps from dividing by zero.

Put the hints of the [specialization plugin](specialization.md) ahead of the loop: a `nautilus_assume` inside it is a
call for every row, and the loop stays as it is.

Some loops are recognised but left alone, because vectors do not make them faster: loops that only add floats, and with
the `mlir` backend loops over columns without a filter, append or lookup, which LLVM vectorizes itself.

## When it pays off

The scalar loop is slow when the CPU cannot predict which rows a filter keeps, and that is where vectors help most. With
32768 rows and AVX-512, the `asmjit` backend runs these loops this many times as fast as without the pass:

| Rows kept | 0% | 1% | 50% | 99% | 100% |
|---|---|---|---|---|---|
| append the kept rows | 1.6 | 2.0 | 17 | 1.9 | 1.4 |
| sum of integers | 1.2 | 1.9 | 15 | 1.7 | 1.3 |
| sum of doubles | 0.9 | 1.3 | 6.7 | 0.95 | 1.0 |
| sum of doubles behind five compares on three columns | 0.5 | 0.75 | 5.4 | 1.6 | 1.8 |

- A loop whose **first filter keeps almost nothing** can be slower with vectors. The scalar loop reads one column and
  skips the rest, the vector loop evaluates all filters.
- **Sums of floats** gain less than sums of integers, because the values are added one after the other. Loops with such
  a sum use vectors of 32 bytes at most.
- A call with **fewer rows than one step** runs the scalar loop, and costs about a nanosecond more than without the pass.

## Which backends

| Backend | Vectors |
|---|---|
| `mlir` | whatever the CPU has, through LLVM |
| `asmjit` | AVX-512 (F, BW, DQ, VL) or AVX2 on x86-64, NEON on AArch64 |
| `tbc`, `cpp` | none: loops stay as they are |

The pass runs where the other optional passes do. The first, quick compile of a module that is
[promoted later](engine.md) skips it, unless `ir.runOptimizationPasses` is set to `true`.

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
  If it is not true, results are wrong.
- **`simd.vectorize.groupUpdates`** (experimental, needs `noOverlap`): also vectorizes loops that update memory at
  computed addresses, such as `groups[key[i]].sum += value[i]`.

All options are in [options.md](options.md).
