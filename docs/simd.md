# SIMD Vectors

<!-- examples: given val<const float*> ptr, val<const float*> base_ptr, val<const int32_t*> index_ptr, val<const float*> a, val<const float*> b, val<const float*> other, val<float*> out_ptr, val<float*> out, val<vec<float>> v, val<vec<float>> va, val<vec<float>> vb, val<vec<float>> vc -->

## Overview

Nautilus provides SIMD (Single Instruction, Multiple Data) support through the `val<vec<T>>` type. This is a specialization of `val<T>` that operates on fixed-width vectors of arithmetic values, allowing multiple elements to be processed in parallel with a single operation.

The SIMD plugin automatically selects the optimal vector width for the current hardware at **runtime** using CPU feature detection (SSE, AVX2, AVX-512, or ARM NEON). Since Nautilus is a JIT compiler, this means the generated code always uses the widest SIMD registers available on the actual CPU, even if the Nautilus library itself was compiled without specific ISA flags. All vector operations integrate with the Nautilus tracing and compilation pipeline, so functions using SIMD vectors are traced, optimized, and compiled just like scalar code.

With this type you write vector code yourself. The plugin also has a pass that makes vector code out of scalar loops over columns: see [Loop Vectorization](vectorization.md). Both use the same vector operations.

```cpp
#include <nautilus/vector.hpp>

void addArrays(val<const float*> a, val<const float*> b, val<float*> c) {
    auto va = val<vec<float>>::Load(a);
    auto vb = val<vec<float>>::Load(b);
    (va + vb).Store(c);
}
```

## Vector Types

The `vec<T>` tag represents a SIMD vector of element type `T`. Wrap it in `val<>` to get a traceable vector value.

```cpp
using Floats = val<vec<float>>;      // vector of floats
using Doubles = val<vec<double>>;    // vector of doubles
using Ints = val<vec<int32_t>>;      // vector of 32-bit integers
using Longs = val<vec<int64_t>>;     // vector of 64-bit integers
using UInts = val<vec<uint32_t>>;    // vector of unsigned 32-bit integers
using ULongs = val<vec<uint64_t>>;   // vector of unsigned 64-bit integers
```

The convenience alias `Vector<T>` is equivalent to `val<vec<T>>`:

```cpp
Vector<float> v = Vector<float>::Load(ptr);  // same as val<vec<float>>
```

### Lane Count

The number of lanes per vector is determined at **runtime** based on the widest SIMD instruction set supported by the current CPU:

| Instruction Set | Register Width | `float` Lanes | `double` Lanes | 32-bit Integer Lanes | 64-bit Integer Lanes |
|-----------------|---------------|---------------|----------------|-----------------|-----------------|
| AVX-512 (F, BW, DQ and VL) | 512-bit | 16 | 8 | 16 | 8 |
| AVX / AVX2 | 256-bit | 8 | 4 | 8 | 4 |
| SSE / NEON | 128-bit | 4 | 2 | 4 | 2 |

You can query the lane count at runtime:

```cpp
size_t lanes = vec<float>::Lanes();  // e.g. 16 on AVX-512
```

The maximum possible lane count (AVX-512 width) is available as a compile-time constant, useful for sizing stack arrays:

```cpp
constexpr size_t max_lanes = vec<float>::max_lanes;  // always 16
```

## Loading and Storing

### Load

Load a vector from contiguous memory. The pointer must point to at least `vec<T>::Lanes()` elements.

```cpp
val<vec<float>> v = val<vec<float>>::Load(ptr);
```

### Store

Store a vector to contiguous memory.

```cpp
v.Store(out_ptr);
```

### Broadcast

Create a vector with all lanes set to the same scalar value.

```cpp
val<vec<float>> v = val<vec<float>>::Broadcast(val<float>(1.0f));
```

### Gather

Load elements from non-contiguous memory locations using an index array. Loads `base[indices[0]], base[indices[1]], ...` into the vector lanes.

