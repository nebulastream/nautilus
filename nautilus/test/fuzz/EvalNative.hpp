#pragma once

#include "Ast.hpp"
#include "Callees.hpp"
#include "Types.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <span>
#include <type_traits>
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

template <typename T>
T wrappingMul(T a, T b) {
	using U = std::make_unsigned_t<T>;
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
	switch (n.kind) {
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
		} else if constexpr (std::is_signed_v<T>) {
			return wrappingMul<T>(l, r);
		} else {
			return static_cast<T>(l * r);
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
	return detail::evalNativeGeneric<T>(ast, ast.root, args, ctx);
}

namespace detail {

/// Native oracle for the enum domain (see generateFuzzEnumAst): the AST only
/// ever contains Const/Param/Eq/Ne/Load/Store, so this is a small, bespoke
/// evaluator rather than another evalNativeGeneric<T> instantiation. Load/
/// Store always target the buffer's base slot -- generateEnumNode never
/// builds a PtrAdd/PtrSub offset -- and the buffer is of FuzzEnum's
/// underlying integer type, mirroring evalNautilusFuzzEnum's traced buffer
/// (see EvalNautilus.hpp for why: val<enum*> can't be dereferenced at all).
inline FuzzEnum evalNativeFuzzEnumGeneric(const Ast& ast, int idx, const std::array<FuzzEnum, ENUM_NUM_PARAMS>& args,
                                          std::array<std::underlying_type_t<FuzzEnum>, BUFFER_ELEMS>& memory) {
	const Node& n = ast.nodes[idx];
	switch (n.kind) {
	case Kind::Const:
		return unpackImm<FuzzEnum>(n.imm);
	case Kind::Param:
		return args[n.imm % ENUM_NUM_PARAMS];
	case Kind::Load:
		return static_cast<FuzzEnum>(memory[0]);
	case Kind::Store: {
		const FuzzEnum v = evalNativeFuzzEnumGeneric(ast, n.kid[1], args, memory);
		memory[0] = static_cast<std::underlying_type_t<FuzzEnum>>(v);
		return v;
	}
	case Kind::Eq: {
		const FuzzEnum l = evalNativeFuzzEnumGeneric(ast, n.kid[0], args, memory);
		const FuzzEnum r = evalNativeFuzzEnumGeneric(ast, n.kid[1], args, memory);
		return l == r ? FuzzEnum(1) : FuzzEnum(0);
	}
	case Kind::Ne: {
		const FuzzEnum l = evalNativeFuzzEnumGeneric(ast, n.kid[0], args, memory);
		const FuzzEnum r = evalNativeFuzzEnumGeneric(ast, n.kid[1], args, memory);
		return l != r ? FuzzEnum(1) : FuzzEnum(0);
	}
	default:
		return FuzzEnum(0); // unreachable
	}
}

} // namespace detail

inline FuzzEnum evalNativeFuzzEnum(const Ast& ast, const std::array<FuzzEnum, ENUM_NUM_PARAMS>& args,
                                   std::array<std::underlying_type_t<FuzzEnum>, BUFFER_ELEMS>& memory) {
	return detail::evalNativeFuzzEnumGeneric(ast, ast.root, args, memory);
}

} // namespace nautilus::fuzz
