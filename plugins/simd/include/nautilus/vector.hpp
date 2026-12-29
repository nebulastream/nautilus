#pragma once

#include <concepts>
#include <cstddef>
#include <cstdint>
#include <nautilus/simd/plugin.hpp>
#include <nautilus/val.hpp>
#include <nautilus/val_ext.hpp>
#include <type_traits>
#include <utility>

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

/// Fixed-size aligned SIMD storage: the lanes of a vector in memory.
///
/// A `val<vec<T>>` has room for the widest vector, and the fallbacks access its first lanes as a vector_data of fewer.
/// These are different types, so without may_alias the compiler could assume that such a store does not change the val:
/// GCC dropped that of Set().
template <typename T, size_t N>
struct [[gnu::may_alias]] alignas(sizeof(T) * N) vector_data {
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

namespace detail {

/// The element types with vectors.
template <typename T>
concept VectorElement = std::same_as<T, float> || std::same_as<T, double> || std::same_as<T, int32_t> ||
                        std::same_as<T, int64_t> || std::same_as<T, uint32_t> || std::same_as<T, uint64_t>;

/// The value of a vector; its form in memory has room for the widest instance.
template <typename T>
using VecValue = ext::ExtensionValue<vector_data<T, vec<T>::max_lanes>>;

/// The operations on two vectors, lane by lane.
enum class VectorBinary : uint8_t { Add, Sub, Mul, Div, Min, Max, And, Or, Xor, Shl, Shr, ShrLogical };
enum class VectorCompare : uint8_t { Eq, Ne, Lt, Le, Gt, Ge };
enum class VectorReduce : uint8_t { Add, Min, Max };

} // namespace detail

// ============================================================================
// val<vec<T>> — SIMD vector specialization of val<T>.
//
// The lane count is detected at runtime from CPU capabilities. In a trace each
// method records the vector operations of the plugin (docs/simd.md), the same
// that the loop vectorizer writes; without a tracer it computes the lanes in C++.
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
	static_assert(detail::VectorElement<T>, "vectors have lanes of float, double or 32- and 64-bit integers");
	using Binary = detail::VectorBinary;
	using Compare = detail::VectorCompare;
	using Value = detail::VecValue<T>;
	using ptr_type = val<typename Value::data_type*>;

public:
	using raw_type = vec<T>;
	using element_type = T;

	/// Returns the lane count for the current CPU (runtime value).
	static size_t Lanes() {
		return vec<T>::Lanes();
	}

	/// The vector at `ptr`, as `Load` of its first lane.
	explicit val(ptr_type ptr);

	/// The address of a copy of the lanes in memory: a stack slot of the traced function, or the storage of this object
	/// outside a trace (valid as long as the object is). For advanced use.
	ptr_type Data() const;

	// -- Load / Store --------------------------------------------------------

	/// Load a vector from contiguous memory.
	static val Load(val<const T*> ptr);

	/// Store this vector to contiguous memory.
	void Store(val<T*> ptr) const;

	/// Broadcast a scalar value to all lanes.
	static val Broadcast(val<T> scalar);

	/// Gather: load elements from non-contiguous memory locations.
	/// Loads base[indices[0]], base[indices[1]], ..., base[indices[N-1]].
	template <typename IdxT = int32_t>
	static val Gather(val<const T*> base, val<const IdxT*> indices) {
		static_assert(std::is_same_v<IdxT, int32_t>, "Index type must be int32_t");
		return gather(base, indices);
	}

	/// Scatter: store elements to non-contiguous memory locations.
	/// Stores lane i to base[indices[i]], lane by lane: the last one stays if an index occurs twice.
	template <typename IdxT = int32_t>
	void Scatter(val<T*> base, val<const IdxT*> indices) const {
		static_assert(std::is_same_v<IdxT, int32_t>, "Index type must be int32_t");
		scatter(base, indices);
	}

