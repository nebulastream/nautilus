#pragma once

#include "nautilus/compiler/backends/tbc/TBCCode.hpp"
#include <cstring>
#include <limits>
#include <type_traits>

namespace nautilus::compiler::tbc {

// Value-op semantics shared by all three dispatch skins (tail-call, computed
// goto, switch). Every body is a tiny force-inlinable function
// `void(const Instr&, uint64_t*)`; the skins add the per-opcode dispatch glue.
//
// Register slots are untyped 64 bits. Writers normalize: bools are stored as
// 0/1, narrow integers are zero-extended, floats/pointers keep their bit
// pattern (registers always hold the full zero-extended slot). Readers use the exact
// IR-typed width, so the low bytes are always authoritative.

template <class T>
inline T readReg(const uint64_t* fp, uint16_t r) {
	T value;
	std::memcpy(&value, &fp[r], sizeof(T));
	return value;
}

template <class T>
inline void writeReg(uint64_t* fp, uint16_t r, T value) {
	if constexpr (std::is_same_v<T, bool>) {
		fp[r] = value ? 1u : 0u;
	} else if constexpr (std::is_integral_v<T>) {
		fp[r] = static_cast<uint64_t>(static_cast<std::make_unsigned_t<T>>(value));
	} else {
		fp[r] = 0;
		std::memcpy(&fp[r], &value, sizeof(T));
	}
}

inline void opNop(const Instr&, uint64_t*) {
}

inline void opMov(const Instr& i, uint64_t* fp) {
	fp[i.a] = fp[i.b];
}

template <class T>
inline void opMovImm(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a, static_cast<T>(static_cast<int16_t>(i.c)));
}

/// Integer addition, subtraction and multiplication wrap (two's complement) like the code the other backends
/// generate. They are computed in the unsigned type, since signed overflow is undefined behavior in C++.
template <class T, class Op>
inline T wrappingArithmetic(T l, T r, Op op) {
	if constexpr (std::is_integral_v<T>) {
		// narrower types promote to int, whose multiplication can overflow too
		using U = std::make_unsigned_t<std::common_type_t<T, unsigned>>;
		return static_cast<T>(op(static_cast<U>(l), static_cast<U>(r)));
	} else {
		return static_cast<T>(op(l, r));
	}
}

template <class T>
inline void opAdd(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a,
	            wrappingArithmetic(readReg<T>(fp, i.b), readReg<T>(fp, i.c), [](auto a, auto b) { return a + b; }));
}

template <class T>
inline void opSub(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a,
	            wrappingArithmetic(readReg<T>(fp, i.b), readReg<T>(fp, i.c), [](auto a, auto b) { return a - b; }));
}

template <class T>
inline void opMul(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a,
	            wrappingArithmetic(readReg<T>(fp, i.b), readReg<T>(fp, i.c), [](auto a, auto b) { return a * b; }));
}

template <class T>
inline void opMulHigh(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a, mulHigh(readReg<T>(fp, i.b), readReg<T>(fp, i.c)));
}

template <class T>
inline void opDiv(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a, static_cast<T>(readReg<T>(fp, i.b) / readReg<T>(fp, i.c)));
}

template <class T>
inline void opMod(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a, static_cast<T>(readReg<T>(fp, i.b) % readReg<T>(fp, i.c)));
}

template <class T>
inline void opAddImm(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a,
	            wrappingArithmetic(readReg<T>(fp, i.b), static_cast<T>(static_cast<int16_t>(i.c)),
	                               [](auto a, auto b) { return a + b; }));
}

template <class T>
inline void opSubImm(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a,
	            wrappingArithmetic(readReg<T>(fp, i.b), static_cast<T>(static_cast<int16_t>(i.c)),
	                               [](auto a, auto b) { return a - b; }));
}

template <class T>
inline void opMulImm(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a,
	            wrappingArithmetic(readReg<T>(fp, i.b), static_cast<T>(static_cast<int16_t>(i.c)),
	                               [](auto a, auto b) { return a * b; }));
}

template <class T>
inline void opEq(const Instr& i, uint64_t* fp) {
	writeReg<bool>(fp, i.a, readReg<T>(fp, i.b) == readReg<T>(fp, i.c));
}

template <class T>
inline void opNe(const Instr& i, uint64_t* fp) {
	writeReg<bool>(fp, i.a, readReg<T>(fp, i.b) != readReg<T>(fp, i.c));
}

template <class T>
inline void opLt(const Instr& i, uint64_t* fp) {
	writeReg<bool>(fp, i.a, readReg<T>(fp, i.b) < readReg<T>(fp, i.c));
}

template <class T>
inline void opLe(const Instr& i, uint64_t* fp) {
	writeReg<bool>(fp, i.a, readReg<T>(fp, i.b) <= readReg<T>(fp, i.c));
}

