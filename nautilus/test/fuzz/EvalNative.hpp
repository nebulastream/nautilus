#pragma once

#include "Ast.hpp"
#include "Callees.hpp"
#include "Types.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <span>
#include <type_traits>
#include <utility>
#include <vector>

namespace nautilus::fuzz {

/**
 * @brief Independent ground-truth interpreter for an AST.
 *
 * Pure C++ scalar arithmetic with the exact, fully-defined semantics the
 * generator guarantees:
 *   - unsigned arithmetic uses plain operators (already defined wraparound);
 *     signed arithmetic (Add/Sub/Mul/Neg) is computed via the unsigned
 *     counterpart and cast back, since plain signed overflow is UB even
 *     though two's-complement representation is mandated by C++20 -- this
 *     produces the exact bit pattern every backend's two's-complement
 *     codegen actually computes, without inviting UB in the oracle,
 *   (the next three as stated hold in the default mode; the edge-arithmetic
 *   mode of Types.hpp replaces them by the definitions of D10/D11)
 *   - division/modulo divisors are forced non-zero (`| T(1)`), and for
 *     signed types additionally forced away from -1 (the one divisor value
 *     for which TYPE_MIN / divisor overflows and traps via `idiv` on x86),
 *   - shift amounts are masked to [0, bit-width(T)),
 *   - float->int casts (directly, or as one leg of a Cast node routed
 *     through the other domain) clamp out-of-range/NaN inputs to a defined
 *     result instead of invoking C++'s float-to-int UB; int->float casts
 *     need no such handling (precision loss only, never UB),
 *   - Loop trip counts are clamped to [0, LOOP_MAX_TRIPS] via the same
 *     unsigned-reinterpret-then-modulo on both the native and traced side,
 *   - the float domain otherwise needs none of the above: IEEE 754
 *     arithmetic (including division by zero, producing +-inf/NaN) is
 *     fully defined.
 * Because every operation is well-defined, a disagreement between this
 * oracle and any Nautilus backend is an unambiguous miscompile (or tracing
 * bug).
 */
namespace detail {

template <typename T>
T wrappingAdd(T a, T b) {
	using U = std::make_unsigned_t<T>;
	return static_cast<T>(static_cast<U>(a) + static_cast<U>(b));
}

template <typename T>
T wrappingSub(T a, T b) {
	using U = std::make_unsigned_t<T>;
	return static_cast<T>(static_cast<U>(a) - static_cast<U>(b));
}

/// For unsigned types too: C++ promotes a uint16_t to int, which a product of two overflows.
template <typename T>
T wrappingMul(T a, T b) {
	using U = std::make_unsigned_t<std::common_type_t<T, unsigned>>;
	return static_cast<T>(static_cast<U>(a) * static_cast<U>(b));
}

template <typename T>
T wrappingNeg(T a) {
	using U = std::make_unsigned_t<T>;
	return static_cast<T>(-static_cast<U>(a));
}

/// Force a non-zero divisor; for signed T also steer away from -1, the only
/// divisor for which TYPE_MIN / divisor overflows (and traps on x86 idiv).
template <typename T>
T safeDivisor(T r) {
	T d = static_cast<T>(r | T(1));
	if constexpr (std::is_signed_v<T>) {
		if (d == T(-1)) {
			d = T(1);
		}
	}
	return d;
}

/// D10 division and remainder, for the edge-arithmetic mode: computed in the promoted type, as `val<T>` does; a zero
/// divisor and the minimum divided by -1 throw, or have the value of D19 in device code (`deviceDivision`).
template <typename T>
T checkedDivRem(T l, T r, bool remainder) {
	using P = decltype(l / r);
	const P pl = static_cast<P>(l);
	const P pr = static_cast<P>(r);
	if (deviceDivision()) {
		if (pr == P(0)) {
			return remainder ? l : T(0);
		}
		if constexpr (std::is_signed_v<P>) {
			if (pr == P(-1)) {
				return remainder ? T(0) : static_cast<T>(wrappingNeg<P>(pl));
			}
		}
	}
	if (pr == P(0)) {
		throw OracleArithmeticException {};
	}
	if constexpr (std::is_signed_v<P>) {
		if (pl == std::numeric_limits<P>::min() && pr == P(-1)) {
			throw OracleArithmeticException {};
		}
	}
	return static_cast<T>(remainder ? pl % pr : pl / pr);
}

/// D10 shifts, for the edge-arithmetic mode: done in the promoted type, with the amount masked to its width. The left
/// shift goes through the unsigned type, so that it has no undefined case; the right shift of a signed value is
/// arithmetic (defined since C++20).
template <typename T>
T maskedShift(T l, T r, bool left) {
	using P = decltype(+l);
	using U = std::make_unsigned_t<P>;
	const unsigned amount = static_cast<unsigned>(static_cast<U>(static_cast<P>(r)) & U(sizeof(P) * 8 - 1));
	const P pl = static_cast<P>(l);
	return static_cast<T>(left ? static_cast<P>(static_cast<U>(pl) << amount) : static_cast<P>(pl >> amount));
}

/// The only UB-prone leg of any cast crossing the int/float domain: clamp a
/// float into To's representable range before truncating. Thin wrapper
/// around Types.hpp's convertClamped (shared with EvalNautilus.hpp and the
/// harness's kernel-boundary conversions so the boundary math can't drift
/// between them). NaN maps to 0; out-of-range maps to To's min/max.
template <typename From, typename To>
To clampFloatToInt(From v) {
	return convertClamped<From, To>(v);
}

/// Unified "cast through" dispatch: (From)(To)v for any target TypeId,
/// same-domain or crossing int<->float. Exactly one leg of a
/// domain-crossing round trip is float->int (the only UB-prone direction);
/// that leg always goes through clampFloatToInt, the other leg is a plain
/// (always-safe) static_cast.
template <typename From>
From castThrough(From v, TypeId target) {
	if constexpr (std::is_floating_point_v<From>) {
		if (isFloatType(target)) {
			return dispatchFloatType(target,
			                         [&]<typename To>() -> From { return static_cast<From>(static_cast<To>(v)); });
		}
		// From=float, target=int: clamp v into the integer range, then cast
		// that integer back up to From (always safe, no clamp needed).
		return dispatchIntType(target,
		                       [&]<typename To>() -> From { return static_cast<From>(clampFloatToInt<From, To>(v)); });
	} else {
		if (!isFloatType(target)) {
			return dispatchIntType(target,
			                       [&]<typename To>() -> From { return static_cast<From>(static_cast<To>(v)); });
		}
		// From=int, target=float: int->float is safe; the *return* leg
		// (float back down to the integer From) is what needs clamping.
		return dispatchFloatType(target,
		                         [&]<typename To>() -> From { return clampFloatToInt<To, From>(static_cast<To>(v)); });
	}
}

/// Reduce a raw loop-count value of type T to a small, defined trip count in
/// [0, LOOP_MAX_TRIPS]. Reinterprets to the unsigned-width representation
/// first (well-defined bit-pattern reinterpret for ints; clamp-through-u64
/// for floats) so the final modulo is taken in the same domain on both the
/// native and traced sides, then narrows only at the very end.
template <typename T>
int clampTripCount(T raw) {
	uint64_t u;
	if constexpr (std::is_floating_point_v<T>) {
		u = clampFloatToInt<T, uint64_t>(raw);
	} else if constexpr (std::is_same_v<T, bool>) {
		// std::make_unsigned_t<bool> is ill-formed; bool is already a
		// non-negative 0/1 value, so a plain widening cast is exact. (Loop
		// isn't in BOOL_KINDS, so this never actually runs for T=bool, but the
		// call must still compile -- evalNativeGeneric<bool> is instantiated
		// for the memory-domain kinds BOOL_KINDS does use.)
		u = static_cast<uint64_t>(raw);
	} else {
		u = static_cast<uint64_t>(static_cast<std::make_unsigned_t<T>>(raw));
	}
	return static_cast<int>(u % static_cast<uint64_t>(LOOP_MAX_TRIPS + 1));
}

/// Reduce a raw pointer-offset value of type T to a defined index in
/// [0, modulus), via the identical reinterpret-then-modulo recipe as
/// clampTripCount. `modulus` need not be a compile-time constant: a nested
/// pointer-domain hop (see evalNativePtr) derives it at runtime from however
/// much room is actually left before the buffer edge. Shared verbatim (mod
/// constant/runtime-ness aside) with clampIndexModTraced in EvalNautilus.hpp
/// so a pointer built from the same raw offset always lands on the same
/// buffer slot on both the native and traced sides.
template <typename T>
int clampIndexMod(T raw, int modulus) {
	uint64_t u;
	if constexpr (std::is_floating_point_v<T>) {
		u = clampFloatToInt<T, uint64_t>(raw);
	} else if constexpr (std::is_same_v<T, bool>) {
		// See clampTripCount's bool branch: make_unsigned_t<bool> is
		// ill-formed, and bool is already a non-negative 0/1 value.
		u = static_cast<uint64_t>(raw);
	} else {
		u = static_cast<uint64_t>(static_cast<std::make_unsigned_t<T>>(raw));
	}
	return static_cast<int>(u % static_cast<uint64_t>(modulus));
}

/// Reduce a raw pointer-offset value of type T to a defined index in
/// [0, BUFFER_ELEMS) -- the fixed-modulus case of clampIndexMod, used by the
/// innermost (bare-`PtrBase`-anchored) pointer-domain hop.
template <typename T>
int clampBufferIndex(T raw) {
	return clampIndexMod<T>(raw, BUFFER_ELEMS);
}

/// Mutable per-evaluation scratch state, separate from the read-only kernel
/// `args`: the stack of enclosing Loop frames, innermost last. LoopIndex /
/// LoopAcc always read `loopStack.back()` -- nesting is plain shadowing, the
/// generator guarantees the stack is non-empty wherever they appear.
template <typename T>
struct LoopFrame {
	T index;
	T acc;
};

/// One signal frame per enclosing *breakable* (Loop/While, never StaticLoop --
/// see generateNode's breakDepth comment in Ast.hpp) loop, innermost last.
/// Kind::LoopBreak/LoopContinue set a flag on `signalStack.back()`; the
/// enclosing Loop/While case checks and clears it right after each iteration's
/// body finishes. A dedicated stack (rather than one flat pair of flags) is
/// what keeps a signal generated inside a nested breakable loop from leaking
/// into an outer loop's own check -- each loop only ever sees its own frame.
struct LoopSignal {
	bool breakRequested = false;
	bool continueRequested = false;
};

/// The shared buffer every generated program's pointer-domain nodes index
/// into (see Kind::PtrBase in Ast.hpp). A raw, non-owning pointer: the
/// harness owns the storage and resets its contents between the native-oracle
/// run and each backend run so Store side effects from one run never leak
/// into the next.
template <typename T>
struct EvalContext {
	std::vector<LoopFrame<T>> loopStack;
	std::vector<LoopSignal> signalStack;
	std::array<T, BUFFER_ELEMS>* memory = nullptr;
	/// The variables of a program of the extended grammar (Kind::Seq in Ast.hpp); a pointer is its buffer index.
	std::array<T, NUM_VARS> vars {};
	std::array<int, NUM_PTR_VARS> ptrVars {0, BUFFER_ELEMS - 1};
};

template <typename T>
T evalNativeGeneric(const Ast& ast, int idx, std::span<const T> args, EvalContext<T>& ctx);

template <typename T>
T evalNativeCall(const Ast& ast, const Node& n, std::span<const T> args, EvalContext<T>& ctx);

/// Evaluate a pointer-domain node (Kind::PtrBase/PtrAdd/PtrSub, see Ast.hpp)
/// to a buffer index. Always in [0, BUFFER_ELEMS) by construction.
///
/// When kid[0] is a bare Kind::PtrBase leaf (the common, original single-hop
/// shape), this reduces to exactly the historical fixed-anchor formulas:
/// PtrAdd anchors at index 0 and PtrSub at BUFFER_ELEMS - 1, each spanning the
/// full buffer via clampBufferIndex. When kid[0] is itself a nested
/// PtrAdd/PtrSub (generatePtrNode may nest up to PTR_MAX_HOPS deep), its
/// index is evaluated recursively -- always already in [0, BUFFER_ELEMS) by
/// induction -- and this hop's offset is instead reduced modulo however much
/// room is actually left between that index and the relevant buffer edge
/// (clampIndexMod with a runtime-computed modulus), so the composed index
/// can never escape [0, BUFFER_ELEMS) regardless of nesting depth.
template <typename T>
int evalNativePtr(const Ast& ast, int idx, std::span<const T> args, EvalContext<T>& ctx) {
	const Node& n = ast.nodes[idx];
	switch (n.kind) {
	case Kind::PtrVar:
		return ctx.ptrVars[varOf(n.imm)];
	case Kind::PtrVarSet: {
		const int p = evalNativePtr<T>(ast, n.kid[0], args, ctx);
		return ctx.ptrVars[varOf(n.imm)] = p;
	}
	case Kind::PtrVarMove: {
		const int p = evalNativePtr<T>(ast, n.kid[0], args, ctx);
		return std::exchange(ctx.ptrVars[varOf(n.imm)], p);
	}
	case Kind::PtrVarSwap:
		std::swap(ctx.ptrVars[0], ctx.ptrVars[1]);
		return ctx.ptrVars[0];
	case Kind::PtrVarStep: {
		int& q = ctx.ptrVars[varOf(n.imm)];
		const int old = q;
		if (stepIsDecrement(n.imm)) {
			q -= q > 0 ? 1 : 0;
		} else {
			q += q < BUFFER_ELEMS - 1 ? 1 : 0;
		}
		return stepIsPostfix(n.imm) ? old : q;
	}
	case Kind::PtrVarMoveBy: {
		const T rawOffset = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		int& q = ctx.ptrVars[varOf(n.imm)];
		return q += flagOf(n.imm) ? -clampIndexMod<T>(rawOffset, q + 1) : clampIndexMod<T>(rawOffset, BUFFER_ELEMS - q);
	}
	case Kind::PtrVarCast: {
		const T rawOffset = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		const int q = ctx.ptrVars[varOf(n.imm)];
		return q + clampIndexMod<T>(rawOffset, BUFFER_ELEMS - q);
	}
	case Kind::PtrAdd: {
		const T rawOffset = evalNativeGeneric<T>(ast, n.kid[1], args, ctx);
		if (ast.nodes[n.kid[0]].kind == Kind::PtrBase) {
			return clampBufferIndex<T>(rawOffset);
		}
		const int baseIndex = evalNativePtr<T>(ast, n.kid[0], args, ctx);
		const int capacity = BUFFER_ELEMS - baseIndex; // room left below the buffer's upper edge, always >= 1
		return baseIndex + clampIndexMod<T>(rawOffset, capacity);
	}
	case Kind::PtrSub: {
		const T rawOffset = evalNativeGeneric<T>(ast, n.kid[1], args, ctx);
		if (ast.nodes[n.kid[0]].kind == Kind::PtrBase) {
			return (BUFFER_ELEMS - 1) - clampBufferIndex<T>(rawOffset);
		}
		const int baseIndex = evalNativePtr<T>(ast, n.kid[0], args, ctx);
		const int capacity = baseIndex + 1; // room left above index 0, always >= 1
		return baseIndex - clampIndexMod<T>(rawOffset, capacity);
	}
	case Kind::PtrBase:
	default:
		return 0;
	}
}

/// Shared body of the six Ptr* comparison kinds: both native evaluators
/// (formerly evalNativeInt/evalNativeFloat, now a single evalNativeGeneric)
/// reduced their pointer-domain kids to plain buffer indices and compared
/// those, so the comparison itself never depended on T -- pulled out once
/// here instead of appearing twice.
inline bool comparePtrIndices(Kind kind, int a, int b) {
	switch (kind) {
	case Kind::PtrEq:
		return a == b;
	case Kind::PtrNe:
		return a != b;
	case Kind::PtrLt:
		return a < b;
	case Kind::PtrLe:
		return a <= b;
	case Kind::PtrGt:
		return a > b;
	default: // Kind::PtrGe
		return a >= b;
	}
}

/// The value of `l kind r` for the binary operators, comparisons and logical operators, with the operands made safe as
/// described at the top of this file. The compound assignments of the extended grammar use it too: C++ defines
/// `v op= r` as `v = v op r`.
template <typename T>
T nativeBinary(Kind kind, T l, T r) {
	switch (kind) {
	case Kind::Add:
		if constexpr (std::is_floating_point_v<T>) {
			return static_cast<T>(l + r);
		} else if constexpr (std::is_signed_v<T>) {
			return wrappingAdd<T>(l, r);
		} else {
			return static_cast<T>(l + r);
		}
	case Kind::Sub:
		if constexpr (std::is_floating_point_v<T>) {
			return static_cast<T>(l - r);
		} else if constexpr (std::is_signed_v<T>) {
			return wrappingSub<T>(l, r);
		} else {
			return static_cast<T>(l - r);
		}
	case Kind::Mul:
		if constexpr (std::is_floating_point_v<T>) {
			return static_cast<T>(l * r);
		} else {
			return wrappingMul<T>(l, r);
		}
	case Kind::Div:
		if constexpr (std::is_floating_point_v<T>) {
			return static_cast<T>(l / r); // well-defined IEEE 754: produces +-inf / NaN for r == 0
		} else {
			if (edgeArithmeticMode()) {
				return checkedDivRem<T>(l, r, false);
			}
			return static_cast<T>(l / safeDivisor<T>(r));
		}
	case Kind::Mod:
		if constexpr (!std::is_floating_point_v<T>) {
			if (edgeArithmeticMode()) {
				return checkedDivRem<T>(l, r, true);
			}
			return static_cast<T>(l % safeDivisor<T>(r));
		} else {
			__builtin_unreachable();
		}
	case Kind::And:
		if constexpr (!std::is_floating_point_v<T>) {
			return static_cast<T>(l & r);
		} else {
			__builtin_unreachable();
		}
	case Kind::Or:
		if constexpr (!std::is_floating_point_v<T>) {
			return static_cast<T>(l | r);
		} else {
			__builtin_unreachable();
		}
	case Kind::Xor:
		if constexpr (!std::is_floating_point_v<T>) {
			return static_cast<T>(l ^ r);
		} else {
			__builtin_unreachable();
		}
	case Kind::Shl:
		if constexpr (!std::is_floating_point_v<T>) {
			if (edgeArithmeticMode()) {
				return maskedShift<T>(l, r, true);
			}
			return static_cast<T>(l << (r & T(sizeof(T) * 8 - 1)));
		} else {
			__builtin_unreachable();
		}
	case Kind::Shr:
		if constexpr (!std::is_floating_point_v<T>) {
			if (edgeArithmeticMode()) {
				return maskedShift<T>(l, r, false);
			}
			return static_cast<T>(l >> (r & T(sizeof(T) * 8 - 1)));
		} else {
			__builtin_unreachable();
		}
	// LAnd/LOr sit in this binary tail so l and r are both already evaluated
	// unconditionally -- deliberate, see the Kind::LAnd comment in Ast.hpp.
	case Kind::LAnd:
		return (l != T(0)) && (r != T(0)) ? T(1) : T(0);
	case Kind::LOr:
		return (l != T(0)) || (r != T(0)) ? T(1) : T(0);
	case Kind::Eq:
		return l == r ? T(1) : T(0);
	case Kind::Ne:
		return l != r ? T(1) : T(0);
	case Kind::Lt:
		return l < r ? T(1) : T(0);
	case Kind::Le:
		return l <= r ? T(1) : T(0);
	case Kind::Gt:
		return l > r ? T(1) : T(0);
	case Kind::Ge:
		return l >= r ? T(1) : T(0);
	default:
		return T(0); // unreachable
	}
}

/// ++ or -- of @p v, which wraps like the other signed arithmetic.
template <typename T>
T nativeStepped(uint64_t imm, T v) {
	return nativeBinary<T>(stepIsDecrement(imm) ? Kind::Sub : Kind::Add, v, T(1));
}

/// The number of elements of a MemMove, MemFill or MemCompare: at most @p room, which @p raw reduces.
template <typename T>
int memoryLength(T raw, int room) {
	return clampIndexMod<T>(raw, room + 1);
}

/// The elements that ranges at the indices @p a and @p b have at most in the buffer, and what is left of that if they
/// may not overlap.
inline int commonRoom(int a, int b, bool disjoint) {
	const int room = BUFFER_ELEMS - std::max(a, b);
	return disjoint ? std::min(room, std::abs(a - b)) : room;
}

/// How Kind::LocalStruct makes one value of two fields; asymmetric, so that exchanged fields show.
template <typename T>
T combineFields(T a, T b) {
	if constexpr (std::is_same_v<T, bool>) {
		return a && !b;
	} else {
		return nativeBinary<T>(Kind::Sub, a, b);
	}
}

/// The nodes from Kind::LoadAs on: memory as another type and as bytes, calls through pointers and calls that throw,
/// objects on the stack, library functions, and loops over columns.
template <typename T>
T evalNativeRuntime(const Ast& ast, const Node& n, std::span<const T> args, EvalContext<T>& ctx) {
	const auto value = [&](int kid) {
		return evalNativeGeneric<T>(ast, n.kid[kid], args, ctx);
	};
	const auto index = [&](int kid) {
		return evalNativePtr<T>(ast, n.kid[kid], args, ctx);
	};
	T* const memory = ctx.memory->data();
	switch (n.kind) {
	case Kind::LoadAs: {
		const T whole = memory[index(0)];
		return dispatchAnyType(accessType(n.imm), [&]<typename U>() -> T {
			if constexpr (sizeof(U) > sizeof(T)) {
				__builtin_unreachable();
			} else {
				if (whole != whole) {
					return T(0);
				}
				U part;
				std::memcpy(&part, reinterpret_cast<const char*>(&whole) + accessLane(n.imm) * sizeof(U), sizeof(U));
				return convertClamped<U, T>(part);
			}
		});
	}
	case Kind::StoreAs: {
		const int i = index(0);
		const T v = value(1);
		return dispatchAnyType(accessType(n.imm), [&]<typename U>() -> T {
			if constexpr (sizeof(U) > sizeof(T)) {
				__builtin_unreachable();
			} else {
				const U part = v != v ? U(0) : convertClamped<T, U>(v);
				std::memcpy(reinterpret_cast<char*>(memory + i) + accessLane(n.imm) * sizeof(U), &part, sizeof(U));
				return convertClamped<U, T>(part);
			}
		});
	}
	case Kind::MemMove: {
		const int to = index(0);
		const int from = index(1);
		const int length = memoryLength<T>(value(2), commonRoom(to, from, flagOf(n.imm)));
		std::memmove(memory + to, memory + from, static_cast<size_t>(length) * sizeof(T));
		return memory[to];
	}
	case Kind::MemFill: {
		const int to = index(0);
		const int length = memoryLength<T>(value(1), BUFFER_ELEMS - to);
		std::memset(static_cast<void*>(memory + to), static_cast<int>(n.imm), static_cast<size_t>(length) * sizeof(T));
		return memory[to];
	}
	case Kind::MemCompare: {
		const int a = index(0);
		const int b = index(1);
		const int length = memoryLength<T>(value(2), commonRoom(a, b, false));
		const int order = std::memcmp(memory + a, memory + b, static_cast<size_t>(length) * sizeof(T));
		return static_cast<T>((order > 0) - (order < 0));
	}
	case Kind::CallIndirect: {
		const T choice = value(0);
		const T a = value(1);
		const T b = value(2);
		return choice != T(0) ? calleeMix<T>(a, b) : calleeMin<T>(a, b);
	}
	case Kind::CallMayThrow:
		return calleeMayThrow<T>(value(0));
	case Kind::Scoped: {
		const int i = index(0);
		const T atExit = value(1);
		const ScopeGuard<T> guard(memory + i, atExit);
		return value(2);
	}
	case Kind::LocalStruct: {
		const T first = value(0);
		const T second = value(1);
		return static_cast<LocalStructOp>(n.imm) == LocalStructOp::Escape ? combineFields<T>(second, first)
		                                                                  : combineFields<T>(first, second);
	}
	case Kind::LibUnary:
		return nativeLibUnary<T>(static_cast<LibUnary>(n.imm), value(0));
	case Kind::LibBinary: {
		const T l = value(0);
		return nativeLibBinary<T>(static_cast<LibBinary>(n.imm), l, value(1));
	}
	case Kind::LibTernary: {
		const T a = value(0);
		const T b = value(1);
		return nativeLibTernary<T>(a, b, value(2));
	}
	case Kind::Overflow: {
		const T l = value(0);
		return nativeOverflow<T>(static_cast<OverflowOp>(n.imm), l, value(1));
	}
	case Kind::ShiftRotate: {
		const T v = value(0);
		if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
			return static_cast<T>(std::rotl(static_cast<std::make_unsigned_t<T>>(v), static_cast<int>(n.imm)));
		} else {
			__builtin_unreachable();
		}
	}
	case Kind::ColumnLoop: {
		T* const p = memory + index(0);
		T* const q = memory + index(1);
		const T x = value(2);
		const auto rows = BUFFER_ELEMS - std::max(p - memory, q - memory);
		const auto form = static_cast<ColumnLoopOp>(varOf(n.imm));
		T acc = x;
		int count = 0;
		for (std::ptrdiff_t i = 0; i < rows; ++i) {
			switch (form) {
			case ColumnLoopOp::Update:
				p[i] = nativeBinary<T>(opOf(n.imm), p[i], x);
				break;
			case ColumnLoopOp::Transform:
				p[i] = nativeBinary<T>(opOf(n.imm), q[i], x);
				break;
			case ColumnLoopOp::SumIf:
			case ColumnLoopOp::SumSelect:
				acc = q[i] < x ? nativeBinary<T>(Kind::Add, acc, q[i]) : acc;
				break;
			case ColumnLoopOp::Append:
				if (q[i] < x) {
					p[count++] = q[i];
				}
				break;
			}
		}
		return form == ColumnLoopOp::Append ? static_cast<T>(count) : acc;
	}
	default:
		__builtin_unreachable();
	}
}

/// The nodes of the extended grammar that have a value, see Kind::Seq in Ast.hpp.
template <typename T>
T evalNativeExtended(const Ast& ast, const Node& n, std::span<const T> args, EvalContext<T>& ctx) {
	const auto value = [&](int kid) {
		return evalNativeGeneric<T>(ast, n.kid[kid], args, ctx);
	};
	const auto element = [&](int kid) -> T& {
		return (*ctx.memory)[static_cast<size_t>(evalNativePtr<T>(ast, n.kid[kid], args, ctx))];
	};
	switch (n.kind) {
	case Kind::Seq:
		value(0);
		return value(1);
	case Kind::VarGet:
		return ctx.vars[varOf(n.imm)];
	case Kind::VarSet: {
		const T v = value(0);
		return ctx.vars[varOf(n.imm)] = v;
	}
	case Kind::VarStep: {
		T& var = ctx.vars[varOf(n.imm)];
		const T old = var;
		var = nativeStepped<T>(n.imm, var);
		return stepIsPostfix(n.imm) ? old : var;
	}
	case Kind::VarAssign: {
		const T r = value(0);
		T& var = ctx.vars[varOf(n.imm)];
		return var = nativeBinary<T>(opOf(n.imm), var, r);
	}
	case Kind::VarAssignMem: {
		const T r = element(0);
		T& var = ctx.vars[varOf(n.imm)];
		return var = nativeBinary<T>(opOf(n.imm), var, r);
	}
	case Kind::VarMove: {
		const T v = value(0);
		return std::exchange(ctx.vars[varOf(n.imm)], v);
	}
	case Kind::VarSwap:
		std::swap(ctx.vars[varOf(n.imm)], ctx.vars[(varOf(n.imm) + 1) % NUM_VARS]);
		return ctx.vars[varOf(n.imm)];
	case Kind::MemStep: {
		T& target = element(0);
		const T old = target;
		target = nativeStepped<T>(n.imm, target);
		return stepIsPostfix(n.imm) ? old : target;
	}
	case Kind::MemAssign: {
		T& target = element(0);
		const T r = value(1);
		return target = nativeBinary<T>(opOf(n.imm), target, r);
	}
	case Kind::MemAssignMem: {
		T& target = element(0);
		const T& source = element(1);
		return target = nativeBinary<T>(opOf(n.imm), target, source);
	}
	case Kind::MemBinary: {
		const T& operand = element(0);
		const T other = value(1);
		return flagOf(n.imm) ? nativeBinary<T>(opOf(n.imm), other, operand)
		                     : nativeBinary<T>(opOf(n.imm), operand, other);
	}
	case Kind::SelectMixed: {
		const bool cond = value(0) != T(0);
		const T same = value(1);
		const T raw = value(2);
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable(); // not in EXT_BOOL_KINDS
		} else {
			return dispatchAnyType(static_cast<TypeId>(n.imm & 0xFF), [&]<typename U>() -> T {
				using Common = std::common_type_t<T, U>;
				const U other = convertClamped<T, U>(raw);
				const Common result = cond != flagOf(n.imm) ? static_cast<Common>(same) : static_cast<Common>(other);
				return convertClamped<Common, T>(result);
			});
		}
	}
	case Kind::TruthNot:
		return static_cast<T>(!value(0));
	case Kind::TruthAnd:
	case Kind::TruthOr: {
		const bool l = static_cast<bool>(value(0));
		const bool r = static_cast<bool>(value(1));
		return static_cast<T>(n.kind == Kind::TruthAnd ? l && r : l || r);
	}
	case Kind::TruthIf: { // as Kind::If: the else arm always, the then arm if the condition holds
		const T c = value(0);
		const T e = value(2);
		return c ? value(1) : e;
	}
	case Kind::PtrDiff: {
		const int a = evalNativePtr<T>(ast, n.kid[0], args, ctx);
		const int b = evalNativePtr<T>(ast, n.kid[1], args, ctx);
		return static_cast<T>(a - b);
	}
	case Kind::IndexedLoad:
	case Kind::IndexedAssign: {
		T& index = element(0);
		const int i = clampBufferIndex<T>(value(1));
		const T r = n.kind == Kind::IndexedAssign ? value(2) : T(0);
		index = static_cast<T>(i);
		T& target = (*ctx.memory)[static_cast<size_t>(i)];
		if (n.kind == Kind::IndexedAssign) {
			target = nativeBinary<T>(opOf(n.imm), target, r);
		}
		return target;
	}
	default:
		return evalNativeRuntime<T>(ast, n, args, ctx);
	}
}

