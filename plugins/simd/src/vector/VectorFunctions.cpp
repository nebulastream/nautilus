#include "vector/VectorFunctions.hpp"
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <limits>
#include <type_traits>
#if defined(__SSE2__)
#include <emmintrin.h>
#endif

#if defined(__GNUC__)
// vectors wider than the registers are only used within a function
#pragma GCC diagnostic ignored "-Wpsabi"
#endif

namespace nautilus::simd {

namespace {

using nir::TypeId;

template <class T, uint32_t N>
struct VectorOf {
	using type __attribute__((vector_size(sizeof(T) * N))) = T;
};
template <class T, uint32_t N>
using V = typename VectorOf<T, N>::type;

template <size_t Size>
using Unsigned =
    std::conditional_t<Size == 1, uint8_t,
                       std::conditional_t<Size == 2, uint16_t, std::conditional_t<Size == 4, uint32_t, uint64_t>>>;
/// The lanes of a comparison: all bits set or none.
template <class T>
using Lane = std::make_signed_t<Unsigned<sizeof(T)>>;

template <class X>
void read(X& to, const void* from) {
	std::memcpy(&to, from, sizeof(X));
}
template <class X>
void write(void* to, const X& from) {
	std::memcpy(to, &from, sizeof(X));
}

/// Lane k of a comparison in bit k.
template <class T, uint32_t N>
uint64_t bitsOf(const V<Lane<T>, N>& on) {
	const auto bytes = __builtin_convertvector(on, V<int8_t, N>);
#if defined(__SSE2__)
	__m128i all = _mm_setzero_si128();
	std::memcpy(&all, &bytes, N);
	return static_cast<uint32_t>(_mm_movemask_epi8(all));
#else
	uint64_t bits = 0;
	for (uint32_t k = 0; k < N; ++k) {
		bits |= uint64_t(bytes[k] & 1) << k;
	}
	return bits;
#endif
}

/// The opposite: all bits of the lanes that are on.
template <class T, uint32_t N>
void lanesOf(V<Lane<T>, N>& on, uint64_t bits) {
	using U = Unsigned<sizeof(T)>;
	constexpr uint32_t WIDTH = std::numeric_limits<U>::digits;
	V<U, N> which, all;
	for (uint32_t k = 0; k < N; ++k) {
		which[k] = static_cast<U>(U {1} << (k % WIDTH));
		all[k] = static_cast<U>(bits >> (k / WIDTH * WIDTH));
	}
	on = (all & which) == which;
}

template <class T, uint32_t N>
struct Functions {
	using Vec = V<T, N>;
	using U = Unsigned<sizeof(T)>;
	using UVec = V<U, N>;
	static constexpr bool FLOAT = std::is_floating_point_v<T>;
	/// Sums and products wrap: they are those of unsigned integers.
	using Wrap = std::conditional_t<FLOAT, T, U>;

	template <class X, class F>
	static void binary(void* d, const void* a, const void* b, F make) {
		V<X, N> x, y;
		read(x, a);
		read(y, b);
		make(x, y);
		write(d, x);
	}