template <class T>
inline void opGt(const Instr& i, uint64_t* fp) {
	writeReg<bool>(fp, i.a, readReg<T>(fp, i.b) > readReg<T>(fp, i.c));
}

template <class T>
inline void opGe(const Instr& i, uint64_t* fp) {
	writeReg<bool>(fp, i.a, readReg<T>(fp, i.b) >= readReg<T>(fp, i.c));
}

inline void opAnd(const Instr& i, uint64_t* fp) {
	writeReg<bool>(fp, i.a, readReg<bool>(fp, i.b) && readReg<bool>(fp, i.c));
}

inline void opOr(const Instr& i, uint64_t* fp) {
	writeReg<bool>(fp, i.a, readReg<bool>(fp, i.b) || readReg<bool>(fp, i.c));
}

inline void opNot(const Instr& i, uint64_t* fp) {
	writeReg<bool>(fp, i.a, !readReg<bool>(fp, i.b));
}

template <class T>
inline void opLoad(const Instr& i, uint64_t* fp) {
	T value;
	std::memcpy(&value, reinterpret_cast<const void*>(fp[i.b]), sizeof(T));
	writeReg<T>(fp, i.a, value);
}

template <class T>
inline void opStore(const Instr& i, uint64_t* fp) {
	T value = readReg<T>(fp, i.b);
	std::memcpy(reinterpret_cast<void*>(fp[i.a]), &value, sizeof(T));
}

/// Memory-offset superinstructions: fold a single-use `ptr + const` feeding a
/// load/store into the base register plus a sign-extended 16-bit immediate,
/// avoiding the separate ADD and its result register (LOAD_off: a=dst,
/// b=base, c=offset; STORE_off: a=base, b=value, c=offset).
template <class T>
inline void opLoadOff(const Instr& i, uint64_t* fp) {
	T value;
	const uint64_t addr = fp[i.b] + static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(i.c)));
	std::memcpy(&value, reinterpret_cast<const void*>(addr), sizeof(T));
	writeReg<T>(fp, i.a, value);
}

template <class T>
inline void opStoreOff(const Instr& i, uint64_t* fp) {
	T value = readReg<T>(fp, i.b);
	const uint64_t addr = fp[i.a] + static_cast<uint64_t>(static_cast<int64_t>(static_cast<int16_t>(i.c)));
	std::memcpy(reinterpret_cast<void*>(addr), &value, sizeof(T));
}

/// The address of an array element: base plus the extended index times the element size (a=dst, b=base, c=index).
template <class I, int Scale>
inline void opAddr(const Instr& i, uint64_t* fp) {
	fp[i.a] = fp[i.b] + static_cast<uint64_t>(static_cast<int64_t>(readReg<I>(fp, i.c))) * Scale;
}

/// The access and its indexed address in one: LOADX a=dst, b=base, c=index; STOREX a=base, b=value, c=index.
template <class T, class I>
inline void opLoadIndexed(const Instr& i, uint64_t* fp) {
	T value;
	const uint64_t addr = fp[i.b] + static_cast<uint64_t>(static_cast<int64_t>(readReg<I>(fp, i.c))) * sizeof(T);
	std::memcpy(&value, reinterpret_cast<const void*>(addr), sizeof(T));
	writeReg<T>(fp, i.a, value);
}
template <class T, class I, class Element = T>
inline void opAddIndexed(const Instr& i, uint64_t* fp) {
	const auto address =
	    readReg<uint64_t>(fp, i.b) + static_cast<uint64_t>(static_cast<int64_t>(readReg<I>(fp, i.c))) * sizeof(Element);
	Element element;
	std::memcpy(&element, reinterpret_cast<const void*>(address), sizeof(Element));
	const T value = element;
	writeReg<T>(fp, i.a, wrappingArithmetic(readReg<T>(fp, i.a), value, [](auto a, auto b) { return a + b; }));
}
/// Rounds after the multiplication, like the two instructions that it stands for (-ffp-contract=off).
template <class T>
inline void opMulAdd(const Instr& i, uint64_t* fp) {
	const T product =
	    wrappingArithmetic(readReg<T>(fp, i.b), readReg<T>(fp, i.c), [](auto a, auto b) { return a * b; });
	writeReg<T>(fp, i.a, wrappingArithmetic(readReg<T>(fp, i.a), product, [](auto a, auto b) { return a + b; }));
}

template <class T, class I>
inline void opStoreIndexed(const Instr& i, uint64_t* fp) {
	T value = readReg<T>(fp, i.b);
	const uint64_t addr = fp[i.a] + static_cast<uint64_t>(static_cast<int64_t>(readReg<I>(fp, i.c))) * sizeof(T);
	std::memcpy(reinterpret_cast<void*>(addr), &value, sizeof(T));
}