/// Single evaluator for both the integer and float domains. The two used to
/// be separate functions (evalNativeInt/evalNativeFloat) that duplicated
/// every control-flow, memory, call and comparison case verbatim -- the
/// exact kind of duplication that let the Select short-circuit bug (see
/// README.md) need fixing in two places instead of one. The domain still
/// matters for a handful of operations (float has no bitwise/modulo ops;
/// signed integer arithmetic needs the wraparound helpers; float division
/// needs no non-zero-divisor guard), so those cases branch internally via
/// `if constexpr` -- the same pattern already used by safeDivisor/castThrough
/// above -- rather than being split back into two functions.
template <typename T>
T evalNativeGeneric(const Ast& ast, int idx, std::span<const T> args, EvalContext<T>& ctx) {
	const Node& n = ast.nodes[idx];
	if (isExtended(n.kind)) {
		return evalNativeExtended<T>(ast, n, args, ctx);
	}
	switch (n.kind) {
	case Kind::Const:
		return unpackImm<T>(n.imm);
	case Kind::Param:
		return args[n.imm % args.size()];
	case Kind::LoopIndex:
		return ctx.loopStack.back().index;
	case Kind::LoopAcc:
		return ctx.loopStack.back().acc;
	case Kind::Call:
		return evalNativeCall<T>(ast, n, args, ctx);
	case Kind::Select: {
		// Both branches are evaluated unconditionally, matching the traced
		// kernel's `select(cond, t, f)` (a data mux, not real branching -- see
		// EvalNautilus.hpp). This must hold even though a plain C++ ternary
		// would short-circuit: now that Store can appear inside t/f, only
		// evaluating one side here would silently skip the other's memory
		// side effect while the traced kernel still performs it, breaking
		// oracle/traced parity for any program that stores inside a Select
		// branch.
		const T c = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		const T t = evalNativeGeneric<T>(ast, n.kid[1], args, ctx);
		const T f = evalNativeGeneric<T>(ast, n.kid[2], args, ctx);
		return c != T(0) ? t : f;
	}
	case Kind::If: {
		const T c = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		// Mirror the traced kernel: the else-branch is evaluated unconditionally,
		// the then-branch only when the condition holds.
		const T e = evalNativeGeneric<T>(ast, n.kid[2], args, ctx);
		return c != T(0) ? evalNativeGeneric<T>(ast, n.kid[1], args, ctx) : e;
	}
	case Kind::Loop: {
		const T rawCount = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		const int trips = clampTripCount<T>(rawCount);
		T acc = evalNativeGeneric<T>(ast, n.kid[1], args, ctx);
		ctx.signalStack.push_back(LoopSignal {});
		for (int i = 0; i < trips; ++i) {
			ctx.loopStack.push_back(LoopFrame<T> {static_cast<T>(i), acc});
			acc = evalNativeGeneric<T>(ast, n.kid[2], args, ctx);
			ctx.loopStack.pop_back();
			LoopSignal& sig = ctx.signalStack.back();
			const bool doBreak = sig.breakRequested;
			const bool doContinue = sig.continueRequested;
			sig.breakRequested = false;
			sig.continueRequested = false;
			if (doBreak) {
				break;
			}
			if (doContinue) {
				continue;
			}
		}
		ctx.signalStack.pop_back();
		return acc;
	}
	// Runtime-computed, unclamped-condition fold (see Kind::While in
	// Ast.hpp): the trip cap bounds the *for* below regardless of what cond
	// evaluates to, so termination never depends on the data-dependent
	// condition -- only how many of the (up to) LOOP_MAX_TRIPS iterations
	// actually run does.
	case Kind::While: {
		T acc = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		ctx.signalStack.push_back(LoopSignal {});
		for (int trips = 0; trips < LOOP_MAX_TRIPS; ++trips) {
			ctx.loopStack.push_back(LoopFrame<T> {static_cast<T>(trips), acc});
			const T condVal = evalNativeGeneric<T>(ast, n.kid[1], args, ctx);
			if (condVal == T(0)) {
				ctx.loopStack.pop_back();
				break;
			}
			acc = evalNativeGeneric<T>(ast, n.kid[2], args, ctx);
			ctx.loopStack.pop_back();
			LoopSignal& sig = ctx.signalStack.back();
			const bool doBreak = sig.breakRequested;
			const bool doContinue = sig.continueRequested;
			sig.breakRequested = false;
			sig.continueRequested = false;
			if (doBreak) {
				break;
			}
			if (doContinue) {
				continue;
			}
		}
		ctx.signalStack.pop_back();
		return acc;
	}
	// Conditional early exit: `value` is always evaluated (side-effect
	// parity, same convention as Select), and if `cond` fires, the innermost
	// breakable loop's signal is set instead of returning `value`.
	case Kind::LoopBreak: {
		const T c = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		if (c != T(0)) {
			ctx.signalStack.back().breakRequested = true;
			return ctx.loopStack.back().acc;
		}
		return evalNativeGeneric<T>(ast, n.kid[1], args, ctx);
	}
	// Conditional skip-to-next-iteration: same shape as LoopBreak, but
	// signals continue instead of break.
	case Kind::LoopContinue: {
		const T c = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		if (c != T(0)) {
			ctx.signalStack.back().continueRequested = true;
			return ctx.loopStack.back().acc;
		}
		return evalNativeGeneric<T>(ast, n.kid[1], args, ctx);
	}
	case Kind::StaticLoop: {
		const int trips = static_cast<int>(n.imm);
		T acc = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		for (int i = 0; i < trips; ++i) {
			ctx.loopStack.push_back(LoopFrame<T> {static_cast<T>(i), acc});
			acc = evalNativeGeneric<T>(ast, n.kid[1], args, ctx);
			ctx.loopStack.pop_back();
		}
		return acc;
	}
	case Kind::Neg: {
		const T v = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		if constexpr (std::is_floating_point_v<T>) {
			return static_cast<T>(-v);
		} else if constexpr (std::is_signed_v<T>) {
			return wrappingNeg<T>(v);
		} else {
			return static_cast<T>(-v);
		}
	}
	case Kind::Not: {
		const T v = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
		// Bool domain: Not means logical negation (see BOOL_KINDS in
		// Ast.hpp) -- `~` on a promoted 0/1 int is never zero either way, so
		// it wouldn't compute a meaningful complement. Integer domain only
		// otherwise (FLOAT_KINDS never generates Not); guarded so the
		// bitwise-complement expression doesn't need to compile for float T.
		if constexpr (std::is_same_v<T, bool>) {
			return static_cast<T>(!v);
		} else if constexpr (!std::is_floating_point_v<T>) {
			return static_cast<T>(~v);
		} else {
			__builtin_unreachable();
		}
	}
	case Kind::LNot:
		return evalNativeGeneric<T>(ast, n.kid[0], args, ctx) == T(0) ? T(1) : T(0);
	case Kind::Cast:
		return castThrough<T>(evalNativeGeneric<T>(ast, n.kid[0], args, ctx), static_cast<TypeId>(n.imm));
	case Kind::Load: {
		const int i = evalNativePtr<T>(ast, n.kid[0], args, ctx);
		return (*ctx.memory)[static_cast<size_t>(i)];
	}
	case Kind::Store: {
		const int i = evalNativePtr<T>(ast, n.kid[0], args, ctx);
		const T v = evalNativeGeneric<T>(ast, n.kid[1], args, ctx);
		(*ctx.memory)[static_cast<size_t>(i)] = v;
		return v;
	}
	case Kind::PtrToInt: {
		const int i = evalNativePtr<T>(ast, n.kid[0], args, ctx);
		return static_cast<T>(reinterpret_cast<uintptr_t>(&(*ctx.memory)[static_cast<size_t>(i)]));
	}
	case Kind::PtrEq:
	case Kind::PtrNe:
	case Kind::PtrLt:
	case Kind::PtrLe:
	case Kind::PtrGt:
	case Kind::PtrGe: {
		const int a = evalNativePtr<T>(ast, n.kid[0], args, ctx);
		const int b = evalNativePtr<T>(ast, n.kid[1], args, ctx);
		return comparePtrIndices(n.kind, a, b) ? T(1) : T(0);
	}
	default:
		break;
	}

	const T l = evalNativeGeneric<T>(ast, n.kid[0], args, ctx);
	const T r = evalNativeGeneric<T>(ast, n.kid[1], args, ctx);
	return nativeBinary<T>(n.kind, l, r);
}

