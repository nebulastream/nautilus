#pragma once

#include "nautilus/compiler/backends/tbc/TBCInstr.hpp"
#include "nautilus/compiler/backends/tbc/TBCOpcodes.hpp"

// What every stencil opcode computes, as a pure function of its operands. Two translation units read it: the stencil
// source, which compiles each function once per operand placement, and TBCStencils.cpp, which takes the operand types
// (a register that is read, written, an immediate; integer or float) for the register assignment of the stitcher.
//
// The names pair with the X-macro lists of TBCOpcodes.hpp, and the semantics have to match TBCHandlers.hpp exactly.
// Freestanding, because the stencils are cross-compiled without a sysroot.

namespace nautilus::compiler::tbc::jit {

/// An operand field that the opcode does not use.
struct None {};
/// The operand is the sign-extended 16-bit immediate of field c.
struct Imm {
	int64_t value;
};

/// The operand types of an opcode by instruction field (D: field a of the second word). `R` is written to field a,
/// which is only read if `A` is not None.
template <class R, class A_, class B_ = None, class C_ = None, class D_ = None>
struct Operands {
	using Result = R;
	using A = A_;
	using B = B_;
	using C = C_;
	using D = D_;
	/// `run` returns whether to branch.
	static constexpr bool branches = false;
	/// `fails` decides whether to branch instead of computing the result.
	static constexpr bool checked = false;
};

namespace ops {

template <class T>
struct UnsignedOf {
	using type = T;
};
template <>
struct UnsignedOf<int8_t> {
	using type = uint8_t;
};
template <>
struct UnsignedOf<int16_t> {
	using type = uint16_t;
};
template <>
struct UnsignedOf<int32_t> {
	using type = uint32_t;
};
template <>
struct UnsignedOf<int64_t> {
	using type = uint64_t;
};

/// The type to compute the wrapping arithmetic of T in: unsigned and at least as wide as int.
template <class T>
struct WrapOf {
	using type = typename UnsignedOf<T>::type;
};
template <>
struct WrapOf<int8_t> {
	using type = uint32_t;
};
template <>
struct WrapOf<uint8_t> {
	using type = uint32_t;
};
template <>
struct WrapOf<int16_t> {
	using type = uint32_t;
};
template <>
struct WrapOf<uint16_t> {
	using type = uint32_t;
};
template <class T>
using Wrap = typename WrapOf<T>::type;

template <class T>
inline constexpr bool kIsSigned = static_cast<T>(-1) < static_cast<T>(0);

template <class T>
constexpr T minOf() {
	if constexpr (kIsSigned<T>) {
		return static_cast<T>(uint64_t {1} << (sizeof(T) * 8 - 1));
	} else {
		return 0;
	}
}
template <class T>
constexpr T maxOf() {
	return static_cast<T>(~static_cast<uint64_t>(minOf<T>()));
}

template <class T>
struct opAdd : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return static_cast<T>(static_cast<Wrap<T>>(l) + static_cast<Wrap<T>>(r));
	}
};
template <class T>
struct opSub : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return static_cast<T>(static_cast<Wrap<T>>(l) - static_cast<Wrap<T>>(r));
	}
};
template <class T>
struct opMul : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return static_cast<T>(static_cast<Wrap<T>>(l) * static_cast<Wrap<T>>(r));
	}
};
template <class T>
struct opMulHigh : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return mulHigh(l, r);
	}
};
template <class T>
struct opDiv : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return static_cast<T>(l / r);
	}
};
template <class T>
struct opMod : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return static_cast<T>(l % r);
	}
};

template <class T>
struct opAddImm : Operands<T, None, T, Imm> {
	static T run(None, T l, Imm r, None) {
		return static_cast<T>(static_cast<Wrap<T>>(l) + static_cast<Wrap<T>>(r.value));
	}
};
template <class T>
struct opSubImm : Operands<T, None, T, Imm> {
	static T run(None, T l, Imm r, None) {
		return static_cast<T>(static_cast<Wrap<T>>(l) - static_cast<Wrap<T>>(r.value));
	}
};
template <class T>
struct opMulImm : Operands<T, None, T, Imm> {
	static T run(None, T l, Imm r, None) {
		return static_cast<T>(static_cast<Wrap<T>>(l) * static_cast<Wrap<T>>(r.value));
	}
};

