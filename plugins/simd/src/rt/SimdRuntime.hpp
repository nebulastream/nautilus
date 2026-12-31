#pragma once

#include <cstdint>

/// The library `nautilus-simd-rt`: what the scalar code of a vector operation calls. It is apart from the rest of the
/// plugin so that code compiled ahead of time finds it without `nautilus` (docs/plans/nautilus-0.4/21-aot.md §4.5); the
/// plugin itself links the library as well.
extern "C" {

/// `a[k] = a[k] * a[n + k] + a[2 * n + k]` for all `k < n`, rounded once.
void nautilus_simd_rt_fma_f32(float* a, int64_t n) noexcept;
void nautilus_simd_rt_fma_f64(double* a, int64_t n) noexcept;

} // extern "C"