```cpp
val<vec<float>> v = val<vec<float>>::Gather(base_ptr, index_ptr);
```

The indices are signed. On AVX2 and AVX-512 this is one gather instruction (`vpgatherdd`, `vgatherdps`, …).

### Shuffle

Pick lanes from two vectors: lane `i` of the result is lane `idx[i]` of the concatenation `(a, b)` — `a[idx[i]]` for `idx[i] < Lanes()`, else `b[idx[i] - Lanes()]`. `idx` is a host table of at least `Lanes()` entries in `[0, 2 * Lanes())`; it is read while the function is traced and becomes part of the instruction (x86 `vpermt2d`, AArch64 `tbl`), so a local array will do.

<!-- example: given val<vec<int32_t>> va, val<vec<int32_t>> vb -->

```cpp
int32_t interleave[vec<int32_t>::max_lanes];
for (size_t i = 0; i < vec<int32_t>::Lanes(); ++i) {
    interleave[i] = static_cast<int32_t>(i / 2 + (i % 2) * vec<int32_t>::Lanes());
}
val<vec<int32_t>> v = val<vec<int32_t>>::Shuffle(va, vb, interleave);
```

### Scatter

Store elements to non-contiguous memory locations. Stores lane `i` to `base[indices[i]]`, one lane after the other: of two lanes with the same index, the later one stays.

<!-- example: given val<float*> base_ptr -->

```cpp
v.Scatter(base_ptr, index_ptr);
```

### Compress-Store

Write only the lanes whose mask bit is set, packed contiguously starting at `dst`, and return the number of elements written (the popcount of the mask). Nothing behind them is written. A lane is active when any bit of its mask element is set, so the mask is typically produced by a comparison. This is the core primitive for stream compaction / filtering. It uses the compress instructions of AVX-512 (`vcompressps`, `vpcompressd`), a permutation from a table on AVX2, and a store per lane elsewhere.

<!-- example: given val<const int32_t*> data, val<int32_t> threshold, val<int32_t*> out_ptr -->

```cpp
// Keep only the elements greater than the threshold, packed contiguously.
auto v = val<vec<int32_t>>::Load(data);
auto mask = v > val<vec<int32_t>>::Broadcast(threshold);
val<int32_t> written = v.CompressStore(out_ptr, mask);
```

`CompressStorePadded` is the same, except that it may write all `Lanes()` elements from `dst`: those past the returned count are unspecified, so `dst` needs room for `Lanes()` elements. It stores the packed register as a whole, without the masked store (or, on AArch64, the store per lane) of `CompressStore`, so a loop that compacts into a buffer with that much slack is faster with it. The interpreter and `tbc` store exactly.

<!-- example: given val<const int32_t*> data, val<int32_t> n, val<int32_t> threshold, val<int32_t*> out_ptr -->

```cpp
// Compact a whole array; out_ptr has room for n + Lanes() elements.
val<int32_t> kept = 0;
for (val<int32_t> i = 0; i < n; i = i + static_cast<int32_t>(vec<int32_t>::Lanes())) {
	auto v = val<vec<int32_t>>::Load(data + i);
	kept = kept + v.CompressStorePadded(out_ptr + kept, v > val<vec<int32_t>>::Broadcast(threshold));
}
```

## Lane Access

### Extract

Extract a single scalar value from a specific lane.

<!-- example: given val<int32_t> i -->

```cpp
val<float> lane0 = v.Get(0);       // a lane known when the function is traced
val<float> lanei = v.Get(i);       // a val<int32_t>
```

### Insert

Return a new vector with one lane replaced by a scalar value.

```cpp
val<vec<float>> v2 = v.Set(0, val<float>(42.0f));
```

An index counts modulo the number of lanes. Prefer a literal: it is one or two instructions, while a `val` index goes through memory.

## Arithmetic Operations

All arithmetic operators work element-wise on vectors.