	/// Compress-store: write only the lanes whose mask bit is set, packed
	/// contiguously starting at dst, and return the number of elements written
	/// (the popcount of the mask). A lane is active when its mask element is
	/// non-zero — pass a mask produced by a comparison (operator<, ==, ...).
	/// This is the core primitive for stream compaction / filtering.
	val<int32_t> CompressStore(val<T*> dst, const val& mask) const;

	/// Padded compress-store: as CompressStore, but it may write all Lanes() elements at dst; the ones past the
	/// returned count are unspecified, so dst must have room for Lanes() elements. Stream compaction into a buffer
	/// with that much slack (selecting row ids in place, where the write position never passes the read position)
	/// can use it where a masked store is slow or missing: the packed lanes are stored as one vector.
	val<int32_t> CompressStorePadded(val<T*> dst, const val& mask) const;

	/// Two-source shuffle: lane i of the result is lane idx[i] of the concatenation (a, b), i.e.
	/// a[idx[i]] for idx[i] < Lanes(), else b[idx[i] - Lanes()]. `idx` is a host table of at least
	/// Lanes() entries in [0, 2 * Lanes()); it is read during the call, and the lanes are constants of the
	/// compiled code.
	static val Shuffle(const val& a, const val& b, const int32_t* idx);

	// -- Lane access ---------------------------------------------------------

	/// Extract a single lane by index, which is taken modulo the lane count. An index that is known when the code is
	/// traced costs less than one of the running code.
	template <std::integral I>
	val<T> Get(I idx) const {
		return get(static_cast<uint32_t>(static_cast<size_t>(idx) % Lanes()));
	}
	val<T> Get(val<int32_t> idx) const;

	/// Return a new vector with one lane replaced; the index as for Get.
	template <std::integral I>
	val Set(I idx, val<T> value) const {
		return set(static_cast<uint32_t>(static_cast<size_t>(idx) % Lanes()), value);
	}
	val Set(val<int32_t> idx, val<T> value) const;

	// -- Unary operations ----------------------------------------------------

	/// Element-wise absolute value; the smallest integer stays itself.
	val Abs() const;

	// -- Reductions (return scalar val<T>) -----------------------------------
	// Floats are joined half by half on every backend: lane k with lane k + Lanes() / 2, and so on.

	/// Sum all lanes.
	val<T> ReduceAdd() const {
		return reduce(detail::VectorReduce::Add);
	}

	/// Minimum across all lanes.
	val<T> ReduceMin() const {
		return reduce(detail::VectorReduce::Min);
	}

	/// Maximum across all lanes.
	val<T> ReduceMax() const {
		return reduce(detail::VectorReduce::Max);
	}

	// -- Arithmetic operators ------------------------------------------------

	friend val operator+(const val& a, const val& b) {
		return binary(Binary::Add, a, b);
	}
	friend val operator-(const val& a, const val& b) {
		return binary(Binary::Sub, a, b);
	}
	friend val operator*(const val& a, const val& b) {
		return binary(Binary::Mul, a, b);
	}
	/// Integer lanes: a zero divisor, and the minimum divided by -1, throw ArithmeticException.
	friend val operator/(const val& a, const val& b) {
		return binary(Binary::Div, a, b);
	}
	friend val operator-(const val& a) {
		return a.negated();
	}

	// -- Compound assignment -------------------------------------------------

	val& operator+=(const val& other) {
		return *this = *this + other;
	}
	val& operator-=(const val& other) {
		return *this = *this - other;
	}
	val& operator*=(const val& other) {
		return *this = *this * other;
	}
	val& operator/=(const val& other) {
		return *this = *this / other;
	}

	// -- Comparison operators (return element-wise mask vectors) --------------

	friend val operator==(const val& a, const val& b) {
		return compare(Compare::Eq, a, b);
	}
	friend val operator!=(const val& a, const val& b) {
		return compare(Compare::Ne, a, b);
	}
	friend val operator<(const val& a, const val& b) {
		return compare(Compare::Lt, a, b);
	}
	friend val operator<=(const val& a, const val& b) {
		return compare(Compare::Le, a, b);
	}
	friend val operator>(const val& a, const val& b) {
		return compare(Compare::Gt, a, b);
	}
	friend val operator>=(const val& a, const val& b) {
		return compare(Compare::Ge, a, b);
	}

