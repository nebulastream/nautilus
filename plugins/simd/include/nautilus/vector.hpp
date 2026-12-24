#pragma once

#include <cstddef>
#include <nautilus/val.hpp>
#include <nautilus/val_ext.hpp>
#include <type_traits>

namespace nautilus {

/// Returns the SIMD register width in bytes for the current CPU, detected at runtime.
/// Uses cpuid on x86, feature registers on ARM. Result is cached after first call.
/// Possible return values: 16 (SSE2/NEON), 32 (AVX/AVX2), 64 (AVX-512).
/// If an override has been set via SetSimdWidth(), returns that value instead.
size_t RuntimeSimdWidth();

/// Override the SIMD width returned by RuntimeSimdWidth().
/// Accepts 16, 32, or 64. Useful for testing with a fixed lane count
/// independent of the host CPU's actual SIMD capabilities.
void SetSimdWidth(size_t widthInBytes);

/// Clear any override set by SetSimdWidth(), reverting to hardware detection.
void ResetSimdWidth();

/// Fixed-size SIMD storage (internal). It promises the alignment of an element only: the operand of an operation may be
/// any memory of the program, such as a stack slot that a front end copied a vector to.
template <typename T, size_t N>
struct vector_data {
	static_assert(std::is_arithmetic_v<T>, "T must be an arithmetic type");
	static_assert((N & (N - 1)) == 0, "N must be a power of 2");
	static_assert(N >= 2, "N must be at least 2");
	T data[N];
};

/// Type tag representing a SIMD vector of type T.
/// The lane count is determined at runtime from CPU capabilities.
/// Use as val<vec<float>>, val<vec<int32_t>>, etc.
///
/// A `val<vec<T>>` is a value like every other `val`: it lives as long as the object, on every backend (docs/simd.md).
template <typename T>
struct vec {
	static_assert(std::is_arithmetic_v<T>, "T must be an arithmetic type");
	using element_type = T;

	/// Maximum possible lane count (AVX-512). Useful for stack array sizing.
	static constexpr size_t max_lanes = 64 / sizeof(T);

