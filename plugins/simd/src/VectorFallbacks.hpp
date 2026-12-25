#pragma once

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <nautilus/exceptions/ArithmeticException.hpp>
#include <nautilus/vector.hpp>
#include <type_traits>

// The methods of `val<vec<T>>` as portable C++. They define what the methods compute: vector.cpp calls them outside of
// a trace, and the 0.3 tracer, whose IR has no vectors, records calls of them. Compiled code has the operations of
// vector/VectorOps.hpp instead and gives the same bits, apart from the sign and the payload of a NaN.

namespace nautilus::simd {

/// The integer that holds the bits of a lane.
template <class T>
using LaneBits = std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>;

/// The fallbacks for N lanes, in the pointer convention of 04-extensions.md §3.3: `out` does not alias an operand.
/// Operands and results are aligned as `vector_data` is, the pointers of the memory operations as `T` is.
template <class T, size_t N>
struct Fallbacks {
	using V = vector_data<T, N>;
	using Bits = LaneBits<T>;

	static void load(V* out, const T* ptr) {
		std::memcpy(out, ptr, sizeof(V));
	}
	static void store(T* ptr, const V* v) {
		std::memcpy(ptr, v, sizeof(V));
	}

	static void add(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return wrapping(a->data[i], b->data[i], [](auto x, auto y) { return x + y; }); });
	}
	static void sub(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return wrapping(a->data[i], b->data[i], [](auto x, auto y) { return x - y; }); });
	}
	static void mul(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return wrapping(a->data[i], b->data[i], [](auto x, auto y) { return x * y; }); });
	}
	/// IEEE for floating-point lanes. For integer lanes a zero divisor, and the minimum divided by -1, throw
	/// ArithmeticException like the checked `div` of the core (06 §4, D10).
	static void div(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) {
			if constexpr (std::is_integral_v<T>) {
				if (b->data[i] == 0 || (std::is_signed_v<T> && b->data[i] == static_cast<T>(-1) &&
				                        a->data[i] == std::numeric_limits<T>::min())) {
					throw ArithmeticException("integer division or remainder by zero, or the minimum divided by -1");
				}
			}
			return static_cast<T>(a->data[i] / b->data[i]);
		});
	}
	static void min(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return std::min(a->data[i], b->data[i]); });
	}
	static void max(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return std::max(a->data[i], b->data[i]); });
	}
	static void abs(V* out, const V* a) {
		eachLane(out, [&](size_t i) {
			if constexpr (std::is_floating_point_v<T>) {
				return std::abs(a->data[i]);
			} else {
				return std::is_signed_v<T> && a->data[i] < 0 ? fromBits(Bits {0} - bits(a->data[i])) : a->data[i];
			}
		});
	}
	static void neg(V* out, const V* a) {
		eachLane(out, [&](size_t i) {
			if constexpr (std::is_floating_point_v<T>) {
				return -a->data[i];
			} else {
				return fromBits(Bits {0} - bits(a->data[i]));
			}
		});
	}
	/// Rounded once; for floating-point lanes only.
	static void fma(V* out, const V* a, const V* b, const V* c) {
		eachLane(out, [&](size_t i) {
			if constexpr (std::is_floating_point_v<T>) {
				return std::fma(a->data[i], b->data[i], c->data[i]);
			} else {
				return a->data[i];
			}
		});
	}

	static T reduceAdd(const V* a) {
		return reduce(a, [](T x, T y) { return wrapping(x, y, [](auto p, auto q) { return p + q; }); });
	}
	static T reduceMin(const V* a) {
		return reduce(a, [](T x, T y) { return std::min(x, y); });
	}
	static T reduceMax(const V* a) {
		return reduce(a, [](T x, T y) { return std::max(x, y); });
	}

	static void eq(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return mask(a->data[i] == b->data[i]); });
	}
	static void ne(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return mask(a->data[i] != b->data[i]); });
	}
	static void lt(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return mask(a->data[i] < b->data[i]); });
	}
	static void le(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return mask(a->data[i] <= b->data[i]); });
	}
	static void gt(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return mask(a->data[i] > b->data[i]); });
	}
	static void ge(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return mask(a->data[i] >= b->data[i]); });
	}
	/// Lane i of `a` where any bit of lane i of `mask` is set (so also for a negative zero), else of `b`.
	static void blend(V* out, const V* mask, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return isActive(mask->data[i]) ? a->data[i] : b->data[i]; });
	}

	static void bitAnd(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return fromBits(bits(a->data[i]) & bits(b->data[i])); });
	}
	static void bitOr(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return fromBits(bits(a->data[i]) | bits(b->data[i])); });
	}
	static void bitXor(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return fromBits(bits(a->data[i]) ^ bits(b->data[i])); });
	}
	/// Shift amounts count modulo the lane width, as for the scalar shifts of the core.
	static void shl(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return fromBits(bits(a->data[i]) << amount(b->data[i])); });
	}
	/// Arithmetic for signed lanes.
	static void shr(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) {
			if constexpr (std::is_integral_v<T>) {
				return static_cast<T>(a->data[i] >> amount(b->data[i]));
			} else {
				return a->data[i]; // `val<vec<T>>` has shifts of integers only
			}
		});
	}
	static void lshr(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return fromBits(bits(a->data[i]) >> amount(b->data[i])); });
	}

	static void broadcast(V* out, T scalar) {
		eachLane(out, [&](size_t) { return scalar; });
	}
	/// A lane number counts modulo the number of lanes.
	static T extract(const V* v, int32_t lane) {
		return v->data[static_cast<uint32_t>(lane) & (N - 1)];
	}
	static void insert(V* out, const V* v, T value, int32_t lane) {
		*out = *v;
		out->data[static_cast<uint32_t>(lane) & (N - 1)] = value;
	}
	/// Lane i of the result is lane `lanes[i]` of the concatenation (a, b), modulo its number of lanes.
	static void shuffle(V* out, const V* a, const V* b, const int32_t* lanes) {
		eachLane(out, [&](size_t i) {
			const auto lane = static_cast<uint32_t>(lanes[i]) & (2 * N - 1);
			return lane < N ? a->data[lane] : b->data[lane - N];
		});
	}

	static void gather(V* out, const T* base, const int32_t* indices) {
		eachLane(out, [&](size_t i) { return base[indices[i]]; });
	}
	/// Lane by lane: the last one stays if an index occurs twice. The indices are read before the first store.
	static void scatter(T* base, const int32_t* indices, const V* data) {
		int32_t at[N];
		std::copy_n(indices, N, at);
		for (size_t i = 0; i < N; ++i) {
			base[at[i]] = data->data[i];
		}
	}
	/// Writes the active lanes contiguously at `dst` and returns their number.
	static int32_t compressStore(T* dst, const V* mask, const V* data) {
		int32_t count = 0;
		for (size_t i = 0; i < N; ++i) {
			if (isActive(mask->data[i])) {
				dst[count++] = data->data[i];
			}
		}
		return count;
	}