	static void splat(void* d, const void* a) {
		T one;
		read(one, a);
		Vec v;
		for (uint32_t k = 0; k < N; ++k) {
			v[k] = one;
		}
		write(d, v);
	}
	static void step(void* d, const void* a, uint64_t stride) {
		U first;
		read(first, a);
		UVec v;
		for (uint32_t k = 0; k < N; ++k) {
			v[k] = static_cast<U>(first + static_cast<U>(stride) * k);
		}
		write(d, v);
	}
	static void add(void* d, const void* a, const void* b) {
		binary<Wrap>(d, a, b, [](auto& x, auto& y) { x = x + y; });
	}
	static void sub(void* d, const void* a, const void* b) {
		binary<Wrap>(d, a, b, [](auto& x, auto& y) { x = x - y; });
	}
	static void mul(void* d, const void* a, const void* b) {
		binary<Wrap>(d, a, b, [](auto& x, auto& y) { x = x * y; });
	}
	static void div(void* d, const void* a, const void* b) {
		binary<T>(d, a, b, [](auto& x, auto& y) { x = x / y; });
	}
	static void bAnd(void* d, const void* a, const void* b) {
		binary<U>(d, a, b, [](auto& x, auto& y) { x = x & y; });
	}
	static void bOr(void* d, const void* a, const void* b) {
		binary<U>(d, a, b, [](auto& x, auto& y) { x = x | y; });
	}
	static void bXor(void* d, const void* a, const void* b) {
		binary<U>(d, a, b, [](auto& x, auto& y) { x = x ^ y; });
	}
	static void bNot(void* d, const void* a) {
		UVec x;
		read(x, a);
		x = ~x;
		write(d, x);
	}
	static void fneg(void* d, const void* a) {
		UVec x;
		read(x, a);
		x = x ^ static_cast<U>(U {1} << (std::numeric_limits<U>::digits - 1));
		write(d, x);
	}
	static void shl(void* d, const void* a, const void* b) {
		binary<U>(d, a, b, [](auto& x, auto& y) { x = x << (y & static_cast<U>(std::numeric_limits<U>::digits - 1)); });
	}
	/// X is signed or unsigned.
	template <class X>
	static void shr(void* d, const void* a, const void* b) {
		binary<X>(d, a, b, [](auto& x, auto& y) { x = x >> (y & static_cast<X>(std::numeric_limits<U>::digits - 1)); });
	}
	template <class X>
	static void min(void* d, const void* a, const void* b) {
		binary<X>(d, a, b, [](auto& x, auto& y) { x = y < x ? y : x; });
	}
	template <class X>
	static void max(void* d, const void* a, const void* b) {
		binary<X>(d, a, b, [](auto& x, auto& y) { x = x < y ? y : x; });
	}
	static void fma(void* d, const void* a, const void* b, const void* c) {
		T x[N], y[N], z[N];
		read(x, a);
		read(y, b);
		read(z, c);
		for (uint32_t k = 0; k < N; ++k) {
			x[k] = std::fma(x[k], y[k], z[k]);
		}
		write(d, x);
	}
#if (defined(__x86_64__) || defined(__i386__)) && !defined(__FMA__)
	/// Without the instruction every lane is a call of the C library.
	__attribute__((target("avx2,fma"))) static void fmaWithInstruction(void* d, const void* a, const void* b,
	                                                                   const void* c) {
		T x[N], y[N], z[N];
		__builtin_memcpy(x, a, sizeof(x));
		__builtin_memcpy(y, b, sizeof(y));
		__builtin_memcpy(z, c, sizeof(z));
		for (uint32_t k = 0; k < N; ++k) {
			if constexpr (sizeof(T) == 4) {
				x[k] = __builtin_fmaf(x[k], y[k], z[k]);
			} else {
				x[k] = __builtin_fma(x[k], y[k], z[k]);
			}
		}
		__builtin_memcpy(d, x, sizeof(x));
	}
#endif

	template <class X>
	static uint64_t equal(const void* a, const void* b) {
		V<X, N> x, y;
		read(x, a);
		read(y, b);
		return bitsOf<X, N>(x == y);
	}
	template <class X>
	static uint64_t less(const void* a, const void* b) {
		V<X, N> x, y;
		read(x, a);
		read(y, b);
		return bitsOf<X, N>(x < y);
	}
	template <class X>
	static uint64_t lessEqual(const void* a, const void* b) {
		V<X, N> x, y;
		read(x, a);
		read(y, b);
		return bitsOf<X, N>(x <= y);
	}

	static void select(void* d, uint64_t bits, const void* a, const void* b) {
		V<Lane<T>, N> on, x, y;
		lanesOf<T, N>(on, bits);
		read(x, a);
		read(y, b);
		x = (x & on) | (y & ~on);
		write(d, x);
	}
	static void maskToVector(void* d, uint64_t bits) {
		V<Lane<T>, N> on;
		lanesOf<T, N>(on, bits);
		write(d, on);
	}
	static void shuffle(void* d, const void* a, const void* b, const uint32_t* lanes) {
		U from[2 * N], to[N];
		std::memcpy(from, a, sizeof(to));
		std::memcpy(from + N, b, sizeof(to));
		for (uint32_t k = 0; k < N; ++k) {
			to[k] = from[lanes[k]];
		}
		write(d, to);
	}
	static void copy(void* d, const void* a) {
		UVec v;
		read(v, a);
		write(d, v);
	}

