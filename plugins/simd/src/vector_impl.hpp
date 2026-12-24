#pragma once

#include "nautilus/extensions/ExtensionRegistry.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <nautilus/val_ext.hpp>
#include <nautilus/vector.hpp>
#include <type_traits>

// The types `simd.vec<T,N>` and their operations (docs/plans/nautilus-0.4/04-extensions.md §3.2, §4): the native
// fallbacks, which define the semantics and which the backends' handlers are keyed by, and the table the front end in
// vector.cpp records with. There is one operation per type instance, `simd.add_f32x4`.

namespace nautilus::simd {

/// The integer that holds the bits of a lane.
template <class T>
using LaneBits = std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>;
/// The element type of the lane indices of a shuffle: an integer of the lane's width, so that the indices are a
/// constant of the registered type `simd.vec<i32,N>` or `simd.vec<i64,N>`.
template <class T>
using LaneIndex = std::conditional_t<sizeof(T) == 4, int32_t, int64_t>;

template <class To, class From>
To bitsAs(From from) {
	static_assert(sizeof(To) == sizeof(From));
	To to;
	std::memcpy(&to, &from, sizeof(to));
	return to;
}

/// The fallbacks, in the pointer convention of 04 §3.3: `out` does not alias an operand. Vector operands and results
/// are aligned as `vector_data` is; the pointers of the memory operations are aligned as `T` is.
template <class T, size_t N>
struct Fallbacks {
	using V = vector_data<T, N>;
	using Bits = LaneBits<T>;
	using I = LaneIndex<T>;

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
	/// D10 (06 §4): IEEE for floating-point lanes; for integer lanes a zero divisor, and the minimum divided by -1,
	/// throw ArithmeticException like the checked `div` of the core instead of trapping.
	static void div(V* out, const V* a, const V* b);
	static void min(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return std::min(a->data[i], b->data[i]); });
	}
	static void max(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return std::max(a->data[i], b->data[i]); });
	}
	static void abs(V* out, const V* a) {
		eachLane(out, [&](size_t i) {
			if constexpr (std::is_integral_v<T>) {
				return a->data[i] < 0 ? static_cast<T>(-static_cast<Bits>(a->data[i])) : a->data[i];
			} else {
				return std::abs(a->data[i]);
			}
		});
	}
	static void neg(V* out, const V* a) {
		eachLane(out, [&](size_t i) {
			if constexpr (std::is_integral_v<T>) {
				return static_cast<T>(-static_cast<Bits>(a->data[i]));
			} else {
				return -a->data[i];
			}
		});
	}
	static void fma(V* out, const V* a, const V* b, const V* c) {
		eachLane(out, [&](size_t i) {
			if constexpr (std::is_floating_point_v<T>) {
				return std::fma(a->data[i], b->data[i], c->data[i]);
			} else {
				return T(0); // not registered
			}
		});
	}

	static T reduceAdd(const V* a) {
		T sum = T(0);
		for (size_t i = 0; i < N; ++i) {
			sum = wrapping(sum, a->data[i], [](auto x, auto y) { return x + y; });
		}
		return sum;
	}
	static T reduceMin(const V* a) {
		return accumulateLanes(a, [](T x, T y) { return std::min(x, y); });
	}
	static T reduceMax(const V* a) {
		return accumulateLanes(a, [](T x, T y) { return std::max(x, y); });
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
	/// Lane i of `a` where lane i of `mask` is not zero, else of `b`.
	static void blend(V* out, const V* mask, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return isActive(mask->data[i]) ? a->data[i] : b->data[i]; });
	}

	static void bitAnd(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return bitwise(a->data[i], b->data[i], [](Bits x, Bits y) { return x & y; }); });
	}
	static void bitOr(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return bitwise(a->data[i], b->data[i], [](Bits x, Bits y) { return x | y; }); });
	}
	static void bitXor(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) { return bitwise(a->data[i], b->data[i], [](Bits x, Bits y) { return x ^ y; }); });
	}
	/// Shift amounts are masked to the lane width (D10: `amount & (width - 1)`), as for the scalar shifts of the core.
	static void shl(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) {
			return bitwise(a->data[i], b->data[i], [](Bits x, Bits y) { return x << amount(y); });
		});
	}
	/// Arithmetic: the lane types are signed.
	static void shr(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) {
			if constexpr (std::is_integral_v<T>) {
				return static_cast<T>(a->data[i] >> amount(static_cast<Bits>(b->data[i])));
			} else {
				return T(0); // not registered
			}
		});
	}
	static void lshr(V* out, const V* a, const V* b) {
		eachLane(out, [&](size_t i) {
			return bitwise(a->data[i], b->data[i], [](Bits x, Bits y) { return x >> amount(y); });
		});
	}

	static void broadcast(V* out, T scalar) {
		eachLane(out, [&](size_t) { return scalar; });
	}
	/// A lane number is taken modulo the lane count, so that the operations are pure: they never read or write outside
	/// their operands, whatever the number is, and the optimizer may move them.
	static T extract(const V* v, int32_t lane) {
		return v->data[static_cast<uint32_t>(lane) & (N - 1)];
	}
	static void insert(V* out, const V* v, T value, int32_t lane) {
		*out = *v;
		out->data[static_cast<uint32_t>(lane) & (N - 1)] = value;
	}
	/// Lane i of the result is lane `lanes[i]` of the concatenation (a, b), modulo its lane count.
	static void shuffle(V* out, const V* a, const V* b, const vector_data<I, N>* lanes) {
		eachLane(out, [&](size_t i) {
			const auto lane = static_cast<size_t>(lanes->data[i]) & (2 * N - 1);
			return lane < N ? a->data[lane] : b->data[lane - N];
		});
	}
	/// The same with the caller's table: what the 0.3 tracer calls, whose IR has no constants of a vector type.
	static void shuffleTable(V* out, const V* a, const V* b, const int32_t* lanes) {
		eachLane(out, [&](size_t i) {
			const auto lane = static_cast<size_t>(lanes[i]) & (2 * N - 1);
			return lane < N ? a->data[lane] : b->data[lane - N];
		});
	}

	static void gather(V* out, const T* base, const int32_t* indices) {
		eachLane(out, [&](size_t i) { return base[indices[i]]; });
	}
	static void scatter(T* base, const int32_t* indices, const V* data) {
		for (size_t i = 0; i < N; ++i) {
			base[indices[i]] = data->data[i];
		}
	}
	/// Writes the lanes whose mask element is not zero contiguously at `dst` and returns their number.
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
	/// A lane of a mask is active if any bit is set, so also for a negative zero.
	static bool isActive(T lane) {
		return std::bit_cast<Bits>(lane) != 0;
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
			return static_cast<T>(op(static_cast<Bits>(a), static_cast<Bits>(b)));
		} else {
			return op(a, b);
		}
	}
	template <class F>
	static T bitwise(T a, T b, F&& op) {
		return bitsAs<T>(static_cast<Bits>(op(bitsAs<Bits>(a), bitsAs<Bits>(b))));
	}
	static Bits amount(Bits shift) {
		return shift & (sizeof(T) * 8 - 1);
	}
	static T mask(bool set) {
		return bitsAs<T>(set ? ~Bits {0} : Bits {0});
	}
	template <class F>
	static T accumulateLanes(const V* a, F&& op) {
		T result = a->data[0];
		for (size_t i = 1; i < N; ++i) {
			result = op(result, a->data[i]);
		}
		return result;
	}
};