template <class T, bool (*Predicate)(T, T)>
struct Compare : Operands<bool, None, T, T> {
	static bool run(None, T l, T r, None) {
		return Predicate(l, r);
	}
};
template <class T>
struct opEq : Compare<T, cmpEq<T>> {};
template <class T>
struct opNe : Compare<T, cmpNe<T>> {};
template <class T>
struct opLt : Compare<T, cmpLt<T>> {};
template <class T>
struct opLe : Compare<T, cmpLe<T>> {};
template <class T>
struct opGt : Compare<T, cmpGt<T>> {};
template <class T>
struct opGe : Compare<T, cmpGe<T>> {};

struct opAnd : Operands<bool, None, bool, bool> {
	static bool run(None, bool l, bool r, None) {
		return l && r;
	}
};
struct opOr : Operands<bool, None, bool, bool> {
	static bool run(None, bool l, bool r, None) {
		return l || r;
	}
};
struct opNot : Operands<bool, None, bool> {
	static bool run(None, bool v, None, None) {
		return !v;
	}
};

template <class T>
T loadFrom(uint64_t address) {
	T value;
	__builtin_memcpy(&value, reinterpret_cast<const void*>(address), sizeof(T));
	return value;
}
template <class T>
void storeTo(uint64_t address, T value) {
	__builtin_memcpy(reinterpret_cast<void*>(address), &value, sizeof(T));
}
template <class I>
uint64_t extended(I index) {
	return static_cast<uint64_t>(static_cast<int64_t>(index));
}

template <class T>
struct opLoad : Operands<T, None, uint64_t> {
	static T run(None, uint64_t base, None, None) {
		return loadFrom<T>(base);
	}
};
template <class T>
struct opStore : Operands<void, uint64_t, T> {
	static void run(uint64_t base, T value, None, None) {
		storeTo<T>(base, value);
	}
};
template <class T>
struct opLoadOff : Operands<T, None, uint64_t, Imm> {
	static T run(None, uint64_t base, Imm offset, None) {
		return loadFrom<T>(base + static_cast<uint64_t>(offset.value));
	}
};
template <class T>
struct opStoreOff : Operands<void, uint64_t, T, Imm> {
	static void run(uint64_t base, T value, Imm offset, None) {
		storeTo<T>(base + static_cast<uint64_t>(offset.value), value);
	}
};
template <class I, int Scale>
struct opAddr : Operands<uint64_t, None, uint64_t, I> {
	static uint64_t run(None, uint64_t base, I index, None) {
		return base + extended(index) * Scale;
	}
};
template <class T, class I>
struct opLoadIndexed : Operands<T, None, uint64_t, I> {
	static T run(None, uint64_t base, I index, None) {
		return loadFrom<T>(base + extended(index) * sizeof(T));
	}
};
/// `a += b[c]`
template <class T, class I, class Element = T>
struct opAddIndexed : Operands<T, T, uint64_t, I> {
	static T run(T sum, uint64_t base, I index, None) {
		return opAdd<T>::run({}, sum, T {opLoadIndexed<Element, I>::run({}, base, index, {})}, {});
	}
};
/// `a += b * c`, rounded after the multiplication (the stencils are compiled with -ffp-contract=off).
template <class T>
struct opMulAdd : Operands<T, T, T, T> {
	static T run(T sum, T l, T r, None) {
		return opAdd<T>::run({}, sum, opMul<T>::run({}, l, r, {}), {});
	}
};
template <class T, class I>
struct opStoreIndexed : Operands<void, uint64_t, T, I> {
	static void run(uint64_t base, T value, I index, None) {
		storeTo<T>(base + extended(index) * sizeof(T), value);
	}
};

