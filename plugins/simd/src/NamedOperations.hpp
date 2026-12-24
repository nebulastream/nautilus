#pragma once

namespace nautilus::simd {

/// Registers the operations of `val<vec<T>>` by name, as in `simd.add_f32x8`, for the C API (docs/simd.md). Each writes
/// the operations of vector/VectorOps.hpp that the method writes. After `registerVectorExtensions`.
void registerNamedOperations();

} // namespace nautilus::simd
