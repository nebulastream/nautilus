#include "nautilus/exceptions/ArithmeticException.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include "vector_impl.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <nautilus/function.hpp>
#include <nautilus/vector.hpp>
#include <type_traits>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <cpuid.h>
#define NAUTILUS_X86 1
#else
#define NAUTILUS_X86 0
#endif

namespace nautilus {

// ============================================================================
// Runtime SIMD width detection.
// Detects the widest SIMD register supported by the current CPU at runtime.
// Result is cached after first call.
// ============================================================================

static size_t detect_simd_width() {
#if NAUTILUS_X86
	// Check for AVX-512F support (CPUID leaf 7, ECX=0, bit 16 of EBX)
	unsigned int eax, ebx, ecx, edx;
	if (__get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx)) {
		if (ebx & (1u << 16)) { // AVX-512F
			return 64;
		}
	}
	// Check for AVX2 (CPUID leaf 7, ECX=0, bit 5 of EBX) or AVX (leaf 1, bit 28 of ECX)
	if (__get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx)) {
		if (ebx & (1u << 5)) { // AVX2
			return 32;
		}
	}
	if (__get_cpuid(1, &eax, &ebx, &ecx, &edx)) {
		if (ecx & (1u << 28)) { // AVX
			return 32;
		}
	}
	return 16; // SSE2 (baseline for x86-64)
#elif defined(__aarch64__) || defined(_M_ARM64)
	return 16; // NEON is always 128-bit on AArch64
#else
	return 16; // conservative fallback
#endif
}

static size_t simd_width_override = 0;

size_t RuntimeSimdWidth() {
	if (simd_width_override != 0) {
		return simd_width_override;
	}
	static const size_t width = detect_simd_width();
	return width;
}

void SetSimdWidth(size_t widthInBytes) {
	simd_width_override = widthInBytes;
}

void ResetSimdWidth() {
	simd_width_override = 0;
}

// ============================================================================
// Scalar default implementations (extern "C" for stable function pointers)
//
// These are the fallback implementations used by all non-MLIR backends.
// The MLIR backend intercepts these function pointers via the intrinsic
// plugin and replaces them with native vector dialect operations.
// ============================================================================

template <typename T>
static T mask_true() {
	T result;
	std::memset(&result, 0xFF, sizeof(T));
	return result;
}

template <typename T>
static T mask_false() {
	return T(0);
}

// ============================================================================
// Ring buffer for thread-safe result storage.
// ============================================================================

template <typename T, size_t N>
static vector_data<T, N>* nextSlot() {
	static constexpr size_t RING_SIZE = 32;
	alignas(sizeof(T) * N) static thread_local vector_data<T, N> ring[RING_SIZE];
	static thread_local size_t idx = 0;
	return &ring[idx++ & (RING_SIZE - 1)];
}

// ============================================================================
// Macros for extern "C" scalar fallback implementations
// ============================================================================

// clang-format off

#define VECTOR_IMPL_LOAD(T, N, SUFFIX)                                    \
	extern "C" vector_data<T, N>* vector_load_##SUFFIX##_impl(const T* ptr) { \
		auto* result = nextSlot<T, N>();                                  \
		for (size_t i = 0; i < N; i++) result->data[i] = ptr[i];         \
		return result;                                                    \
	}

#define VECTOR_IMPL_STORE(T, N, SUFFIX)                                          \
	extern "C" void vector_store_##SUFFIX##_impl(T* ptr, vector_data<T, N>* v) { \
		for (size_t i = 0; i < N; i++) ptr[i] = v->data[i];                     \
	}

#define VECTOR_IMPL_BINARY(T, N, SUFFIX, NAME, OP)                                                         \
	extern "C" vector_data<T, N>* vector_##NAME##_##SUFFIX##_impl(vector_data<T, N>* a, vector_data<T, N>* b) { \
		auto* result = nextSlot<T, N>();                                                                    \
		for (size_t i = 0; i < N; i++) result->data[i] = a->data[i] OP b->data[i];                         \
		return result;                                                                                      \
	}

// Lane division (D10, 06 §4): IEEE for floating-point lanes; for integer lanes a zero divisor, and the minimum divided
// by -1, throw ArithmeticException like the checked `div` of the core instead of trapping.
template <typename T>
inline T divideLane(T a, T b) {
	if constexpr (std::is_integral_v<T>) {
		if (b == 0 || (std::is_signed_v<T> && b == T(-1) && a == std::numeric_limits<T>::min())) {
			throw ArithmeticException("integer division or remainder by zero, or the minimum divided by -1");
		}
	}
	return a / b;
}