```cpp
auto va = val<vec<float>>::Load(a);
auto vb = val<vec<float>>::Load(b);

auto sum  = va + vb;   // element-wise addition
auto diff = va - vb;   // element-wise subtraction
auto prod = va * vb;   // element-wise multiplication
auto quot = va / vb;   // element-wise division
auto neg  = -va;       // element-wise negation
auto abs  = va.Abs();  // element-wise absolute value
```

Integers wrap around. A division of integers is made lane by lane, because no CPU has an instruction for it, and like the scalar one it throws `ArithmeticException` when a divisor is zero or the minimum is divided by -1.

### Compound Assignment

```cpp
auto v = val<vec<float>>::Load(ptr);
v += val<vec<float>>::Load(other);   // add in place
v -= val<vec<float>>::Load(other);   // subtract in place
v *= val<vec<float>>::Load(other);   // multiply in place
v /= val<vec<float>>::Load(other);   // divide in place
```

### Min, Max, and Fused Multiply-Add

These are available as free functions:

```cpp
auto vmin = Min(va, vb);         // element-wise minimum
auto vmax = Max(va, vb);         // element-wise maximum
auto vfma = Fma(va, vb, vc);    // element-wise a * b + c
```

`Fma` is only available for floating-point types and rounds once, on every backend. `Min(a, b)` is `b < a ? b : a` and `Max(a, b)` is `a < b ? b : a`: when a float lane is NaN or both are zero, the lane of `a` stays.

## Reductions

Reduction operations collapse all lanes into a single scalar value.

```cpp
auto v = val<vec<float>>::Load(ptr);
val<float> sum = v.ReduceAdd();   // sum of all lanes
val<float> min = v.ReduceMin();   // minimum across all lanes
val<float> max = v.ReduceMax();   // maximum across all lanes
```

The lanes are joined half by half: lane `i` with lane `i + Lanes() / 2`, until one is left. For the sum of floats, where the order matters, the result is therefore the same on every backend, but it depends on the number of lanes and is not the sum in the order of the lanes.

## Comparison Operations

Comparison operators return a mask vector where each lane is all-ones (true) or all-zeros (false).

```cpp
auto va = val<vec<float>>::Load(a);
auto vb = val<vec<float>>::Load(b);

auto eq = (va == vb);   // equal
auto ne = (va != vb);   // not equal
auto lt = (va < vb);    // less than
auto le = (va <= vb);   // less than or equal
auto gt = (va > vb);    // greater than
auto ge = (va >= vb);   // greater than or equal
```

### Blend

Use a mask vector to select elements from two vectors. Where any bit of the mask element is set, the element of the first vector is taken; otherwise that of the second. For floats these are the bits and not the value: `-0.0` counts as set.

```cpp
auto mask = va > val<vec<float>>::Broadcast(val<float>(0.0f));
auto result = Blend(mask, va, val<vec<float>>::Broadcast(val<float>(0.0f)));
result.Store(out);  // ReLU: keep positive values, zero out negative
```

## Bitwise Operations

Bitwise operators are available for all vector types.

```cpp
auto result_and = va & vb;   // bitwise AND
auto result_or  = va | vb;   // bitwise OR
auto result_xor = va ^ vb;   // bitwise XOR
```

### Shift Operations

Left and right shift operators are available for integer vector types only.

<!-- example: given val<const int32_t*> a, val<const int32_t*> b -->

```cpp
// a shift amount counts modulo the width of an element
val<vec<int32_t>> va = val<vec<int32_t>>::Load(a);
val<vec<int32_t>> vb = val<vec<int32_t>>::Load(b);

auto lshift = va << vb;   // element-wise left shift
auto rshift = va >> vb;   // element-wise right shift (arithmetic for signed lanes)
auto ushift = va.ShrLogical(vb);   // element-wise zero-filling right shift

va <<= vb;   // shift left in place
va >>= vb;   // shift right in place
```

## Complete Examples

