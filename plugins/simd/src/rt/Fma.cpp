#include "rt/SimdRuntime.hpp"
#include <cmath>

namespace {

void fmaLanes(auto* a, int64_t n) {
	for (int64_t k = 0; k < n; ++k) {
		a[k] = std::fma(a[k], a[n + k], a[2 * n + k]);
	}
}

} // namespace

extern "C" void nautilus_simd_rt_fma_f32(float* a, int64_t n) noexcept {
	fmaLanes(a, n);
}

extern "C" void nautilus_simd_rt_fma_f64(double* a, int64_t n) noexcept {
	fmaLanes(a, n);
}