/// Evaluate a Kind::Call node: fetch its kids according to the selected
/// callee's CallDescriptor (Callees.hpp) -- identical layout logic to the
/// generator (Ast.hpp) and evalNautilusCall (EvalNautilus.hpp) -- then invoke
/// the same native instantiation the traced kernel calls through
/// nautilus::invoke(). Pulled out of evalNativeGeneric's shared binary tail
/// because arity/kid layout now varies per callee instead of always being a
/// fixed two value-domain kids.
template <typename T>
T evalNativeCall(const Ast& ast, const Node& n, std::span<const T> args, EvalContext<T>& ctx) {
	const CallDescriptor callDesc = calleeDescriptor(n.imm);
	const int vStart = callValueKidStart(callDesc);
	T v[3] = {};
	for (int i = 0; i < callDesc.arity; ++i) {
		v[i] = evalNativeGeneric<T>(ast, n.kid[vStart + i], args, ctx);
	}
	switch (n.imm % NUM_CALLEES) {
	case 0:
		return calleeMix<T>(v[0], v[1]);
	case 1:
		return calleeMin<T>(v[0], v[1]);
	case 2:
		return calleeConstSeven<T>();
	case 3:
		return calleeUnary<T>(v[0]);
	case 4:
		return calleeSum3<T>(v[0], v[1], v[2]);
	case 5:
		return calleeMixedTypes<T>(v[0], toCrossNative<T>(v[1]));
	case 6:
		return static_cast<T>(calleeNarrowReturn<T>(v[0], v[1]));
	case 7:
		// void return: the node's value is its first value-domain kid,
		// mirroring how Kind::Store evaluates to the value it wrote.
		calleeVoidNoop<T>(v[0], v[1]);
		return v[0];
	default: { // ptrSwap: kid[0] is the pointer-domain kid, v[0] is the value written.
		const int i = evalNativePtr<T>(ast, n.kid[0], args, ctx);
		return calleePtrSwap<T>(&(*ctx.memory)[static_cast<size_t>(i)], v[0]);
	}
	}
}

} // namespace detail