/// The operations of `simd.vec<T,N>`.
template <class T, size_t N>
struct Operations {
	using V = vector_data<T, N>;
	using Unary = ext::Operation<void, V*, const V*>;
	using Binary = ext::Operation<void, V*, const V*, const V*>;
	using Ternary = ext::Operation<void, V*, const V*, const V*, const V*>;
	using Reduction = ext::Operation<T, const V*>;
	using Shuffle = ext::Operation<void, V*, const V*, const V*, const vector_data<LaneIndex<T>, N>*>;

	uint8_t type = 0;
	ext::Operation<void, V*, const T*> load {};
	ext::Operation<void, T*, const V*> store {};
	/// `div` is an operation for floating-point lanes only; the integer one throws and is an intrinsic.
	Binary add {}, sub {}, mul {}, div {}, min {}, max {}, eq {}, ne {}, lt {}, le {}, gt {}, ge {};
	Binary bitAnd {}, bitOr {}, bitXor {}, shl {}, shr {}, lshr {};
	Unary abs {}, neg {};
	Ternary fma {}, blend {};
	Reduction reduceAdd {}, reduceMin {}, reduceMax {};
	ext::Operation<void, V*, T> broadcast {};
	ext::Operation<T, const V*, int32_t> extract {};
	ext::Operation<void, V*, const V*, T, int32_t> insert {};
	Shuffle shuffle {};
	ext::Operation<void, V*, const T*, const int32_t*> gather {};
	ext::Operation<void, T*, const int32_t*, const V*> scatter {};
	ext::Operation<int32_t, T*, const V*, const V*> compressStore {};
};

/// The registered operations of an instance. The first call registers them, which has to happen before the registry
/// freezes: a static of vector.cpp makes it for all instances.
template <class T, size_t N>
const Operations<T, N>& operations();

/// `simd.copy<bytes>`: copies a vector between two slots (`TypeInfo::copyIntrinsic`).
template <size_t Bytes>
void copyVector(void* to, const void* from) {
	std::memcpy(to, from, Bytes);
}

} // namespace nautilus::simd