#define VECTOR_IMPL_DIV(T, N, SUFFIX)                                                                      \
	extern "C" vector_data<T, N>* vector_div_##SUFFIX##_impl(vector_data<T, N>* a, vector_data<T, N>* b) { \
		auto* result = nextSlot<T, N>();                                                                    \
		for (size_t i = 0; i < N; i++) result->data[i] = divideLane<T>(a->data[i], b->data[i]);            \
		return result;                                                                                      \
	}

#define VECTOR_IMPL_BINARY_FUNC(T, N, SUFFIX, NAME, FUNC)                                                  \
	extern "C" vector_data<T, N>* vector_##NAME##_##SUFFIX##_impl(vector_data<T, N>* a, vector_data<T, N>* b) { \
		auto* result = nextSlot<T, N>();                                                                    \
		for (size_t i = 0; i < N; i++) result->data[i] = FUNC(a->data[i], b->data[i]);                     \
		return result;                                                                                      \
	}

#define VECTOR_IMPL_UNARY_FUNC(T, N, SUFFIX, NAME, FUNC)                               \
	extern "C" vector_data<T, N>* vector_##NAME##_##SUFFIX##_impl(vector_data<T, N>* a) { \
		auto* result = nextSlot<T, N>();                                                \
		for (size_t i = 0; i < N; i++) result->data[i] = FUNC(a->data[i]);             \
		return result;                                                                  \
	}

#define VECTOR_IMPL_NEG(T, N, SUFFIX)                                            \
	extern "C" vector_data<T, N>* vector_neg_##SUFFIX##_impl(vector_data<T, N>* a) { \
		auto* result = nextSlot<T, N>();                                          \
		for (size_t i = 0; i < N; i++) result->data[i] = -a->data[i];            \
		return result;                                                            \
	}

#define VECTOR_IMPL_FMA(T, N, SUFFIX)                                                                                       \
	extern "C" vector_data<T, N>* vector_fma_##SUFFIX##_impl(vector_data<T, N>* a, vector_data<T, N>* b, vector_data<T, N>* c) { \
		auto* result = nextSlot<T, N>();                                                                                    \
		for (size_t i = 0; i < N; i++) result->data[i] = std::fma(a->data[i], b->data[i], c->data[i]);                     \
		return result;                                                                                                      \
	}

#define VECTOR_IMPL_REDUCE(T, N, SUFFIX, NAME, INIT, OP)                          \
	extern "C" T vector_reduce_##NAME##_##SUFFIX##_impl(vector_data<T, N>* a) { \
		T result = INIT;                                                       \
		for (size_t i = 0; i < N; i++) result = result OP a->data[i];          \
		return result;                                                         \
	}

#define VECTOR_IMPL_REDUCE_FUNC(T, N, SUFFIX, NAME, INIT, FUNC)                   \
	extern "C" T vector_reduce_##NAME##_##SUFFIX##_impl(vector_data<T, N>* a) { \
		T result = INIT;                                                       \
		for (size_t i = 0; i < N; i++) result = FUNC(result, a->data[i]);      \
		return result;                                                         \
	}

#define VECTOR_IMPL_CMP(T, N, SUFFIX, NAME, OP)                                                            \
	extern "C" vector_data<T, N>* vector_##NAME##_##SUFFIX##_impl(vector_data<T, N>* a, vector_data<T, N>* b) { \
		auto* result = nextSlot<T, N>();                                                                    \
		for (size_t i = 0; i < N; i++)                                                                      \
			result->data[i] = (a->data[i] OP b->data[i]) ? mask_true<T>() : mask_false<T>();               \
		return result;                                                                                      \
	}

#define VECTOR_IMPL_BLEND(T, N, SUFFIX)                                                                                     \
	extern "C" vector_data<T, N>* vector_blend_##SUFFIX##_impl(vector_data<T, N>* mask, vector_data<T, N>* a, vector_data<T, N>* b) { \
		auto* result = nextSlot<T, N>();                                                                                    \
		for (size_t i = 0; i < N; i++)                                                                                      \
			result->data[i] = (mask->data[i] != T(0)) ? a->data[i] : b->data[i];                                           \
		return result;                                                                                                      \
	}