	/// Returns the optimal lane count for type T on the current CPU (detected at runtime).
	static size_t Lanes() {
		return RuntimeSimdWidth() / sizeof(T);
	}
};

// ============================================================================
// detail — the traced operations, defined in vector.cpp for every lane type.
// Each records one instruction of the extension type `simd.vec<T,N>` with the
// lane count of this CPU.
// ============================================================================

namespace detail {

/// A vector value; its in-memory representation has room for the widest instance.
template <typename T>
using VecValue = ext::ExtensionValue<vector_data<T, vec<T>::max_lanes>>;

template <typename T>
VecValue<T> vec_add(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_sub(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_mul(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_min(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_max(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_eq(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_ne(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_lt(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_le(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_gt(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_ge(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_and(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_or(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_xor(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_abs(const VecValue<T>& a);
template <typename T>
VecValue<T> vec_neg(const VecValue<T>& a);
template <typename T>
VecValue<T> vec_blend(const VecValue<T>& mask, const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_load(const val<const T*>& ptr);
template <typename T>
VecValue<T> vec_broadcast(const val<T>& scalar);
template <typename T>
VecValue<T> vec_gather(const val<const T*>& base, const val<const int32_t*>& indices);
template <typename T>
VecValue<T> vec_insert(const VecValue<T>& v, const val<T>& value, const val<int32_t>& lane);
template <typename T>
val<T> vec_reduce_add(const VecValue<T>& a);
template <typename T>
val<T> vec_reduce_min(const VecValue<T>& a);
template <typename T>
val<T> vec_reduce_max(const VecValue<T>& a);
template <typename T>
val<T> vec_extract(const VecValue<T>& v, const val<int32_t>& lane);
template <typename T>
void vec_store(const val<T*>& ptr, const VecValue<T>& v);
template <typename T>
void vec_scatter(const val<T*>& base, const val<const int32_t*>& indices, const VecValue<T>& data);
template <typename T>
val<int32_t> vec_compress_store(const val<T*>& dst, const VecValue<T>& mask, const VecValue<T>& data);
template <typename T>
VecValue<T> vec_div(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_shuffle(const VecValue<T>& a, const VecValue<T>& b, const int32_t* lanes);
/// The value at an address aligned to the size of the vector.
template <typename T>
VecValue<T> vec_at(const val<typename VecValue<T>::data_type*>& ptr);
template <typename T>
VecValue<T> vec_fma(const VecValue<T>& a, const VecValue<T>& b, const VecValue<T>& c);
template <typename T>
VecValue<T> vec_shl(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_shr(const VecValue<T>& a, const VecValue<T>& b);
template <typename T>
VecValue<T> vec_lshr(const VecValue<T>& a, const VecValue<T>& b);

} // namespace detail

// ============================================================================
// val<vec<T>> — SIMD vector specialization of val<T>.
//
// The lane count is detected at runtime from CPU capabilities.
// Integrates with the Nautilus tracing and compilation pipeline.
//
// Usage:
//   auto v = val<vec<float>>::Load(ptr);
//   auto w = val<vec<float>>::Load(ptr2);
//   auto r = v + w;
//   r.Store(out);
//   val<float> sum = r.ReduceAdd();
// ============================================================================

template <typename T>
class val<vec<T>> {
	using max_data_type = vector_data<T, vec<T>::max_lanes>;
	using ptr_type = val<max_data_type*>;

public:
	using raw_type = vec<T>;
	using element_type = T;

	/// Returns the lane count for the current CPU (runtime value).
	static size_t Lanes() {
		return vec<T>::Lanes();
	}

	/// The vector at `ptr`, which has to be aligned to the size of the vector; `Load` takes any pointer to elements.
	explicit val(ptr_type ptr) : value_(detail::vec_at<T>(ptr)) {
	}
	/// Wraps the result of an operation.
	explicit val(detail::VecValue<T> value) : value_(std::move(value)) {
	}

	/// The address of a copy of the lanes in memory: a stack slot of the traced function, or the storage of this object
	/// outside a trace (valid as long as the object is). For advanced use.
	ptr_type Data() const {
		return value_.address();
	}
	/// The value as an operand of the operations in `detail`.
	const detail::VecValue<T>& Value() const {
		return value_;
	}

	// -- Load / Store --------------------------------------------------------

	/// Load a vector from contiguous memory.
	static val Load(val<const T*> ptr) {
		return val(detail::vec_load<T>(ptr));
	}

	/// Store this vector to contiguous memory.
	void Store(val<T*> ptr) const {
		detail::vec_store<T>(ptr, value_);
	}

	/// Broadcast a scalar value to all lanes.
	static val Broadcast(val<T> scalar) {
		return val(detail::vec_broadcast<T>(scalar));
	}

	/// Gather: load elements from non-contiguous memory locations.
	/// Loads base[indices[0]], base[indices[1]], ..., base[indices[N-1]].
	template <typename IdxT = int32_t>
	static val Gather(val<const T*> base, val<const IdxT*> indices) {
		static_assert(std::is_same_v<IdxT, int32_t>, "Index type must be int32_t");
		return val(detail::vec_gather<T>(base, indices));
	}

	/// Scatter: store elements to non-contiguous memory locations.
	/// Stores lane i to base[indices[i]].
	template <typename IdxT = int32_t>
	void Scatter(val<T*> base, val<const IdxT*> indices) const {
		static_assert(std::is_same_v<IdxT, int32_t>, "Index type must be int32_t");
		detail::vec_scatter<T>(base, indices, value_);
	}

	/// Compress-store: write only the lanes whose mask bit is set, packed
	/// contiguously starting at dst, and return the number of elements written
	/// (the popcount of the mask). A lane is active when its mask element is
	/// non-zero — pass a mask produced by a comparison (operator<, ==, ...).
	/// This is the core primitive for stream compaction / filtering and lowers
	/// to llvm.masked.compressstore (AVX-512 vcompressps/vpcompressd) on the
	/// MLIR backend.
	val<int32_t> CompressStore(val<T*> dst, val<vec<T>> mask) const {
		return detail::vec_compress_store<T>(dst, mask.value_, value_);
	}

	/// Two-source shuffle: lane i of the result is lane idx[i] of the concatenation (a, b), i.e.
	/// a[idx[i]] for idx[i] < Lanes(), else b[idx[i] - Lanes()]. `idx` is a host table of at least
	/// Lanes() entries in [0, 2 * Lanes()); it is read while the function is traced and becomes a
	/// constant of the operation (the mask of an LLVM shufflevector on the MLIR backend: vpermt2d /
	/// tbl). With the 0.3 tracer the compiled code reads it, and it must stay valid.
	static val Shuffle(val a, val b, const int32_t* idx) {
		return val(detail::vec_shuffle<T>(a.value_, b.value_, idx));
	}

	// -- Lane access ---------------------------------------------------------

	/// Extract a single lane by index, which is taken modulo the lane count.
	val<T> Get(val<int32_t> idx) const {
		return detail::vec_extract<T>(value_, idx);
	}

	/// Return a new vector with one lane replaced; the index is taken modulo the lane count.
	val Set(val<int32_t> idx, val<T> value) const {
		return val(detail::vec_insert<T>(value_, value, idx));
	}

	// -- Unary operations ----------------------------------------------------

	/// Element-wise absolute value.
	val Abs() const {
		return val(detail::vec_abs<T>(value_));
	}

	// -- Reductions (return scalar val<T>) -----------------------------------

	/// Sum all lanes.
	val<T> ReduceAdd() const {
		return detail::vec_reduce_add<T>(value_);
	}

	/// Minimum across all lanes.
	val<T> ReduceMin() const {
		return detail::vec_reduce_min<T>(value_);
	}

	/// Maximum across all lanes.
	val<T> ReduceMax() const {
		return detail::vec_reduce_max<T>(value_);
	}

	// -- Arithmetic operators ------------------------------------------------

	friend val operator+(const val& a, const val& b) {
		return val(detail::vec_add<T>(a.value_, b.value_));
	}
	friend val operator-(const val& a, const val& b) {
		return val(detail::vec_sub<T>(a.value_, b.value_));
	}
	friend val operator*(const val& a, const val& b) {
		return val(detail::vec_mul<T>(a.value_, b.value_));
	}
	friend val operator/(const val& a, const val& b) {
		return val(detail::vec_div<T>(a.value_, b.value_));
	}
	friend val operator-(const val& a) {
		return val(detail::vec_neg<T>(a.value_));
	}

	// -- Compound assignment -------------------------------------------------

	val& operator+=(const val& other) {
		*this = *this + other;
		return *this;
	}
	val& operator-=(const val& other) {
		*this = *this - other;
		return *this;
	}
	val& operator*=(const val& other) {
		*this = *this * other;
		return *this;
	}
	val& operator/=(const val& other) {
		*this = *this / other;
		return *this;
	}

	// -- Comparison operators (return element-wise mask vectors) --------------

	friend val operator==(const val& a, const val& b) {
		return val(detail::vec_eq<T>(a.value_, b.value_));
	}
	friend val operator!=(const val& a, const val& b) {
		return val(detail::vec_ne<T>(a.value_, b.value_));
	}
	friend val operator<(const val& a, const val& b) {
		return val(detail::vec_lt<T>(a.value_, b.value_));
	}
	friend val operator<=(const val& a, const val& b) {
		return val(detail::vec_le<T>(a.value_, b.value_));
	}
	friend val operator>(const val& a, const val& b) {
		return val(detail::vec_gt<T>(a.value_, b.value_));
	}
	friend val operator>=(const val& a, const val& b) {
		return val(detail::vec_ge<T>(a.value_, b.value_));
	}

	// -- Bitwise operators ---------------------------------------------------

	friend val operator&(const val& a, const val& b) {
		return val(detail::vec_and<T>(a.value_, b.value_));
	}
	friend val operator|(const val& a, const val& b) {
		return val(detail::vec_or<T>(a.value_, b.value_));
	}
	friend val operator^(const val& a, const val& b) {
		return val(detail::vec_xor<T>(a.value_, b.value_));
	}

	// -- Shift operators (integer types only) --------------------------------

	friend val operator<<(const val& a, const val& b)
	    requires std::is_integral_v<T>
	{
		return val(detail::vec_shl<T>(a.value_, b.value_));
	}

	/// Logical (zero-filling) right shift by per-lane amounts; `>>` is arithmetic for signed lanes.
	val ShrLogical(const val& b) const
	    requires std::is_integral_v<T>
	{
		return val(detail::vec_lshr<T>(value_, b.value_));
	}

	friend val operator>>(const val& a, const val& b)
	    requires std::is_integral_v<T>
	{
		return val(detail::vec_shr<T>(a.value_, b.value_));
	}

	val& operator<<=(const val& other)
	    requires std::is_integral_v<T>
	{
		*this = *this << other;
		return *this;
	}

	val& operator>>=(const val& other)
	    requires std::is_integral_v<T>
	{
		*this = *this >> other;
		return *this;
	}

private:
	detail::VecValue<T> value_;
};

// ============================================================================
// Top-level convenience functions
// ============================================================================

/// Element-wise minimum.
template <typename T>
val<vec<T>> Min(val<vec<T>> a, val<vec<T>> b) {
	return val<vec<T>>(detail::vec_min<T>(a.Value(), b.Value()));
}

/// Element-wise maximum.
template <typename T>
val<vec<T>> Max(val<vec<T>> a, val<vec<T>> b) {
	return val<vec<T>>(detail::vec_max<T>(a.Value(), b.Value()));
}

/// Fused multiply-add: a * b + c.
template <typename T>
val<vec<T>> Fma(val<vec<T>> a, val<vec<T>> b, val<vec<T>> c) {
	return val<vec<T>>(detail::vec_fma<T>(a.Value(), b.Value(), c.Value()));
}

/// Select elements: where mask bits are set take a, otherwise take b.
template <typename T>
val<vec<T>> Blend(val<vec<T>> mask, val<vec<T>> a, val<vec<T>> b) {
	return val<vec<T>>(detail::vec_blend<T>(mask.Value(), a.Value(), b.Value()));
}

// ============================================================================
// Convenience alias
// ============================================================================

/// Vector<T> is val<vec<T>> with hardware-auto-detected lane width.
template <typename T>
using Vector = val<vec<T>>;

// ============================================================================
// Convenience free function
// ============================================================================

/// Load a vector from contiguous memory (shorthand for Vector<T>::Load).
template <typename T>
Vector<T> vector_load(val<const T*> ptr) {
	return Vector<T>::Load(ptr);
}

} // namespace nautilus