template <typename T>
T evalNative(const Ast& ast, std::span<const T> args, std::array<T, BUFFER_ELEMS>& memory) {
	detail::EvalContext<T> ctx;
	ctx.memory = &memory;
	for (int i = 0; i < NUM_VARS; ++i) {
		ctx.vars[static_cast<size_t>(i)] = args[static_cast<size_t>(i) % args.size()];
	}
	const T result = detail::evalNativeGeneric<T>(ast, ast.root, args, ctx);
	// what usesVars and usesPtrVars in Ast.hpp say, in this order
	if (usesPtrVars(ast)) {
		const T first = memory[static_cast<size_t>(ctx.ptrVars[0])];
		const T second = memory[static_cast<size_t>(ctx.ptrVars[1])];
		memory[3] = first;
		memory[4] = second;
	}
	if (usesVars(ast)) {
		std::copy(ctx.vars.begin(), ctx.vars.end(), memory.begin() + 5);
	}
	return result;
}

namespace detail {

template <typename E>
bool compareEnums(Kind kind, E l, E r) {
	switch (kind) {
	case Kind::Eq:
		return l == r;
	case Kind::Ne:
		return l != r;
	case Kind::Lt:
		return l < r;
	case Kind::Le:
		return l <= r;
	case Kind::Gt:
		return l > r;
	default: // Kind::Ge
		return l >= r;
	}
}

/// Native oracle for the enum domain (see generateEnumAst). @p Element is what the buffer holds: the enum, or its
/// underlying type in the original grammar. Loads and stores always use the first element.
template <typename E, typename Element>
struct NativeEnumEvaluator {
	const Ast& ast;
	const std::array<E, ENUM_NUM_PARAMS>& args;
	std::array<Element, BUFFER_ELEMS>& memory;
	std::array<E, NUM_VARS> vars;