	/// Calls `visit(k)` for every lane that is on, in order.
	template <class F>
	static void eachOn(uint64_t bits, F visit) {
		for (; bits != 0; bits &= bits - 1) {
			visit(static_cast<uint32_t>(std::countr_zero(bits)));
		}
	}
	static void loadMasked(void* d, const void* a, uint64_t bits) {
		U v[N] = {};
		eachOn(bits, [&](uint32_t k) { read(v[k], static_cast<const char*>(a) + k * sizeof(T)); });
		write(d, v);
	}
	static void storeMasked(void* d, const void* a, uint64_t bits) {
		U v[N];
		read(v, a);
		eachOn(bits, [&](uint32_t k) { write(static_cast<char*>(d) + k * sizeof(T), v[k]); });
	}
	static uint64_t storePacked(void* d, const void* a, uint64_t bits) {
		U v[N];
		read(v, a);
		auto* to = static_cast<char*>(d);
		eachOn(bits, [&](uint32_t k) {
			write(to, v[k]);
			to += sizeof(T);
		});
		return static_cast<uint64_t>(std::popcount(bits));
	}
	/// The address of a position: an offset in bytes (int64_t) or a number of elements (int32_t).
	template <class P>
	static uintptr_t place(uintptr_t base, P position) {
		return base + static_cast<uintptr_t>(int64_t(position) * int64_t(sizeof(P) == 8 ? 1 : sizeof(T)));
	}
	template <class P>
	static void gather(void* d, uintptr_t base, const void* positions, uint64_t bits) {
		P p[N];
		U v[N] = {};
		read(p, positions);
		eachOn(bits, [&](uint32_t k) { read(v[k], reinterpret_cast<const void*>(place(base, p[k]))); });
		write(d, v);
	}
	template <class P, bool ADD>
	static void scatter(uintptr_t base, const void* positions, const void* a, uint64_t bits) {
		P p[N];
		Wrap v[N];
		read(p, positions);
		read(v, a);
		eachOn(bits, [&](uint32_t k) {
			auto* to = reinterpret_cast<void*>(place(base, p[k]));
			if constexpr (ADD) {
				Wrap old;
				read(old, to);
				v[k] = static_cast<Wrap>(old + v[k]);
			}
			write(to, v[k]);
		});
	}

	/// X is signed or unsigned.
	template <class X, Reduction HOW>
	static void reduce(void* d, const void* a) {
		X v[N];
		read(v, a);
		for (uint32_t half = N / 2; half != 0; half /= 2) {
			for (uint32_t k = 0; k < half; ++k) {
				const X low = v[k], high = v[k + half];
				if constexpr (HOW == Reduction::Add) {
					v[k] = static_cast<X>(low + high);
				} else if constexpr (HOW == Reduction::SMin || HOW == Reduction::UMin) {
					v[k] = high < low ? high : low;
				} else {
					v[k] = low < high ? high : low;
				}
			}
		}
		write(d, v[0]);
	}