### Dot Product

Multiply two arrays element-wise and sum the results.

```cpp
val<float> dotProduct(val<const float*> a, val<const float*> b) {
    auto va = val<vec<float>>::Load(a);
    auto vb = val<vec<float>>::Load(b);
    return (va * vb).ReduceAdd();
}
```

### SAXPY (y = alpha * x + y)

A common linear algebra operation using fused multiply-add.

```cpp
void saxpy(val<const float*> alpha, val<const float*> x, val<float*> y) {
    auto valpha = val<vec<float>>::Load(alpha);
    auto vx = val<vec<float>>::Load(x);
    auto vy = val<vec<float>>::Load(y);
    Fma(valpha, vx, vy).Store(y);
}
```

### Clamping Values to a Range

```cpp
void clamp(val<const float*> input, val<float> lo, val<float> hi, val<float*> output) {
    auto v = val<vec<float>>::Load(input);
    auto vlo = val<vec<float>>::Broadcast(lo);
    auto vhi = val<vec<float>>::Broadcast(hi);
    Max(Min(v, vhi), vlo).Store(output);
}
```

### Gather and Reduce

Load values from non-contiguous locations and compute their sum.

```cpp
val<float> gatherSum(val<const float*> base, val<const int32_t*> indices) {
    return val<vec<float>>::Gather(base, indices).ReduceAdd();
}
```

## How It Works

The plugin adds vector types and operations to the intermediate representation of Nautilus ([NIR](plans/nautilus-0.4/13-nir-spec.md)). A vector is a value of the extension type `simd.vec<T,N>`, and every operation on one is recorded as one or a few instructions (`simd.add`, `simd.select`, ...) that the optimizer merges and moves out of loops like the operations on scalars. The [loop vectorizer](vectorization.md) writes the same operations.

Each backend lowers them with what the CPU has:

| Backend | Vector operations become |
|---|---|
| `asmjit` | AVX-512, AVX2 or NEON instructions |
| `mlir` | LLVM vector operations, optimized with the rest of the function |
| `cpp` | scalar code for each lane |
| `tbc` | one call of a compiled function for all lanes, or scalar code for each lane in functions whose vectors have few lanes (2 in the interpreter, up to 4 with `tbc.mode=jit`) |
| interpreter | calls of portable C++ implementations |

A single operation that the CPU lacks, or a function with vectors wider than its registers, is expanded: to other vector operations if possible, otherwise to scalar code. On x86-64 without AVX2, `asmjit` expands everything. The portable C++ implementations define what an operation computes, and results are bit by bit the same everywhere, apart from the sign and the payload of a NaN.

The number of lanes is fixed when a function is traced, and it is that of the CPU, not of the backend. `asmjit.enableIntrinsics=false` and `mlir.enableIntrinsics=false` turn off the vector instructions of a backend, and `simd.isa` limits them ([options](options.md)). Functions cannot take or return vectors; pass a pointer.

**Lifetime.** A `val<vec<T>>` is a value like every other `val`: it lives as long as the object, on every backend, however many vectors are alive at once. (Up to version 0.3 there could be only 32.) `Data()` gives the address of a *copy* of the vector: a stack slot of the function when tracing, the object's own storage outside a trace.

## From C and Rust