#define VECTOR_IMPL_BITWISE(T, N, SUFFIX, NAME, OP)                                                        \
	extern "C" vector_data<T, N>* vector_##NAME##_##SUFFIX##_impl(vector_data<T, N>* a, vector_data<T, N>* b) { \
		auto* result = nextSlot<T, N>();                                                                    \
		using U = std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>;                                   \
		for (size_t i = 0; i < N; i++) {                                                                    \
			U ai, bi;                                                                                       \
			std::memcpy(&ai, &a->data[i], sizeof(T));                                                       \
			std::memcpy(&bi, &b->data[i], sizeof(T));                                                       \
			U ri = ai OP bi;                                                                                \
			std::memcpy(&result->data[i], &ri, sizeof(T));                                                  \
		}                                                                                                   \
		return result;                                                                                      \
	}

#define VECTOR_IMPL_BROADCAST(T, N, SUFFIX)                                       \
	extern "C" vector_data<T, N>* vector_broadcast_##SUFFIX##_impl(T scalar) {    \
		auto* result = nextSlot<T, N>();                                          \
		for (size_t i = 0; i < N; i++) result->data[i] = scalar;                 \
		return result;                                                            \
	}

#define VECTOR_IMPL_GATHER(T, N, SUFFIX)                                                               \
	extern "C" vector_data<T, N>* vector_gather_##SUFFIX##_impl(const T* base, const int32_t* indices) { \
		auto* result = nextSlot<T, N>();                                                              \
		for (size_t i = 0; i < N; i++) result->data[i] = base[indices[i]];                            \
		return result;                                                                                \
	}

#define VECTOR_IMPL_SCATTER(T, N, SUFFIX)                                                                        \
	extern "C" void vector_scatter_##SUFFIX##_impl(T* base, const int32_t* indices, vector_data<T, N>* data) { \
		for (size_t i = 0; i < N; i++) base[indices[i]] = data->data[i];                                      \
	}

// Compress-store: write only the lanes whose mask bit is set, packed
// contiguously at dst. Returns the number of elements written (popcount of
// the mask). Mirrors LLVM's llvm.masked.compressstore semantics, with a lane
// considered active when its mask element is non-zero (same convention as blend).
#define VECTOR_IMPL_COMPRESS_STORE(T, N, SUFFIX)                                                                       \
	extern "C" int32_t vector_compress_store_##SUFFIX##_impl(T* dst, vector_data<T, N>* mask, vector_data<T, N>* data) { \
		int32_t count = 0;                                                                                            \
		for (size_t i = 0; i < N; i++)                                                                                \
			if (mask->data[i] != T(0)) dst[count++] = data->data[i];                                                  \
		return count;                                                                                                 \
	}

#define VECTOR_IMPL_EXTRACT(T, N, SUFFIX)                                                     \
	extern "C" T vector_extract_##SUFFIX##_impl(vector_data<T, N>* v, int32_t idx) {          \
		return v->data[idx];                                                                  \
	}

#define VECTOR_IMPL_INSERT(T, N, SUFFIX)                                                                        \
	extern "C" vector_data<T, N>* vector_insert_##SUFFIX##_impl(vector_data<T, N>* v, T value, int32_t idx) { \
		auto* result = nextSlot<T, N>();                                                                    \
		for (size_t i = 0; i < N; i++) result->data[i] = v->data[i];                                       \
		result->data[idx] = value;                                                                          \
		return result;                                                                                      \
	}

#define VECTOR_IMPL_SHL(T, N, SUFFIX)                                                                           \
	extern "C" vector_data<T, N>* vector_shl_##SUFFIX##_impl(vector_data<T, N>* a, vector_data<T, N>* b) {     \
		auto* result = nextSlot<T, N>();                                                                    \
		for (size_t i = 0; i < N; i++) result->data[i] = a->data[i] << (b->data[i] & (sizeof(T) * 8 - 1));  \
		return result;                                                                                      \
	}

#define VECTOR_IMPL_SHR(T, N, SUFFIX)                                                                           \
	extern "C" vector_data<T, N>* vector_shr_##SUFFIX##_impl(vector_data<T, N>* a, vector_data<T, N>* b) {     \
		auto* result = nextSlot<T, N>();                                                                    \
		for (size_t i = 0; i < N; i++) result->data[i] = a->data[i] >> (b->data[i] & (sizeof(T) * 8 - 1));  \
		return result;                                                                                      \
	}