	// -- Bitwise operators ---------------------------------------------------

	friend val operator&(const val& a, const val& b) {
		return binary(Binary::And, a, b);
	}
	friend val operator|(const val& a, const val& b) {
		return binary(Binary::Or, a, b);
	}
	friend val operator^(const val& a, const val& b) {
		return binary(Binary::Xor, a, b);
	}

	// -- Shift operators (integer types only) --------------------------------
	// The amounts count modulo the width of a lane.

	friend val operator<<(const val& a, const val& b)
	    requires std::is_integral_v<T>
	{
		return binary(Binary::Shl, a, b);
	}

	friend val operator>>(const val& a, const val& b)
	    requires std::is_integral_v<T>
	{
		return binary(Binary::Shr, a, b);
	}

	/// Logical (zero-filling) right shift by per-lane amounts; `>>` is arithmetic for signed lanes.
	val ShrLogical(const val& b) const
	    requires std::is_integral_v<T>
	{
		return binary(Binary::ShrLogical, *this, b);
	}

	val& operator<<=(const val& other)
	    requires std::is_integral_v<T>
	{
		return *this = *this << other;
	}

	val& operator>>=(const val& other)
	    requires std::is_integral_v<T>
	{
		return *this = *this >> other;
	}

	// -- What the free functions below do ------------------------------------

	static val Min(const val& a, const val& b) {
		return binary(Binary::Min, a, b);
	}
	static val Max(const val& a, const val& b) {
		return binary(Binary::Max, a, b);
	}
	static val Fma(const val& a, const val& b, const val& c)
	    requires std::is_floating_point_v<T>
	{
		return fma(a, b, c);
	}
	static val Blend(const val& mask, const val& a, const val& b);

private:
	struct Access; // the implementation (vector.cpp)

	explicit val(Value&& result) : value_(ext::Adopt {}, std::move(result)) {
	}

	Value value_;

	static val gather(val<const T*> base, val<const int32_t*> indices);
	void scatter(val<T*> base, val<const int32_t*> indices) const;
	val<T> get(uint32_t lane) const;
	val set(uint32_t lane, val<T> value) const;
	val negated() const;
	val<T> reduce(detail::VectorReduce how) const;
	static val binary(Binary op, const val& a, const val& b);
	static val compare(Compare how, const val& a, const val& b);
	static val fma(const val& a, const val& b, const val& c);
};

extern template class val<vec<float>>;
extern template class val<vec<double>>;
extern template class val<vec<int32_t>>;
extern template class val<vec<int64_t>>;
extern template class val<vec<uint32_t>>;
extern template class val<vec<uint64_t>>;

// ============================================================================
// Top-level convenience functions
// ============================================================================

/// Element-wise minimum: b where b < a, else a.
template <typename T>
val<vec<T>> Min(const val<vec<T>>& a, const val<vec<T>>& b) {
	return val<vec<T>>::Min(a, b);
}

/// Element-wise maximum: b where a < b, else a.
template <typename T>
val<vec<T>> Max(const val<vec<T>>& a, const val<vec<T>>& b) {
	return val<vec<T>>::Max(a, b);
}

/// Fused multiply-add: a * b + c, rounded once.
template <typename T>
    requires std::is_floating_point_v<T>
val<vec<T>> Fma(const val<vec<T>>& a, const val<vec<T>>& b, const val<vec<T>>& c) {
	return val<vec<T>>::Fma(a, b, c);
}

/// Select elements: a where the bits of the mask are not all zero, otherwise b.
template <typename T>
val<vec<T>> Blend(const val<vec<T>>& mask, const val<vec<T>>& a, const val<vec<T>>& b) {
	return val<vec<T>>::Blend(mask, a, b);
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