The [C API](c-api.md#plugins) has the methods as operations with a name, `simd.<operation>_<type>x<lanes>`, for the types
`f32`, `f64`, `i32` and `i64` and vectors of 16, 32 and 64 bytes. `nautilus_build_extension(f, "simd.add_f32x8", …)` records
what `a + b` records. A vector has the type `simd.vec<f32,8>`; a mask is a vector, as in C++. All lane counts work on every
CPU, and `nautilus_simd_vector_bytes()` says which one is fast. The [Rust API](rust-api.md#vectors) has a type `Vector<T>`.

| Operations | Operands → result |
|---|---|
| `load`, `store` | pointer → vector; pointer, vector |
| `broadcast` | element → vector |
| `gather`, `scatter` | base, pointer to `i32` indices → vector; base, pointer to indices, vector |
| `compress_store` | pointer, mask, vector → `i32`, how many it stores |
| `extract`, `insert` | vector, `i32` lane → element; vector, element, `i32` lane → vector. The lane is taken modulo the number of lanes |
| `shuffle` | two vectors, and a vector of integers as wide as the elements, which is best a constant (`nautilus_build_bytes`) → vector |
| `add`, `sub`, `mul`, `min`, `max`, `and`, `or`, `xor`; integers: `shl`, `shr`, `lshr`; floats: `div` | two vectors → vector |
| `fma` (floats), `abs`, `neg` | three vectors or one → vector |
| `eq`, `ne`, `lt`, `le`, `gt`, `ge` | two vectors → mask |
| `blend` | mask, two vectors → vector |
| `reduce_add`, `reduce_min`, `reduce_max` | vector → element |

The division of integers may throw, so it is called with `nautilus_build_call_intrinsic`: `simd.div_i32x8`.

## API Reference

### Static Methods on val\<vec\<T\>\>

| Method | Description |
|--------|-------------|
| `Load(val<const T*> ptr)` | Load a vector from contiguous memory |
| `Broadcast(val<T> scalar)` | Create a vector with all lanes set to the same value |
| `Gather(val<const T*> base, val<const int32_t*> idx)` | Load from non-contiguous memory |
| `Shuffle(val a, val b, const int32_t* idx)` | Lane `i` = lane `idx[i]` of `(a, b)`; constant host table |

### Member Methods

| Method | Returns | Description |
|--------|---------|-------------|
| `Store(val<T*> ptr)` | `void` | Store to contiguous memory |
| `Scatter(val<T*> base, val<const int32_t*> idx)` | `void` | Store to non-contiguous memory |
| `CompressStore(val<T*> dst, val<vec<T>> mask)` | `val<int32_t>` | Store active lanes packed contiguously; returns count written |
| `CompressStorePadded(val<T*> dst, val<vec<T>> mask)` | `val<int32_t>` | As `CompressStore`, but may write all `Lanes()` elements at `dst` |
| `Get(idx)` | `val<T>` | Extract a single lane; a literal or a `val<int32_t>`, modulo the lane count |
| `Set(idx, val<T> value)` | `val<vec<T>>` | Return vector with one lane replaced; the index as for `Get` |
| `Abs()` | `val<vec<T>>` | Element-wise absolute value |
| `ShrLogical(val<vec<T>> b)` | `val<vec<T>>` | Zero-filling right shift (integer types) |
| `ReduceAdd()` | `val<T>` | Sum all lanes |
| `ReduceMin()` | `val<T>` | Minimum across all lanes |
| `ReduceMax()` | `val<T>` | Maximum across all lanes |

### Operators

| Operator | Types | Description |
|----------|-------|-------------|
| `+`, `-`, `*`, `/` | All | Element-wise arithmetic |
| `-` (unary) | All | Element-wise negation |
| `+=`, `-=`, `*=`, `/=` | All | Compound assignment |
| `==`, `!=`, `<`, `<=`, `>`, `>=` | All | Element-wise comparison (returns mask) |
| `&`, `\|`, `^` | All | Bitwise operations |
| `<<`, `>>` | Integer | Element-wise shift |
| `<<=`, `>>=` | Integer | Compound shift assignment |

### Free Functions

| Function | Description |
|----------|-------------|
| `Min(a, b)` | Element-wise minimum |
| `Max(a, b)` | Element-wise maximum |
| `Fma(a, b, c)` | Fused multiply-add: `a * b + c` (floating-point only) |
| `Blend(mask, a, b)` | Select elements: `a` where mask is set, `b` otherwise |
| `vector_load<T>(ptr)` | Shorthand for `Vector<T>::Load(ptr)` |