// Shift amounts are masked to the lane width (D10: `amount & (width - 1)`), as for the scalar shifts of the core.
// Logical (zero-filling) right shift; `shr` is arithmetic for the signed lane types.
#define VECTOR_IMPL_LSHR(T, N, SUFFIX)                                                                          \
	extern "C" vector_data<T, N>* vector_lshr_##SUFFIX##_impl(vector_data<T, N>* a, vector_data<T, N>* b) {    \
		using U = std::make_unsigned_t<T>;                                                                  \
		auto* result = nextSlot<T, N>();                                                                    \
		for (size_t i = 0; i < N; i++)                                                                      \
			result->data[i] = static_cast<T>(static_cast<U>(a->data[i]) >> (static_cast<U>(b->data[i]) & (sizeof(T) * 8 - 1))); \
		return result;                                                                                      \
	}

// Two-source shuffle: lane i of the result is lane idx[i] of the concatenation (a, b).
#define VECTOR_IMPL_SHUFFLE(T, N, SUFFIX)                                                                       \
	extern "C" vector_data<T, N>* vector_shuffle_##SUFFIX##_impl(vector_data<T, N>* a, vector_data<T, N>* b,  \
	                                                             const int32_t* idx) {                       \
		T in[2 * N];                                                                                        \
		for (size_t i = 0; i < N; i++) {                                                                    \
			in[i] = a->data[i];                                                                             \
			in[N + i] = b->data[i];                                                                         \
		}                                                                                                   \
		auto* result = nextSlot<T, N>();                                                                    \
		for (size_t i = 0; i < N; i++) result->data[i] = in[idx[i]];                                        \
		return result;                                                                                      \
	}

#define VECTOR_IMPL_ALL_OPS(T, N, SUFFIX)                         \
	VECTOR_IMPL_LOAD(T, N, SUFFIX)                                \
	VECTOR_IMPL_STORE(T, N, SUFFIX)                               \
	VECTOR_IMPL_BINARY(T, N, SUFFIX, add, +)                      \
	VECTOR_IMPL_BINARY(T, N, SUFFIX, sub, -)                      \
	VECTOR_IMPL_BINARY(T, N, SUFFIX, mul, *)                      \
	VECTOR_IMPL_DIV(T, N, SUFFIX)                                 \
	VECTOR_IMPL_UNARY_FUNC(T, N, SUFFIX, abs, std::abs)           \
	VECTOR_IMPL_NEG(T, N, SUFFIX)                                 \
	VECTOR_IMPL_BINARY_FUNC(T, N, SUFFIX, min, std::min)          \
	VECTOR_IMPL_BINARY_FUNC(T, N, SUFFIX, max, std::max)          \
	VECTOR_IMPL_CMP(T, N, SUFFIX, eq, ==)                         \
	VECTOR_IMPL_CMP(T, N, SUFFIX, ne, !=)                         \
	VECTOR_IMPL_CMP(T, N, SUFFIX, lt, <)                          \
	VECTOR_IMPL_CMP(T, N, SUFFIX, le, <=)                         \
	VECTOR_IMPL_CMP(T, N, SUFFIX, gt, >)                          \
	VECTOR_IMPL_CMP(T, N, SUFFIX, ge, >=)                         \
	VECTOR_IMPL_BLEND(T, N, SUFFIX)                               \
	VECTOR_IMPL_BITWISE(T, N, SUFFIX, and, &)                     \
	VECTOR_IMPL_BITWISE(T, N, SUFFIX, or, |)                      \
	VECTOR_IMPL_BITWISE(T, N, SUFFIX, xor, ^)                     \
	VECTOR_IMPL_BROADCAST(T, N, SUFFIX)                           \
	VECTOR_IMPL_GATHER(T, N, SUFFIX)                              \
	VECTOR_IMPL_SCATTER(T, N, SUFFIX)                             \
	VECTOR_IMPL_COMPRESS_STORE(T, N, SUFFIX)                      \
	VECTOR_IMPL_EXTRACT(T, N, SUFFIX)                             \
	VECTOR_IMPL_INSERT(T, N, SUFFIX)                              \
	VECTOR_IMPL_SHUFFLE(T, N, SUFFIX)

#define VECTOR_IMPL_FLOAT_OPS(T, N, SUFFIX)                       \
	VECTOR_IMPL_ALL_OPS(T, N, SUFFIX)                             \
	VECTOR_IMPL_FMA(T, N, SUFFIX)                                 \
	VECTOR_IMPL_REDUCE(T, N, SUFFIX, add, T(0), +)               \
	VECTOR_IMPL_REDUCE_FUNC(T, N, SUFFIX, min, a->data[0], std::min) \
	VECTOR_IMPL_REDUCE_FUNC(T, N, SUFFIX, max, a->data[0], std::max)

