# SIMD Vectors

<!-- examples: given val<const float*> ptr, val<const float*> base_ptr, val<const int32_t*> index_ptr, val<const float*> a, val<const float*> b, val<const float*> other, val<float*> out_ptr, val<float*> out, val<vec<float>> v, val<vec<float>> va, val<vec<float>> vb, val<vec<float>> vc -->

## Overview

Nautilus provides SIMD (Single Instruction, Multiple Data) support through the `val<vec<T>>` type. This is a specialization of `val<T>` that operates on fixed-width vectors of arithmetic values, allowing multiple elements to be processed in parallel with a single operation.

The SIMD plugin automatically selects the optimal vector width for the current hardware at **runtime** using CPU feature detection (SSE2, AVX, AVX-512, or ARM NEON). Since Nautilus is a JIT compiler, this means the generated code always uses the widest SIMD registers available on the actual CPU, even if the Nautilus library itself was compiled without specific ISA flags. All vector operations integrate with the Nautilus tracing and compilation pipeline, so functions using SIMD vectors are traced, optimized, and compiled just like scalar code.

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
```

The convenience alias `Vector<T>` is equivalent to `val<vec<T>>`:

```cpp
Vector<float> v = Vector<float>::Load(ptr);  // same as val<vec<float>>
```

### Lane Count

The number of lanes per vector is determined at **runtime** based on the widest SIMD instruction set supported by the current CPU:

| Instruction Set | Register Width | `float` Lanes | `double` Lanes | `int32_t` Lanes | `int64_t` Lanes |
|-----------------|---------------|---------------|----------------|-----------------|-----------------|
| AVX-512 | 512-bit | 16 | 8 | 16 | 8 |
| AVX / AVX2 | 256-bit | 8 | 4 | 8 | 4 |
| SSE2 / NEON | 128-bit | 4 | 2 | 4 | 2 |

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

Load a vector from contiguous memory. The pointer must point to at least `vec<T>::lanes` elements.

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

On the MLIR backend this is one `llvm.masked.gather` (AVX2 / AVX-512 `vpgatherdd`).

### Shuffle

Pick lanes from two vectors: lane `i` of the result is lane `idx[i]` of the concatenation `(a, b)` — `a[idx[i]]` for `idx[i] < Lanes()`, else `b[idx[i] - Lanes()]`. `idx` is a host table of at least `Lanes()` entries in `[0, 2 * Lanes())`; it is read while the function is traced and becomes a constant of the operation (on the MLIR backend the mask of an LLVM `shufflevector`: x86 `vpermt2d`, AArch64 `tbl`), so it need not live longer than the call of the traced function. With the 0.3 pipeline (`tracing.nirTracer=false`) the compiled code reads it, and it must stay valid and unchanged.

<!-- example: given val<vec<int32_t>> va, val<vec<int32_t>> vb -->

```cpp
static int32_t interleave[64]; // filled for the lane count before tracing
val<vec<int32_t>> v = val<vec<int32_t>>::Shuffle(va, vb, interleave);
```

### Scatter

Store elements to non-contiguous memory locations. Stores lane `i` to `base[indices[i]]`.

<!-- example: given val<float*> base_ptr -->

```cpp
v.Scatter(base_ptr, index_ptr);
```

### Compress-Store

Write only the lanes whose mask bit is set, packed contiguously starting at `dst`, and return the number of elements written (the popcount of the mask). A lane is active when its mask element is non-zero, so the mask is typically produced by a comparison. This is the core primitive for stream compaction / filtering and lowers to `llvm.masked.compressstore` (AVX-512 `vcompressps`/`vpcompressd`) on the MLIR backend, falling back to a scalar packing loop elsewhere.

<!-- example: given val<const int32_t*> data, val<int32_t> threshold, val<int32_t*> out_ptr -->

```cpp
// Keep only the elements greater than the threshold, packed contiguously.
auto v = val<vec<int32_t>>::Load(data);
auto mask = v > val<vec<int32_t>>::Broadcast(threshold);
val<int32_t> written = v.CompressStore(out_ptr, mask);
```

## Lane Access

### Extract

Extract a single scalar value from a specific lane.

```cpp
val<float> lane0 = v.Get(val<int32_t>(0));
```

### Insert

Return a new vector with one lane replaced by a scalar value.

```cpp
val<vec<float>> v2 = v.Set(val<int32_t>(0), val<float>(42.0f));
```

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

`Fma` is only available for floating-point types.

## Reductions

Reduction operations collapse all lanes into a single scalar value.

```cpp
auto v = val<vec<float>>::Load(ptr);
val<float> sum = v.ReduceAdd();   // sum of all lanes
val<float> min = v.ReduceMin();   // minimum across all lanes
val<float> max = v.ReduceMax();   // maximum across all lanes
```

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

Use a mask vector to select elements from two vectors. Where the mask bits are set, elements from the first vector are taken; otherwise elements from the second.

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

A vector is a value of the extension type `simd.vec<T,N>`, and every operation on one is recorded as one instruction (`simd.add_f32x8`, `simd.blend_i64x4`, ...) that the optimizer folds, merges and moves out of loops like the operations on scalars. What a backend makes of it:

| Backend | Lowering |
|---------|----------|
| MLIR | values are LLVM vectors, operations LLVM vector operations, for which LLVM selects the instructions of the CPU (SSE, AVX, AVX-512, NEON) |
| AsmJit | values live in stack slots; the operations of 128-bit vectors are inline SSE4 / NEON code, those of wider vectors calls of the portable implementations |
| C++, bytecode | values live in stack slots; the operations are calls of the portable implementations |
| interpreter | the portable implementations |

The portable C++ implementations (the *fallbacks*) define what an operation computes, and every other lowering agrees with them. Two things are unspecified: the sign and payload of a NaN, and the result of `ReduceMin` and `ReduceMax` for a vector with a NaN lane. `ReduceAdd` of floating-point lanes may add them in any order.

The lane count is detected at runtime via CPU feature detection (cpuid on x86, feature registers on ARM). This means the JIT compiler always generates code for the widest available SIMD width, regardless of which ISA flags were used when compiling Nautilus itself.

**Lifetime.** A `val<vec<T>>` is a value like every other `val`: it lives as long as the object, on every backend, however many vectors are alive at once. (Up to version 0.3 the fallbacks returned their results in a ring of 32 slots per thread, and code for backends without the vector intrinsics had to stay below that.) `Data()` gives the address of a *copy* of the vector: a stack slot of the function when tracing, the object's own storage outside a trace.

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
| `Get(val<int32_t> idx)` | `val<T>` | Extract a single lane; the index is taken modulo the lane count |
| `Set(val<int32_t> idx, val<T> value)` | `val<vec<T>>` | Return vector with one lane replaced; the index is taken modulo the lane count |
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