// opBand<bool>/opBor<bool> (Type::b's &/| -- a well-defined bitwise-as-
// logical combine over a 0/1 domain, see val_bool.hpp) apply & / | to two
// raw bools, which Clang's -Wall flags as likely-meant-logical; silence at
// the template definition rather than disabling it project-wide.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wbitwise-instead-of-logical"
#endif

template <class T>
inline void opBand(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a, static_cast<T>(readReg<T>(fp, i.b) & readReg<T>(fp, i.c)));
}

template <class T>
inline void opBor(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a, static_cast<T>(readReg<T>(fp, i.b) | readReg<T>(fp, i.c)));
}

#if defined(__clang__)
#pragma clang diagnostic pop
#endif

template <class T>
inline void opBxor(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a, static_cast<T>(readReg<T>(fp, i.b) ^ readReg<T>(fp, i.c)));
}

/// The amount is taken modulo the bit width (D10).
template <class T>
inline T shiftAmount(T amount) {
	return static_cast<T>(amount & static_cast<T>(sizeof(T) * 8 - 1));
}

template <class T>
inline void opShl(const Instr& i, uint64_t* fp) {
	using U = std::make_unsigned_t<T>;
	writeReg<T>(fp, i.a, static_cast<T>(static_cast<U>(readReg<T>(fp, i.b)) << shiftAmount(readReg<T>(fp, i.c))));
}

template <class T>
inline void opShr(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a, static_cast<T>(readReg<T>(fp, i.b) >> shiftAmount(readReg<T>(fp, i.c))));
}

inline void opBnot(const Instr& i, uint64_t* fp) {
	writeReg<int64_t>(fp, i.a, ~readReg<int64_t>(fp, i.b));
}

template <class T>
inline void opNeg(const Instr& i, uint64_t* fp) {
	writeReg<T>(fp, i.a, -readReg<T>(fp, i.b));
}

template <class S, class D>
inline void opCast(const Instr& i, uint64_t* fp) {
	writeReg<D>(fp, i.a, static_cast<D>(readReg<S>(fp, i.b)));
}

/// Saturating conversion (D11), the same as the helpers of nir/NirRuntime.cpp.
template <class S, class D>
inline D saturatingCast(S v) {
	if (v != v) {
		return 0;
	}
	constexpr S lo = static_cast<S>(std::numeric_limits<D>::min());
	// 2^bits is exactly representable in a float or double; the largest D is one less than it
	constexpr S hiExclusive = static_cast<S>(std::numeric_limits<D>::max()) + static_cast<S>(1);
	if (v <= lo) {
		return std::numeric_limits<D>::min();
	}
	if (v >= hiExclusive) {
		return std::numeric_limits<D>::max();
	}
	return static_cast<D>(v);
}

template <class D>
inline void opFloatToInt32Source(const Instr& i, uint64_t* fp) {
	writeReg<D>(fp, i.a, saturatingCast<float, D>(readReg<float>(fp, i.b)));
}

template <class D>
inline void opFloatToInt64Source(const Instr& i, uint64_t* fp) {
	writeReg<D>(fp, i.a, saturatingCast<double, D>(readReg<double>(fp, i.b)));
}

// ---- two-word opcodes
// -------------------------------------------------------------------------------------------------

inline void opSelect(const Instr* ip, uint64_t* fp) {
	fp[ip->a] = readReg<bool>(fp, ip->b) ? fp[ip->c] : fp[ip[1].a];
}

inline void opMov2(const Instr* ip, uint64_t* fp) {
	fp[ip->a] = fp[ip->b];
	fp[ip->c] = fp[ip[1].a];
}

/// The latch of a counted loop: adds the immediate to the counter and returns it.
template <class T>
inline T stepCounter(const Instr* ip, uint64_t* fp) {
	using U = std::make_unsigned_t<T>;
	const auto next = static_cast<T>(static_cast<U>(readReg<T>(fp, ip->a)) +
	                                 static_cast<U>(static_cast<int64_t>(static_cast<int16_t>(ip->c))));
	writeReg<T>(fp, ip->a, next);
	return next;
}

/// Whether `l / r` and `l % r` have no result: a zero divisor, or the signed minimum divided by -1.
template <class T>
inline bool divisionFails(T l, T r) {
	if constexpr (std::is_signed_v<T>) {
		return r == 0 || (r == -1 && l == std::numeric_limits<T>::min());
	} else {
		return r == 0;
	}
}

template <class T>
struct divOp {
	using type = T;
	static T apply(T l, T r) {
		return static_cast<T>(l / r);
	}
};

template <class T>
struct modOp {
	using type = T;
	static T apply(T l, T r) {
		return static_cast<T>(l % r);
	}
};

} // namespace nautilus::compiler::tbc