#define VECTOR_IMPL_INT_OPS(T, N, SUFFIX)                         \
	VECTOR_IMPL_ALL_OPS(T, N, SUFFIX)                             \
	VECTOR_IMPL_REDUCE(T, N, SUFFIX, add, T(0), +)               \
	VECTOR_IMPL_REDUCE_FUNC(T, N, SUFFIX, min, a->data[0], std::min) \
	VECTOR_IMPL_REDUCE_FUNC(T, N, SUFFIX, max, a->data[0], std::max) \
	VECTOR_IMPL_SHL(T, N, SUFFIX)                                \
	VECTOR_IMPL_SHR(T, N, SUFFIX)                                \
	VECTOR_IMPL_LSHR(T, N, SUFFIX)

// clang-format on

// ============================================================================
// Instantiate extern "C" implementations for all supported types and widths.
// All widths are compiled so the MLIR backend can intercept any of them.
// ============================================================================

VECTOR_IMPL_FLOAT_OPS(float, 4, f32x4)
VECTOR_IMPL_FLOAT_OPS(float, 8, f32x8)
VECTOR_IMPL_FLOAT_OPS(float, 16, f32x16)

VECTOR_IMPL_FLOAT_OPS(double, 2, f64x2)
VECTOR_IMPL_FLOAT_OPS(double, 4, f64x4)
VECTOR_IMPL_FLOAT_OPS(double, 8, f64x8)

VECTOR_IMPL_INT_OPS(int32_t, 4, i32x4)
VECTOR_IMPL_INT_OPS(int32_t, 8, i32x8)
VECTOR_IMPL_INT_OPS(int32_t, 16, i32x16)

VECTOR_IMPL_INT_OPS(int64_t, 2, i64x2)
VECTOR_IMPL_INT_OPS(int64_t, 4, i64x4)
VECTOR_IMPL_INT_OPS(int64_t, 8, i64x8)

// ============================================================================
// detail::invoke() wrappers — explicit specializations.
// Each calls invoke() with the corresponding extern "C" function pointer.
// All widths are instantiated so the MLIR intrinsic plugin can intercept them.
// ============================================================================