	/// To T from F; the signedness of the types is the one of the conversion.
	template <class To, class From>
	static void convert(void* d, const void* a) {
		V<From, N> x;
		read(x, a);
		write(d, __builtin_convertvector(x, V<To, N>));
	}
	template <class To, class From>
	static void saturate(void* d, const void* a) {
		// the powers of two around the range, which floats hold exactly
		constexpr From low = static_cast<From>(std::numeric_limits<To>::min());
		constexpr From above = static_cast<From>(uint64_t {1} << (std::numeric_limits<To>::digits - 1)) * 2;
		From x[N];
		To v[N];
		read(x, a);
		for (uint32_t k = 0; k < N; ++k) {
			v[k] = x[k] >= above ? std::numeric_limits<To>::max()
			       : x[k] > low  ? static_cast<To>(x[k])
			       : x[k] <= low ? std::numeric_limits<To>::min()
			                     : To {0}; // NaN
		}
		write(d, v);
	}
};

uint64_t countBits(uint64_t bits) {
	return static_cast<uint64_t>(std::popcount(bits));
}

template <class F>
void* address(F* function) {
	return reinterpret_cast<void*>(function);
}

template <class T, uint32_t N, class From>
void* castFrom(uint8_t kind) {
	using F = Functions<T, N>;
	constexpr bool FLOAT = std::is_floating_point_v<T>, FROM_FLOAT = std::is_floating_point_v<From>;
	using To = std::conditional_t<FLOAT, T, Unsigned<sizeof(T)>>;
	if constexpr (sizeof(From) * N <= MAX_BYTES) {
		if constexpr (!FROM_FLOAT) {
			using S = std::make_signed_t<From>;
			using U = std::make_unsigned_t<From>;
			switch (kind) {
			case 0:
			case 3:
				return address(&F::template convert<To, S>);
			case 1:
			case 2:
			case 4:
				return address(&F::template convert<To, U>);
			default:
				break;
			}
		} else if constexpr (FLOAT) {
			if (kind == 7 || kind == 8) {
				return address(&F::template convert<T, From>);
			}
		} else {
			if (kind == 5) {
				return address(&F::template saturate<std::make_signed_t<T>, From>);
			}
			if (kind == 6) {
				return address(&F::template saturate<std::make_unsigned_t<T>, From>);
			}
		}
		if constexpr (sizeof(From) == sizeof(T)) {
			if (kind == 9) {
				return address(&F::copy);
			}
		}
	}
	return nullptr;
}

/// Calls `visit` with a value of the C++ type of an element.
template <class F>
void* withType(TypeId elem, F visit) {
	switch (elem) {
	case TypeId::I8:
		return visit(int8_t {});
	case TypeId::I16:
		return visit(int16_t {});
	case TypeId::I32:
		return visit(int32_t {});
	case TypeId::I64:
		return visit(int64_t {});
	case TypeId::F32:
		return visit(float {});
	case TypeId::F64:
		return visit(double {});
	default:
		return nullptr;
	}
}
template <class T, class F>
void* withLanes(uint32_t lanes, F visit) {
	switch (lanes) {
	case 2:
		return visit(std::integral_constant<uint32_t, 2> {});
	case 4:
		return visit(std::integral_constant<uint32_t, 4> {});
	case 8:
		return visit(std::integral_constant<uint32_t, 8> {});
	case 16:
		if constexpr (sizeof(T) * 16 <= MAX_BYTES) {
			return visit(std::integral_constant<uint32_t, 16> {});
		}
		return nullptr;
	default:
		return nullptr;
	}
}

template <class T, uint32_t N>
void* reduction(Reduction how) {
	using F = Functions<T, N>;
	if constexpr (std::is_floating_point_v<T>) {
		switch (how) {
		case Reduction::Add:
			return address(&F::template reduce<T, Reduction::Add>);
		case Reduction::SMin:
			return address(&F::template reduce<T, Reduction::SMin>);
		default:
			return address(&F::template reduce<T, Reduction::SMax>);
		}
	} else {
		using U = std::make_unsigned_t<T>;
		switch (how) {
		case Reduction::Add:
			return address(&F::template reduce<U, Reduction::Add>);
		case Reduction::SMin:
			return address(&F::template reduce<T, Reduction::SMin>);
		case Reduction::SMax:
			return address(&F::template reduce<T, Reduction::SMax>);
		case Reduction::UMin:
			return address(&F::template reduce<U, Reduction::UMin>);
		default:
			return address(&F::template reduce<U, Reduction::UMax>);
		}
	}
}

/// The operations whose sign is in the flags: X is T, or the unsigned type of its size.
template <class T, uint32_t N, class X>
void* signedOperation(VOp op, uint8_t flags) {
	using F = Functions<T, N>;
	switch (op) {
	case VOp::Min:
		return address(&F::template min<X>);
	case VOp::Max:
		return address(&F::template max<X>);
	case VOp::Cmp:
		switch (nir::cmpPredicate(flags)) {
		case nir::CMP_EQ:
			return address(&F::template equal<X>);
		case nir::CMP_LT:
			return address(&F::template less<X>);
		case nir::CMP_LE:
			return address(&F::template lessEqual<X>);
		default:
			return nullptr;
		}
	case VOp::Shr:
		if constexpr (!F::FLOAT) {
			return address(&F::template shr<X>);
		}
		return nullptr;
	default:
		return nullptr;
	}
}

template <class T, uint32_t N>
void* operation(VOp op, uint8_t flags, TypeId from) {
	using F = Functions<T, N>;
	const bool narrow = from == TypeId::I32; // the positions
	switch (op) {
	case VOp::Splat:
		return address(&F::splat);
	case VOp::Step:
		return address(&F::step);
	case VOp::Add:
		return address(&F::add);
	case VOp::Sub:
		return address(&F::sub);
	case VOp::Mul:
		return address(&F::mul);
	case VOp::BAnd:
		return address(&F::bAnd);
	case VOp::BOr:
		return address(&F::bOr);
	case VOp::BXor:
		return address(&F::bXor);
	case VOp::BNot:
		return address(&F::bNot);
	case VOp::Select:
		return address(&F::select);
	case VOp::Shuffle:
		return address(&F::shuffle);
	case VOp::Load:
	case VOp::Store:
		return address(&F::copy);
	case VOp::LoadMasked:
		return address(&F::loadMasked);
	case VOp::StoreMasked:
		return address(&F::storeMasked);
	case VOp::StorePacked:
		return address(&F::storePacked);
	case VOp::Reduce:
		return reduction<T, N>(static_cast<Reduction>(flags));
	case VOp::Cast:
		return withType(from, [&]<class From>(From) { return castFrom<T, N, From>(flags); });
	case VOp::Gather:
		return narrow ? address(&F::template gather<int32_t>) : address(&F::template gather<int64_t>);
	case VOp::Scatter:
		if (flags == 0) {
			return narrow ? address(&F::template scatter<int32_t, false>)
			              : address(&F::template scatter<int64_t, false>);
		}
		return narrow ? address(&F::template scatter<int32_t, true>) : address(&F::template scatter<int64_t, true>);
	case VOp::Cmp:
	case VOp::Min:
	case VOp::Max:
	case VOp::Shr:
		if constexpr (!F::FLOAT) {
			if (op == VOp::Cmp ? nir::cmpIsUnsigned(flags) : nir::hasUnsignedBit(flags)) {
				return signedOperation<T, N, Unsigned<sizeof(T)>>(op, flags);
			}
		}
		return signedOperation<T, N, T>(op, flags);
	default:
		break;
	}
	if constexpr (F::FLOAT) {
		switch (op) {
		case VOp::Div:
			return address(&F::div);
		case VOp::FNeg:
			return address(&F::fneg);
		case VOp::Fma:
#if (defined(__x86_64__) || defined(__i386__)) && !defined(__FMA__)
			if (__builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma")) {
				return address(&F::fmaWithInstruction);
			}
#endif
			return address(&F::fma);
		default:
			return nullptr;
		}
	} else {
		return op == VOp::Shl ? address(&F::shl) : nullptr;
	}
}

} // namespace

void* functionOf(VOp op, TypeId elem, uint32_t lanes, uint8_t flags, TypeId from) {
	if (op == VOp::Count) {
		return address(&countBits);
	}
	return withType(elem, [&]<class T>(T) {
		return withLanes<T>(
		    lanes, [&]<uint32_t N>(std::integral_constant<uint32_t, N>) { return operation<T, N>(op, flags, from); });
	});
}

void* maskToVectorFunction(TypeId elem, uint32_t lanes) {
	return withType(elem, [&]<class T>(T) {
		return withLanes<T>(lanes, [&]<uint32_t N>(std::integral_constant<uint32_t, N>) {
			return address(&Functions<T, N>::maskToVector);
		});
	});
}

} // namespace nautilus::simd