private:
	static Bits bits(T lane) {
		return std::bit_cast<Bits>(lane);
	}
	static T fromBits(Bits lane) {
		return std::bit_cast<T>(lane);
	}
	static Bits amount(T shift) {
		return bits(shift) & (sizeof(T) * 8 - 1);
	}
	static bool isActive(T lane) {
		return bits(lane) != 0;
	}
	static T mask(bool set) {
		return fromBits(set ? ~Bits {0} : Bits {0});
	}
	template <class F>
	static void eachLane(V* out, F&& lane) {
		for (size_t i = 0; i < N; ++i) {
			out->data[i] = lane(i);
		}
	}
	/// Integer lanes wrap: signed overflow would be undefined in C++.
	template <class F>
	static T wrapping(T a, T b, F&& op) {
		if constexpr (std::is_integral_v<T>) {
			return fromBits(op(bits(a), bits(b)));
		} else {
			return op(a, b);
		}
	}
	/// Half by half, as `simd.reduce`: lane k with lane k + N / 2, and so on.
	template <class F>
	static T reduce(const V* a, F&& op) {
		V left = *a;
		for (size_t half = N / 2; half != 0; half /= 2) {
			for (size_t k = 0; k < half; ++k) {
				left.data[k] = op(left.data[k], left.data[k + half]);
			}
		}
		return left.data[0];
	}
};

} // namespace nautilus::simd