template <class T>
struct opBand : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return static_cast<T>(static_cast<int64_t>(l) & static_cast<int64_t>(r));
	}
};
template <class T>
struct opBor : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return static_cast<T>(static_cast<int64_t>(l) | static_cast<int64_t>(r));
	}
};
template <class T>
struct opBxor : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return static_cast<T>(static_cast<int64_t>(l) ^ static_cast<int64_t>(r));
	}
};
template <class T>
struct opShl : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return static_cast<T>(static_cast<Wrap<T>>(l) << (r & static_cast<T>(sizeof(T) * 8 - 1)));
	}
};
template <class T>
struct opShr : Operands<T, None, T, T> {
	static T run(None, T l, T r, None) {
		return static_cast<T>(l >> (r & static_cast<T>(sizeof(T) * 8 - 1)));
	}
};
struct opBnot : Operands<int64_t, None, int64_t> {
	static int64_t run(None, int64_t v, None, None) {
		return ~v;
	}
};
template <class T>
struct opNeg : Operands<T, None, T> {
	static T run(None, T v, None, None) {
		return -v;
	}
};
template <class S, class D>
struct opCast : Operands<D, None, S> {
	static D run(None, S v, None, None) {
		return static_cast<D>(v);
	}
};

template <class S, class D>
D saturatingCast(S v) {
	if (v != v) {
		return 0;
	}
	// 2^bits is exactly representable in a float or double; the largest D is one less than it
	constexpr S hiExclusive = static_cast<S>(maxOf<D>()) + static_cast<S>(1);
	if (v <= static_cast<S>(minOf<D>())) {
		return minOf<D>();
	}
	if (v >= hiExclusive) {
		return maxOf<D>();
	}
	return static_cast<D>(v);
}
template <class D>
struct opFloatToInt32Source : Operands<D, None, float> {
	static D run(None, float v, None, None) {
		return saturatingCast<float, D>(v);
	}
};
template <class D>
struct opFloatToInt64Source : Operands<D, None, double> {
	static D run(None, double v, None, None) {
		return saturatingCast<double, D>(v);
	}
};

/// CJMP and CJMPN.
template <bool Expected>
struct BranchOnBool : Operands<void, bool> {
	static constexpr bool branches = true;
	static bool run(bool condition, None, None, None) {
		return condition == Expected;
	}
};
/// The fused compare-and-branch opcodes.
template <class T, bool (*Predicate)(T, T)>
struct BranchOnCompare : Operands<void, T, T> {
	static constexpr bool branches = true;
	static bool run(T l, T r, None, None) {
		return Predicate(l, r);
	}
};
/// SELECT copies whole slots, so the class of its registers is up to the assignment: V is uint64_t or double.
template <class V>
struct Select : Operands<V, None, bool, V, V> {
	static V run(None, bool condition, V ifTrue, V ifFalse) {
		return condition ? ifTrue : ifFalse;
	}
};

/// DIVC and MODC: `Unchecked` is opDiv or opMod.
template <class T, class Unchecked>
struct CheckedDivision : Unchecked {
	static constexpr bool checked = true;
	static bool fails(T l, T r) {
		if constexpr (kIsSigned<T>) {
			return r == 0 || (r == static_cast<T>(-1) && l == minOf<T>());
		} else {
			return r == 0;
		}
	}
};
template <class T>
struct divOp : CheckedDivision<T, opDiv<T>> {};
template <class T>
struct modOp : CheckedDivision<T, opMod<T>> {};

} // namespace ops

#define TBC_STRIP_PARENTHESES(...) __VA_ARGS__

/// X(opcode, (type)): the opcodes with a stencil, apart from the fused branches (TBC_CJMP_FUSED_LIST). The others
/// (moves, jumps, calls, returns) are emitted by the stitcher itself, and the interpreter's superinstructions never
/// reach it.
#define TBC_STENCIL_LIST(X)                                                                                            \
	TBC_ACCUMULATE_LIST(X)                                                                                             \
	TBC_COMPUTE_OPCODE_LIST(X)                                                                                         \
	TBC_DIV_CHECKED_LIST(X)                                                                                            \
	X(CJMP, (BranchOnBool<true>) )                                                                                     \
	X(CJMPN, (BranchOnBool<false>) )                                                                                   \
	X(SELECT, (Select<uint64_t>) )

} // namespace nautilus::compiler::tbc::jit