	E eval(int idx) {
		const Node& n = ast.nodes[idx];
		switch (n.kind) {
		case Kind::Const:
			return unpackImm<E>(n.imm);
		case Kind::Param:
			return args[n.imm % ENUM_NUM_PARAMS];
		case Kind::Load:
			return static_cast<E>(memory[0]);
		case Kind::Store: {
			const E v = eval(n.kid[1]);
			memory[0] = static_cast<Element>(v);
			return v;
		}
		case Kind::Eq:
		case Kind::Ne:
		case Kind::Lt:
		case Kind::Le:
		case Kind::Gt:
		case Kind::Ge: {
			const E l = eval(n.kid[0]);
			const E r = eval(n.kid[1]);
			return static_cast<E>(compareEnums(n.kind, l, r));
		}
		case Kind::MemBinary: {
			const E other = eval(n.kid[1]);
			const E element = static_cast<E>(memory[0]);
			return static_cast<E>(flagOf(n.imm) ? compareEnums(opOf(n.imm), other, element)
			                                    : compareEnums(opOf(n.imm), element, other));
		}
		case Kind::Select: {
			const E c = eval(n.kid[0]);
			const E t = eval(n.kid[1]);
			const E f = eval(n.kid[2]);
			return c != E(0) ? t : f;
		}
		case Kind::If: {
			const E c = eval(n.kid[0]);
			const E e = eval(n.kid[2]);
			return c != E(0) ? eval(n.kid[1]) : e;
		}
		case Kind::EnumCast: {
			const E v = eval(n.kid[0]);
			return dispatchIntType(static_cast<TypeId>(n.imm),
			                       [&]<typename To>() -> E { return static_cast<E>(static_cast<To>(v)); });
		}
		case Kind::Seq:
			eval(n.kid[0]);
			return eval(n.kid[1]);
		case Kind::VarGet:
			return vars[varOf(n.imm)];
		case Kind::VarSet: {
			const E v = eval(n.kid[0]);
			return vars[varOf(n.imm)] = v;
		}
		case Kind::VarMove: {
			const E v = eval(n.kid[0]);
			return std::exchange(vars[varOf(n.imm)], v);
		}
		case Kind::VarSwap:
			std::swap(vars[varOf(n.imm)], vars[(varOf(n.imm) + 1) % NUM_VARS]);
			return vars[varOf(n.imm)];
		default:
			__builtin_unreachable();
		}
	}
};

} // namespace detail

template <typename E, typename Element>
E evalNativeEnum(const Ast& ast, const std::array<E, ENUM_NUM_PARAMS>& args,
                 std::array<Element, BUFFER_ELEMS>& memory) {
	static_assert(ENUM_NUM_PARAMS == NUM_VARS);
	detail::NativeEnumEvaluator<E, Element> evaluator {ast, args, memory, args};
	const E result = evaluator.eval(ast.root);
	if (usesVars(ast)) {
		for (size_t i = 0; i < NUM_VARS; ++i) {
			memory[5 + i] = static_cast<Element>(evaluator.vars[i]);
		}
	}
	return result;
}

} // namespace nautilus::fuzz