namespace detail {

// clang-format off

#define VEC_INVOKE_LOAD(T, N, SUFFIX)                                                                    \
	template <>                                                                                          \
	val<vector_data<T, N>*> vec_load<T, N>(val<const T*> ptr) {                                          \
		return invoke<vector_data<T, N>*, const T*>(vector_load_##SUFFIX##_impl, ptr);                   \
	}

#define VEC_INVOKE_STORE(T, N, SUFFIX)                                                                   \
	template <>                                                                                          \
	void vec_store<T, N>(val<T*> ptr, val<vector_data<T, N>*> v) {                                       \
		invoke<void, T*, vector_data<T, N>*>(vector_store_##SUFFIX##_impl, ptr, v);                      \
	}

#define VEC_INVOKE_BINARY(T, N, SUFFIX, NAME)                                                            \
	template <>                                                                                          \
	val<vector_data<T, N>*> vec_##NAME<T, N>(val<vector_data<T, N>*> a, val<vector_data<T, N>*> b) {     \
		return invoke<vector_data<T, N>*, vector_data<T, N>*, vector_data<T, N>*>(                       \
		    vector_##NAME##_##SUFFIX##_impl, a, b);                                                      \
	}

#define VEC_INVOKE_UNARY(T, N, SUFFIX, NAME)                                                             \
	template <>                                                                                          \
	val<vector_data<T, N>*> vec_##NAME<T, N>(val<vector_data<T, N>*> a) {                                \
		return invoke<vector_data<T, N>*, vector_data<T, N>*>(vector_##NAME##_##SUFFIX##_impl, a);       \
	}

#define VEC_INVOKE_TERNARY(T, N, SUFFIX, NAME)                                                           \
	template <>                                                                                          \
	val<vector_data<T, N>*> vec_##NAME<T, N>(val<vector_data<T, N>*> a, val<vector_data<T, N>*> b,       \
	                                         val<vector_data<T, N>*> c) {                                \
		return invoke<vector_data<T, N>*, vector_data<T, N>*, vector_data<T, N>*, vector_data<T, N>*>(   \
		    vector_##NAME##_##SUFFIX##_impl, a, b, c);                                                   \
	}

#define VEC_INVOKE_REDUCE(T, N, SUFFIX, NAME)                                                            \
	template <>                                                                                          \
	val<T> vec_reduce_##NAME<T, N>(val<vector_data<T, N>*> a) {                                          \
		return invoke<T, vector_data<T, N>*>(vector_reduce_##NAME##_##SUFFIX##_impl, a);                 \
	}

#define VEC_INVOKE_BROADCAST(T, N, SUFFIX)                                                                \
	template <>                                                                                          \
	val<vector_data<T, N>*> vec_broadcast<T, N>(val<T> scalar) {                                         \
		return invoke<vector_data<T, N>*, T>(vector_broadcast_##SUFFIX##_impl, scalar);                  \
	}

#define VEC_INVOKE_GATHER(T, N, SUFFIX)                                                                   \
	template <>                                                                                          \
	val<vector_data<T, N>*> vec_gather<T, N>(val<const T*> base, val<const int32_t*> indices) {           \
		return invoke<vector_data<T, N>*, const T*, const int32_t*>(                                     \
		    vector_gather_##SUFFIX##_impl, base, indices);                                               \
	}

#define VEC_INVOKE_SCATTER(T, N, SUFFIX)                                                                  \
	template <>                                                                                          \
	void vec_scatter<T, N>(val<T*> base, val<const int32_t*> indices, val<vector_data<T, N>*> data) {    \
		invoke<void, T*, const int32_t*, vector_data<T, N>*>(                                            \
		    vector_scatter_##SUFFIX##_impl, base, indices, data);                                        \
	}

#define VEC_INVOKE_COMPRESS_STORE(T, N, SUFFIX)                                                           \
	template <>                                                                                          \
	val<int32_t> vec_compress_store<T, N>(val<T*> dst, val<vector_data<T, N>*> mask,                     \
	                                      val<vector_data<T, N>*> data) {                                 \
		return invoke<int32_t, T*, vector_data<T, N>*, vector_data<T, N>*>(                              \
		    vector_compress_store_##SUFFIX##_impl, dst, mask, data);                                     \
	}

#define VEC_INVOKE_EXTRACT(T, N, SUFFIX)                                                                  \
	template <>                                                                                          \
	val<T> vec_extract<T, N>(val<vector_data<T, N>*> v, val<int32_t> idx) {                              \
		return invoke<T, vector_data<T, N>*, int32_t>(vector_extract_##SUFFIX##_impl, v, idx);           \
	}

#define VEC_INVOKE_INSERT(T, N, SUFFIX)                                                                   \
	template <>                                                                                          \
	val<vector_data<T, N>*> vec_insert<T, N>(val<vector_data<T, N>*> v, val<T> value, val<int32_t> idx) {\
		return invoke<vector_data<T, N>*, vector_data<T, N>*, T, int32_t>(                               \
		    vector_insert_##SUFFIX##_impl, v, value, idx);                                               \
	}

#define VEC_INVOKE_SHUFFLE(T, N, SUFFIX)                                                                  \
	template <>                                                                                          \
	val<vector_data<T, N>*> vec_shuffle<T, N>(val<vector_data<T, N>*> a, val<vector_data<T, N>*> b,      \
	                                          const int32_t* idx) {                                      \
		return invoke<vector_data<T, N>*, vector_data<T, N>*, vector_data<T, N>*, const int32_t*>(       \
		    vector_shuffle_##SUFFIX##_impl, a, b, val<const int32_t*>(idx));                             \
	}

#define VEC_INVOKE_ALL(T, N, SUFFIX)                                                                     \
	VEC_INVOKE_LOAD(T, N, SUFFIX)                                                                        \
	VEC_INVOKE_STORE(T, N, SUFFIX)                                                                       \
	VEC_INVOKE_BINARY(T, N, SUFFIX, add)                                                                 \
	VEC_INVOKE_BINARY(T, N, SUFFIX, sub)                                                                 \
	VEC_INVOKE_BINARY(T, N, SUFFIX, mul)                                                                 \
	VEC_INVOKE_BINARY(T, N, SUFFIX, div)                                                                 \
	VEC_INVOKE_UNARY(T, N, SUFFIX, abs)                                                                  \
	VEC_INVOKE_UNARY(T, N, SUFFIX, neg)                                                                  \
	VEC_INVOKE_BINARY(T, N, SUFFIX, min)                                                                 \
	VEC_INVOKE_BINARY(T, N, SUFFIX, max)                                                                 \
	VEC_INVOKE_REDUCE(T, N, SUFFIX, add)                                                                 \
	VEC_INVOKE_REDUCE(T, N, SUFFIX, min)                                                                 \
	VEC_INVOKE_REDUCE(T, N, SUFFIX, max)                                                                 \
	VEC_INVOKE_BINARY(T, N, SUFFIX, eq)                                                                  \
	VEC_INVOKE_BINARY(T, N, SUFFIX, ne)                                                                  \
	VEC_INVOKE_BINARY(T, N, SUFFIX, lt)                                                                  \
	VEC_INVOKE_BINARY(T, N, SUFFIX, le)                                                                  \
	VEC_INVOKE_BINARY(T, N, SUFFIX, gt)                                                                  \
	VEC_INVOKE_BINARY(T, N, SUFFIX, ge)                                                                  \
	VEC_INVOKE_TERNARY(T, N, SUFFIX, blend)                                                              \
	VEC_INVOKE_BINARY(T, N, SUFFIX, and)                                                                 \
	VEC_INVOKE_BINARY(T, N, SUFFIX, or)                                                                  \
	VEC_INVOKE_BINARY(T, N, SUFFIX, xor)                                                                 \
	VEC_INVOKE_BROADCAST(T, N, SUFFIX)                                                                   \
	VEC_INVOKE_GATHER(T, N, SUFFIX)                                                                      \
	VEC_INVOKE_SCATTER(T, N, SUFFIX)                                                                     \
	VEC_INVOKE_COMPRESS_STORE(T, N, SUFFIX)                                                              \
	VEC_INVOKE_EXTRACT(T, N, SUFFIX)                                                                     \
	VEC_INVOKE_INSERT(T, N, SUFFIX)                                                                      \
	VEC_INVOKE_SHUFFLE(T, N, SUFFIX)

#define VEC_INVOKE_FLOAT_ALL(T, N, SUFFIX)                                                               \
	VEC_INVOKE_ALL(T, N, SUFFIX)                                                                         \
	VEC_INVOKE_TERNARY(T, N, SUFFIX, fma)

// clang-format on

// 128-bit (SSE / NEON)
VEC_INVOKE_FLOAT_ALL(float, 4, f32x4)
VEC_INVOKE_FLOAT_ALL(double, 2, f64x2)
VEC_INVOKE_ALL(int32_t, 4, i32x4)
VEC_INVOKE_ALL(int64_t, 2, i64x2)
VEC_INVOKE_BINARY(int32_t, 4, i32x4, shl)
VEC_INVOKE_BINARY(int32_t, 4, i32x4, shr)
VEC_INVOKE_BINARY(int32_t, 4, i32x4, lshr)
VEC_INVOKE_BINARY(int64_t, 2, i64x2, shl)
VEC_INVOKE_BINARY(int64_t, 2, i64x2, shr)
VEC_INVOKE_BINARY(int64_t, 2, i64x2, lshr)

// 256-bit (AVX / AVX2)
VEC_INVOKE_FLOAT_ALL(float, 8, f32x8)
VEC_INVOKE_FLOAT_ALL(double, 4, f64x4)
VEC_INVOKE_ALL(int32_t, 8, i32x8)
VEC_INVOKE_ALL(int64_t, 4, i64x4)
VEC_INVOKE_BINARY(int32_t, 8, i32x8, shl)
VEC_INVOKE_BINARY(int32_t, 8, i32x8, shr)
VEC_INVOKE_BINARY(int32_t, 8, i32x8, lshr)
VEC_INVOKE_BINARY(int64_t, 4, i64x4, shl)
VEC_INVOKE_BINARY(int64_t, 4, i64x4, shr)
VEC_INVOKE_BINARY(int64_t, 4, i64x4, lshr)

// 512-bit (AVX-512)
VEC_INVOKE_FLOAT_ALL(float, 16, f32x16)
VEC_INVOKE_FLOAT_ALL(double, 8, f64x8)
VEC_INVOKE_ALL(int32_t, 16, i32x16)
VEC_INVOKE_ALL(int64_t, 8, i64x8)
VEC_INVOKE_BINARY(int32_t, 16, i32x16, shl)
VEC_INVOKE_BINARY(int32_t, 16, i32x16, shr)
VEC_INVOKE_BINARY(int32_t, 16, i32x16, lshr)
VEC_INVOKE_BINARY(int64_t, 8, i64x8, shl)
VEC_INVOKE_BINARY(int64_t, 8, i64x8, shr)
VEC_INVOKE_BINARY(int64_t, 8, i64x8, lshr)

} // namespace detail

} // namespace nautilus

// The backend-neutral registration (04 §3.5). A vector value is a pointer to a thread-local ring slot, so every
// operation reads and writes memory the optimizer cannot see; only "does not throw" holds for all of them. The names
// are `simd.<op>_<type>`, e.g. `simd.add_f32x4`.
namespace {

struct VectorIntrinsicRegistrar {
	VectorIntrinsicRegistrar() {
		using namespace nautilus::ext;
		using namespace nautilus;
#define SIMD_REG(NAME, SUFFIX)                                                                                         \
	registerIntrinsicFor("simd." #NAME "_" #SUFFIX, &vector_##NAME##_##SUFFIX##_impl, AttrNoUnwind)
#define SIMD_REG_ALL(SUFFIX)                                                                                           \
	SIMD_REG(load, SUFFIX);                                                                                            \
	SIMD_REG(store, SUFFIX);                                                                                           \
	SIMD_REG(add, SUFFIX);                                                                                             \
	SIMD_REG(sub, SUFFIX);                                                                                             \
	SIMD_REG(mul, SUFFIX);                                                                                             \
	SIMD_REG(abs, SUFFIX);                                                                                             \
	SIMD_REG(neg, SUFFIX);                                                                                             \
	SIMD_REG(min, SUFFIX);                                                                                             \
	SIMD_REG(max, SUFFIX);                                                                                             \
	SIMD_REG(reduce_add, SUFFIX);                                                                                      \
	SIMD_REG(reduce_min, SUFFIX);                                                                                      \
	SIMD_REG(reduce_max, SUFFIX);                                                                                      \
	SIMD_REG(eq, SUFFIX);                                                                                              \
	SIMD_REG(ne, SUFFIX);                                                                                              \
	SIMD_REG(lt, SUFFIX);                                                                                              \
	SIMD_REG(le, SUFFIX);                                                                                              \
	SIMD_REG(gt, SUFFIX);                                                                                              \
	SIMD_REG(ge, SUFFIX);                                                                                              \
	SIMD_REG(blend, SUFFIX);                                                                                           \
	SIMD_REG(and, SUFFIX);                                                                                             \
	SIMD_REG(or, SUFFIX);                                                                                              \
	SIMD_REG(xor, SUFFIX);                                                                                             \
	SIMD_REG(broadcast, SUFFIX);                                                                                       \
	SIMD_REG(gather, SUFFIX);                                                                                          \
	SIMD_REG(scatter, SUFFIX);                                                                                         \
	SIMD_REG(compress_store, SUFFIX);                                                                                  \
	SIMD_REG(extract, SUFFIX);                                                                                         \
	SIMD_REG(insert, SUFFIX);                                                                                          \
	SIMD_REG(shuffle, SUFFIX)
#define SIMD_REG_FLOAT(SUFFIX)                                                                                         \
	SIMD_REG_ALL(SUFFIX);                                                                                              \
	SIMD_REG(div, SUFFIX);                                                                                             \
	SIMD_REG(fma, SUFFIX)
#define SIMD_REG_INT(SUFFIX)                                                                                           \
	SIMD_REG_ALL(SUFFIX);                                                                                              \
	/* integer lanes throw ArithmeticException (D10): registered with a capture thunk, not as `noUnwind` */            \
	registerIntrinsicFor("simd.div_" #SUFFIX, &vector_div_##SUFFIX##_impl);                                            \
	SIMD_REG(shl, SUFFIX);                                                                                             \
	SIMD_REG(shr, SUFFIX);                                                                                             \
	SIMD_REG(lshr, SUFFIX)
		SIMD_REG_FLOAT(f32x4);
		SIMD_REG_FLOAT(f32x8);
		SIMD_REG_FLOAT(f32x16);
		SIMD_REG_FLOAT(f64x2);
		SIMD_REG_FLOAT(f64x4);
		SIMD_REG_FLOAT(f64x8);
		SIMD_REG_INT(i32x4);
		SIMD_REG_INT(i32x8);
		SIMD_REG_INT(i32x16);
		SIMD_REG_INT(i64x2);
		SIMD_REG_INT(i64x4);
		SIMD_REG_INT(i64x8);
#undef SIMD_REG_INT
#undef SIMD_REG_FLOAT
#undef SIMD_REG_ALL
#undef SIMD_REG
	}
};
const VectorIntrinsicRegistrar vectorRegistrar_;

} // namespace
