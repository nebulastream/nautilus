#pragma once

#include "Ast.hpp"
#include "Callees.hpp"
#include "EvalExtensions.hpp"
#include "EvalLibrary.hpp"
#include "Types.hpp"
#include <array>
#include <cstdlib>
#include <deque>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <nautilus/control_flow.hpp>
#include <nautilus/function.hpp>
#include <nautilus/nautilus_function.hpp>
#include <nautilus/select.hpp>
#include <nautilus/static.hpp>
#include <nautilus/val.hpp>
#include <nautilus/val_enum.hpp>
#include <nautilus/val_func.hpp>
#include <nautilus/val_memcpy.hpp>
#include <nautilus/val_ptr.hpp>
#include <nautilus/val_std.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace nautilus::fuzz {

template <typename T>
using TracedValue = val<T>;

/// How the traced function that is evaluated writes its control flow: with native C++, or with the explicit constructs
/// of nautilus/control_flow.hpp. A function has to choose one of them (NAUT-T010), so every conditional node of this
/// file asks `explicitControlFlow`. Derived from the program, so every backend traces the same shape; a function that
/// the program calls (OutlinedFunctions) chooses for itself.
class ControlFlowScope {
public:
	/// For the kernel of @p ast.
	explicit ControlFlowScope(const Ast& ast) : ControlFlowScope(chosenFor(ast)) {
	}
	/// For the function of the node @p idx of @p ast.
	ControlFlowScope(const Ast& ast, int idx) : ControlFlowScope(chosenFor(ast) != ((idx & 2) != 0)) {
	}
	~ControlFlowScope() {
		current() = outer_;
	}
	ControlFlowScope(const ControlFlowScope&) = delete;
	ControlFlowScope& operator=(const ControlFlowScope&) = delete;

	static bool& current() {
		static thread_local bool isExplicit = false;
		return isExplicit;
	}

private:
	explicit ControlFlowScope(bool isExplicit) : outer_(std::exchange(current(), isExplicit)) {
	}
	static bool chosenFor(const Ast& ast) {
		return (static_cast<size_t>(ast.root + 1) * 7 + ast.nodes.size()) % 2 != 0;
	}
	bool outer_;
};

inline bool explicitControlFlow() {
	return ControlFlowScope::current();
}

/// A kernel's logical value-domain arguments (the AST's Kind::Param domain),
/// sized to whatever arity the current signature shape uses -- independent of
/// the concrete kernel signature the harness compiles the AST into (which may
/// carry extra/differently-typed parameters converted into this domain at
/// the boundary, see convertClampedTraced below).
template <typename T, std::size_t N>
using TracedArgs = std::array<TracedValue<T>, N>;

/**
 * @brief Realize an AST as traced Nautilus operations.
 *
 * Walks the exact same tree as evalNative, but emits val<T> operations so the
 * function can be traced, optimized and lowered through every backend. Each
 * construct is the well-defined counterpart of the native oracle:
 *   - comparisons become `select(cond, 1, 0)` (an IR compare + select),
 *   - `If` uses real traced control flow so branch lowering is exercised,
 *   - divisors are forced non-zero (and, for signed types, away from -1 --
 *     see EvalNative.hpp's safeDivisor for why) and shift amounts masked,
 *     exactly as native,
 *   - a Cast crossing the int/float domain boundary clamps its float->int
 *     leg via a real traced if/else-if/else chain (see castThroughTraced)
 *     rather than `select`, so the truncating cast is only ever reached
 *     (lowered/executed) for in-range inputs -- a select-based clamp would
 *     still *compute* the cast for out-of-range values, which various
 *     backends may treat as UB at the IR level even if the result is
 *     discarded,
 *   - `Loop` lowers to a real traced `for` over val<int32_t> with a mutated
 *     val<T> accumulator (the same pattern proven in
 *     test/common/LoopFunctions.hpp), so loop lowering itself is under test,
 *   - unlike the native oracle, signed arithmetic needs no extra wraparound
 *     handling here: producing the correct two's-complement result for
 *     `+ - * unary-` is exactly the behavior under test.
 */
namespace detail {

template <typename T>
TracedValue<T> safeDivisorTraced(TracedValue<T> r) {
	TracedValue<T> d = r | TracedValue<T>(T(1));
	if constexpr (std::is_signed_v<T>) {
		d = select(d == TracedValue<T>(T(-1)), TracedValue<T>(T(1)), d);
	}
	return d;
}

/// Traced mirror of Types.hpp's clampFloatToInt, using a real branch (not
/// select) so the truncating cast is only ever lowered/executed for in-range
/// v. Reuses the exact same hiLimitExclusive/loLimitInclusive boundary
/// constants as the native oracle (Types.hpp) -- this boundary math must
/// never be re-derived independently.
template <typename From, typename To>
TracedValue<To> clampFloatToIntTraced(TracedValue<From> v) {
	if constexpr (!std::is_same_v<To, bool>) {
		if (edgeArithmeticMode()) {
			// D11 defines the cast for every input, with the result convertClamped computes: the cast is the test.
			return static_cast<TracedValue<To>>(v);
		}
	}
	TracedValue<To> r(To(0));
	if (explicitControlFlow()) {
		If(v == v, [&] {
			If(
			    v < TracedValue<From>(loLimitInclusive<From, To>()),
			    [&] { r = TracedValue<To>(std::numeric_limits<To>::min()); },
			    [&] {
				    If(
				        v >= TracedValue<From>(hiLimitExclusive<From, To>()),
				        [&] { r = TracedValue<To>(std::numeric_limits<To>::max()); },
				        [&] { r = static_cast<TracedValue<To>>(v); });
			    });
		});
		return r;
	}
	if (v != v) { // NaN test; val<T> has no isnan(), but NaN != NaN is well-defined IEEE754
		r = TracedValue<To>(To(0));
	} else if (v < TracedValue<From>(loLimitInclusive<From, To>())) {
		r = TracedValue<To>(std::numeric_limits<To>::min());
	} else if (v >= TracedValue<From>(hiLimitExclusive<From, To>())) {
		r = TracedValue<To>(std::numeric_limits<To>::max());
	} else {
		r = static_cast<TracedValue<To>>(v);
	}
	return r;
}

/// Traced mirror of Callees.hpp's toCrossNative: marshal a T-typed kid value
/// into TracedValue<CrossType<T>> before invoke()ing calleeMixedTypes. Same
/// direction split as the native side -- int->double is always a safe widen,
/// float->int32_t is the only UB-prone leg and goes through the real-branch
/// clampFloatToIntTraced above instead of a raw cast.
template <typename T>
TracedValue<CrossType<T>> toCrossTraced(TracedValue<T> v) {
	if constexpr (std::is_floating_point_v<T>) {
		return clampFloatToIntTraced<T, CrossType<T>>(v);
	} else {
		return static_cast<TracedValue<CrossType<T>>>(v);
	}
}

/// Traced mirror of Types.hpp's convertClamped.
template <typename From, typename To>
TracedValue<To> convertTraced(const TracedValue<From>& v) {
	if constexpr (std::is_same_v<From, To>) {
		return v;
	} else if constexpr (std::is_floating_point_v<From> && !std::is_floating_point_v<To>) {
		return clampFloatToIntTraced<From, To>(v);
	} else {
		return static_cast<TracedValue<To>>(v);
	}
}

template <typename From>
TracedValue<From> castThroughTraced(TracedValue<From> v, TypeId target) {
	if constexpr (std::is_floating_point_v<From>) {
		if (isFloatType(target)) {
			return dispatchFloatType(target, [&]<typename To>() -> TracedValue<From> {
				return static_cast<TracedValue<From>>(static_cast<TracedValue<To>>(v));
			});
		}
		return dispatchIntType(target, [&]<typename To>() -> TracedValue<From> {
			return static_cast<TracedValue<From>>(clampFloatToIntTraced<From, To>(v));
		});
	} else {
		if (!isFloatType(target)) {
			return dispatchIntType(target, [&]<typename To>() -> TracedValue<From> {
				return static_cast<TracedValue<From>>(static_cast<TracedValue<To>>(v));
			});
		}
		return dispatchFloatType(target, [&]<typename To>() -> TracedValue<From> {
			return clampFloatToIntTraced<To, From>(static_cast<TracedValue<To>>(v));
		});
	}
}

/// Traced mirror of EvalNative.hpp's clampTripCount: same
/// reinterpret-to-unsigned-then-modulo, converted to the counter type only after
/// the modulo so both sides agree on the exact trip count.
template <typename T, typename Counter>
val<Counter> clampTripCountTraced(TracedValue<T> raw) {
	TracedValue<uint64_t> u(uint64_t(0));
	if constexpr (std::is_floating_point_v<T>) {
		u = clampFloatToIntTraced<T, uint64_t>(raw);
	} else {
		u = static_cast<TracedValue<uint64_t>>(static_cast<TracedValue<std::make_unsigned_t<T>>>(raw));
	}
	TracedValue<uint64_t> trips = u % TracedValue<uint64_t>(uint64_t(LOOP_MAX_TRIPS + 1));
	return static_cast<val<Counter>>(trips);
}

/// Decodes the probability hint a bool-domain If/Select node may carry (see
/// the `if constexpr (std::is_same_v<T, bool>)` block in Ast.hpp's
/// generateNode): bit 0 of `imm` flags whether a hint is present, bits 8-15
/// hold the probability quantized to a byte. A no-op for every other kind/
/// domain, so this can be called unconditionally from evalNautilusGeneric's
/// Select/If cases regardless of T.
template <typename T>
void applyProbabilityHint(const Node& n, val<bool>& cond) {
	if constexpr (std::is_same_v<T, bool>) {
		if ((n.imm & 0x1) != 0) {
			const auto probByte = static_cast<uint8_t>((n.imm >> 8) & 0xFF);
			cond.setIsTrueProbability(static_cast<TrueProbability>(probByte) / 255.0);
		}
	}
}

/// Traced mirror of EvalNative.hpp's clampIndexMod: same recipe as
/// clampTripCountTraced, just against a caller-supplied modulus instead of a
/// fixed LOOP_MAX_TRIPS + 1. `modulus` is itself a traced value (not
/// necessarily a compile-time constant): a nested pointer-domain hop (see
/// evalNautilusPtr) derives it at runtime from however much room is actually
/// left before the buffer edge, exactly like the native oracle's runtime
/// `capacity`.
template <typename T>
val<int32_t> clampIndexModTraced(TracedValue<T> raw, val<uint64_t> modulus) {
	TracedValue<uint64_t> u(uint64_t(0));
	if constexpr (std::is_floating_point_v<T>) {
		u = clampFloatToIntTraced<T, uint64_t>(raw);
	} else {
		u = static_cast<TracedValue<uint64_t>>(static_cast<TracedValue<std::make_unsigned_t<T>>>(raw));
	}
	TracedValue<uint64_t> index = u % modulus;
	return static_cast<val<int32_t>>(index);
}

/// Traced mirror of EvalNative.hpp's clampBufferIndex: the fixed-modulus
/// (BUFFER_ELEMS) case of clampIndexModTraced, used by the innermost
/// (bare-`PtrBase`-anchored) pointer-domain hop, so a pointer built from the
/// same raw offset lands on the same buffer slot as the native oracle.
template <typename T>
val<int32_t> clampBufferIndexTraced(TracedValue<T> raw) {
	return clampIndexModTraced<T>(raw, val<uint64_t>(uint64_t(BUFFER_ELEMS)));
}

/// Mutable per-evaluation scratch state mirroring EvalNative.hpp's
/// EvalContext: the stack of enclosing traced Loop frames (innermost last),
/// plus the base/one-past-last pointer into the shared buffer that every
/// pointer-domain node (Kind::PtrBase/PtrAdd/PtrSub) is built from.
template <typename T>
struct TracedLoopFrame {
	TracedValue<T> index;
	TracedValue<T> acc;
	/// The counter itself, of which `index` is the conversion to T; see TracedEvalContext::wideCounter.
	std::variant<val<int32_t>, val<int64_t>> counter;
};

/// Traced mirror of EvalNative.hpp's LoopSignal: one frame per enclosing
/// breakable (Loop/While) loop, innermost last, holding real val<bool>
/// signals so the enclosing loop's post-body check (`if (sig.breakRequested)
/// break;` / `if (sig.continueRequested) continue;`) is itself a real traced
/// conditional break/continue -- exercising the exit-edge / back-edge merge
/// the fuzzer extension targets.
template <typename T>
struct TracedLoopSignal {
	val<bool> breakRequested;
	val<bool> continueRequested;
};

template <typename T>
class OutlinedFunctions;

/// Result of evaluating a pointer-domain node: the real val<T*> (for
/// Load/Store/PtrToInt/Ptr-comparisons to consume) plus its buffer index
/// (always in [0, BUFFER_ELEMS), tracked alongside the pointer purely so an
/// outer, nested hop can derive its own safe clamp modulus from a value that
/// does not depend on the pointer operations under test).
template <typename T>
struct PtrEvalResult {
	val<T*> ptr;
	val<int32_t> index;
};

template <typename T>
struct TracedEvalContext {
	/// Deques, because they never move an element that is on them. The move of a val records a copy, so a vector that
	/// grows inside the body of a construct would leave the frames of the outer loops with values made in that body,
	/// and the tracer rejects those (NAUT-T004).
	std::deque<TracedLoopFrame<T>> loopStack;
	std::deque<TracedLoopSignal<T>> signalStack;
	/// The variables of a program of the extended grammar (Kind::Seq in Ast.hpp); empty if it uses none.
	std::vector<TracedValue<T>> vars;
	std::vector<PtrEvalResult<T>> ptrVars;
	val<T*> basePtr;
	val<T*> lastPtr; // basePtr + (BUFFER_ELEMS - 1), precomputed once
	/// Whether the Loop node counts in 64 bits instead of 32: the counter of a loop over memory is a `val<size_t>` as
	/// often as an `int`, and strength reduction (`ir.enableStrengthReduction`) only looks at the 64-bit one.
	[[nodiscard]] static bool wideCounter(int idx) {
		return (idx & 2) != 0;
	}
	/// The subtrees that are functions of their own, or null; see OutlinedFunctions.
	OutlinedFunctions<T>* outlined = nullptr;
	/// The node whose function is being evaluated: its own body must not call it again. -1 in the kernel.
	int outlinedRoot = -1;
};

/// The frame of a loop whose body can leave with Break(). A traced body goes on after it, but an interpreted one is
/// unwound, and a frame that stayed would be the innermost one for the rest of the enclosing loop.
template <typename T>
class LoopFrameScope {
public:
	LoopFrameScope(TracedEvalContext<T>& ctx, TracedLoopFrame<T> frame) : ctx_(ctx) {
		ctx_.loopStack.push_back(std::move(frame));
	}
	~LoopFrameScope() {
		ctx_.loopStack.pop_back();
	}
	LoopFrameScope(const LoopFrameScope&) = delete;
	LoopFrameScope& operator=(const LoopFrameScope&) = delete;

private:
	TracedEvalContext<T>& ctx_;
};

template <typename T>
TracedValue<T> evalNautilusGeneric(const Ast& ast, int idx, std::span<const TracedValue<T>> args,
                                   TracedEvalContext<T>& ctx);

template <typename T>
TracedValue<T> evalNautilusCall(const Ast& ast, const Node& n, std::span<const TracedValue<T>> args,
                                TracedEvalContext<T>& ctx);

template <typename T>
PtrEvalResult<T> evalNautilusPtr(const Ast& ast, int idx, std::span<const TracedValue<T>> args,
                                 TracedEvalContext<T>& ctx);

/**
 * @brief The subtrees of a program that the traced kernel calls as internal functions (`NautilusFunction`) instead of
 * evaluating them in place.
 *
 * Without them a program is a single function: `Kind::Call` only reaches native helpers, so neither the calls between
 * functions of a module nor the passes that remove them (`ir.inline`, `asmjit.enableInlining`) would run. The oracle
 * evaluates the same tree, so a call has to be invisible in the result.
 *
 * What is outlined follows from the program alone, not from extra input bytes, so the byte layout of the corpus and of
 * the saved findings stays what it is, and every peer calls the same functions. About half of the programs have none.
 *
 * The object must outlive the engines that trace the kernel: the tracer identifies a callee by the address of its
 * definition.
 */
template <typename T>
class OutlinedFunctions {
public:
	/// At most this many functions per program: every one is a compile of its own on some backends.
	static constexpr std::size_t MAX_FUNCTIONS = 4;

	OutlinedFunctions(const Ast& ast, std::size_t numArgs) : ast_(ast), numArgs_(numArgs) {
		std::size_t mix = ast.nodes.size();
		for (const Node& n : ast.nodes) {
			mix = mix * 31 + static_cast<std::size_t>(n.kind);
		}
		if (ast.root < 0 || mix % 2 != 0) {
			return;
		}
		for (int idx = 0; idx < static_cast<int>(ast.nodes.size()) && functions_.size() < MAX_FUNCTIONS; ++idx) {
			if ((static_cast<std::size_t>(idx) + mix / 2) % 3 == 0 && isOperation(ast.nodes[idx].kind) &&
			    isClosed(idx, 0, 0)) {
				functions_.emplace(idx, makeFunction(idx));
			}
		}
	}
	OutlinedFunctions(const OutlinedFunctions&) = delete;
	OutlinedFunctions& operator=(const OutlinedFunctions&) = delete;

	[[nodiscard]] bool contains(int idx) const {
		return functions_.contains(idx);
	}

	/// Calls the function of node @p idx. Every function takes the pointer and MAX_ARGS values, whatever the arity of
	/// the kernel; the missing ones are zero.
	TracedValue<T> call(int idx, val<T*> basePtr, std::span<const TracedValue<T>> args) {
		std::array<TracedValue<T>, MAX_ARGS> a {TracedValue<T>(T(0)), TracedValue<T>(T(0)), TracedValue<T>(T(0)),
		                                        TracedValue<T>(T(0))};
		for (static_val<int> i = 0; i < static_cast<int>(numArgs_); ++i) {
			a[i] = args[i];
		}
		return (*functions_.at(idx))(basePtr, a[0], a[1], a[2], a[3]);
	}

private:
	static constexpr std::size_t MAX_ARGS = 4;
	using Body = std::function<val<T>(val<T*>, val<T>, val<T>, val<T>, val<T>)>;

	/// Whether the node is a value-domain operation: a function for a leaf tests nothing, and the pointer domain has no
	/// function of its own.
	static bool isOperation(Kind kind) {
		switch (kind) {
		case Kind::Const:
		case Kind::Param:
		case Kind::LoopIndex:
		case Kind::LoopAcc:
		case Kind::PtrBase:
		case Kind::PtrAdd:
		case Kind::PtrSub:
			return false;
		default:
			// (isClosed rejects the operations of the extended grammar on variables)
			return true;
		}
	}

	/// Whether the subtree uses no loop outside of it, and no variable: those belong to the kernel. @p loops and @p
	/// breakable count the enclosing loops, and those that a LoopBreak or LoopContinue can leave, inside the subtree.
	[[nodiscard]] bool isClosed(int idx, int loops, int breakable) const {
		const Node& n = ast_.nodes[idx];
		if (usesVars(n.kind) || usesPtrVars(n.kind)) {
			return false;
		}
		switch (n.kind) {
		case Kind::LoopIndex:
		case Kind::LoopAcc:
			return loops > 0;
		case Kind::LoopBreak:
		case Kind::LoopContinue:
			if (loops == 0 || breakable == 0) {
				return false;
			}
			break;
		default:
			break;
		}
		for (int k = 0; k < 3; ++k) {
			if (n.kid[k] < 0) {
				continue;
			}
			const bool inLoop = (n.kind == Kind::Loop && k == 2) || (n.kind == Kind::While && k >= 1) ||
			                    (n.kind == Kind::StaticLoop && k == 1);
			const bool inBreakable = inLoop && n.kind != Kind::StaticLoop;
			if (!isClosed(n.kid[k], loops + (inLoop ? 1 : 0), breakable + (inBreakable ? 1 : 0))) {
				return false;
			}
		}
		return true;
	}

	std::unique_ptr<NautilusFunction<Body>> makeFunction(int idx);

	const Ast& ast_;
	std::size_t numArgs_;
	std::map<int, std::unique_ptr<NautilusFunction<Body>>> functions_;
};

/// The state of a new evaluation, of the kernel or of an outlined function.
template <typename T>
TracedEvalContext<T> makeEvalContext(val<T*> basePtr, OutlinedFunctions<T>* outlined) {
	TracedEvalContext<T> ctx;
	ctx.basePtr = basePtr;
	ctx.lastPtr = basePtr + static_cast<int32_t>(BUFFER_ELEMS - 1);
	ctx.outlined = outlined;
	return ctx;
}

template <typename T>
std::unique_ptr<NautilusFunction<typename OutlinedFunctions<T>::Body>> OutlinedFunctions<T>::makeFunction(int idx) {
	Body body = [this, idx](val<T*> basePtr, val<T> a, val<T> b, val<T> c, val<T> d) -> val<T> {
		const std::array<TracedValue<T>, MAX_ARGS> args {a, b, c, d};
		const ControlFlowScope controlFlow(ast_, idx);
		auto ctx = makeEvalContext<T>(basePtr, this);
		ctx.outlinedRoot = idx;
		return evalNautilusGeneric<T>(ast_, idx, std::span<const TracedValue<T>>(args.data(), numArgs_), ctx);
	};
	return std::make_unique<NautilusFunction<Body>>("outlined_" + std::to_string(idx), std::move(body));
}

/// The pointer variables of the extended grammar (Kind::PtrVar.. in Ast.hpp).
template <typename T>
PtrEvalResult<T> evalNautilusPtrExtended(const Ast& ast, const Node& n, std::span<const TracedValue<T>> args,
                                         TracedEvalContext<T>& ctx) {
	PtrEvalResult<T>& q = ctx.ptrVars[varOf(n.imm)];
	switch (n.kind) {
	case Kind::PtrVar:
		return q;
	case Kind::PtrVarSet: {
		PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		q.ptr = p.ptr;
		q.index = p.index;
		return q;
	}
	case Kind::PtrVarMove: {
		PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		PtrEvalResult<T> moved = std::move(q);
		q = std::move(p);
		return moved;
	}
	case Kind::PtrVarSwap:
		std::swap(ctx.ptrVars[0], ctx.ptrVars[1]);
		return q;
	case Kind::PtrVarStep: {
		PtrEvalResult<T> result = q;
		const auto decrement = [&] {
			q.index--;
			if (stepIsPostfix(n.imm)) {
				result.ptr = q.ptr--;
			} else {
				result.ptr = --q.ptr;
				result.index = q.index;
			}
		};
		const auto increment = [&] {
			++q.index;
			if (stepIsPostfix(n.imm)) {
				result.ptr = q.ptr++;
			} else {
				result.ptr = ++q.ptr;
				result.index = q.index;
			}
		};
		if (explicitControlFlow()) {
			if (stepIsDecrement(n.imm)) {
				If(q.index > 0, decrement);
			} else {
				If(q.index < BUFFER_ELEMS - 1, increment);
			}
		} else if (stepIsDecrement(n.imm)) {
			if (q.index > 0) {
				decrement();
			}
		} else if (q.index < BUFFER_ELEMS - 1) {
			increment();
		}
		return result;
	}
	case Kind::PtrVarMoveBy: {
		// The capacity is that of the pointer after the kid was evaluated, which may assign to it.
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else {
			TracedValue<T> raw = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
			if (flagOf(n.imm)) {
				val<int32_t> n32 = clampIndexModTraced<T>(raw, static_cast<val<uint64_t>>(q.index + 1));
				// an unsigned offset is not negated in its own type (val_ptr.hpp, negatedPtrOffset)
				q.ptr -= static_cast<val<uint32_t>>(n32);
				q.index -= n32;
			} else {
				val<int32_t> n32 = clampIndexModTraced<T>(raw, static_cast<val<uint64_t>>(BUFFER_ELEMS - q.index));
				q.ptr += static_cast<val<uint8_t>>(n32);
				q.index += n32;
			}
			return q;
		}
	}
	case Kind::PtrVarCast:
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else {
			TracedValue<T> raw = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
			val<int32_t> n32 = clampIndexModTraced<T>(raw, static_cast<val<uint64_t>>(BUFFER_ELEMS - q.index));
			if (flagOf(n.imm)) {
				auto elements = static_cast<val<const T*>>(q.ptr);
				elements += n32;
				return {static_cast<val<T*>>(elements), q.index + n32};
			}
			auto bytes = static_cast<val<char*>>(q.ptr);
			bytes += n32 * static_cast<int32_t>(sizeof(T));
			return {static_cast<val<T*>>(bytes), q.index + n32};
		}
	default:
		__builtin_unreachable();
	}
}

/// Traced mirror of EvalNative.hpp's evalNativePtr: evaluates a
/// pointer-domain node to a real val<T*>, using the exact same
/// operator+/operator- val<T*> arithmetic under test.
///
/// When kid[0] is a bare Kind::PtrBase leaf (the common, original single-hop
/// shape), this reduces to exactly the historical fixed-anchor formulas:
/// PtrAdd off ctx.basePtr, PtrSub off ctx.lastPtr, each spanning the full
/// buffer via clampBufferIndexTraced. When kid[0] is itself a nested
/// PtrAdd/PtrSub (generatePtrNode may nest up to PTR_MAX_HOPS deep), it is
/// evaluated recursively -- its index always already in [0, BUFFER_ELEMS) by
/// induction -- and this hop's offset is instead reduced modulo however much
/// room is actually left between that index and the relevant buffer edge
/// (clampIndexModTraced with a runtime-computed val<uint64_t> modulus), so
/// the composed pointer can never escape the buffer regardless of nesting
/// depth -- exercising val<T*>::operator+/- chained hop-over-hop on a
/// pointer that is itself the result of a prior traced pointer operation.
template <typename T>
PtrEvalResult<T> evalNautilusPtr(const Ast& ast, int idx, std::span<const TracedValue<T>> args,
                                 TracedEvalContext<T>& ctx) {
	const Node& n = ast.nodes[idx];
	// `mem + i` with the index of the enclosing loop. The clamp of the general case cannot change that index (no loop
	// makes more trips than the buffer has elements), so leave it out and add the counter itself, as a kernel that
	// walks an array does: behind a remainder no backend or pass would recognize the address of a counted loop.
	static_assert(LOOP_MAX_TRIPS <= BUFFER_ELEMS);
	if (n.kind == Kind::PtrAdd && ast.nodes[n.kid[0]].kind == Kind::PtrBase &&
	    ast.nodes[n.kid[1]].kind == Kind::LoopIndex) {
		return std::visit(
		    [&](const auto& counter) {
			    return PtrEvalResult<T> {ctx.basePtr + counter, static_cast<val<int32_t>>(counter)};
		    },
		    ctx.loopStack.back().counter);
	}
	if (isExtended(n.kind)) {
		return evalNautilusPtrExtended<T>(ast, n, args, ctx);
	}
	switch (n.kind) {
	case Kind::PtrAdd:
		if constexpr (std::is_same_v<T, bool>) {
			// generatePtrNode<bool> always forces a PtrBase leaf (val<bool>
			// has no arithmetic to build an offset from), so this is never
			// actually reached; guarded so clampBufferIndexTraced<bool> (which
			// would need a val<bool> -> val<uint64_t> conversion that doesn't
			// exist) is never instantiated.
			__builtin_unreachable();
		} else {
			TracedValue<T> rawOffset = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
			if (ast.nodes[n.kid[0]].kind == Kind::PtrBase) {
				val<int32_t> off = clampBufferIndexTraced<T>(rawOffset);
				return {ctx.basePtr + off, off};
			}
			PtrEvalResult<T> inner = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
			val<uint64_t> capacity = static_cast<val<uint64_t>>(val<int32_t>(int32_t(BUFFER_ELEMS)) - inner.index);
			val<int32_t> off = clampIndexModTraced<T>(rawOffset, capacity);
			return {inner.ptr + off, inner.index + off};
		}
	case Kind::PtrSub:
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else {
			TracedValue<T> rawOffset = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
			if (ast.nodes[n.kid[0]].kind == Kind::PtrBase) {
				val<int32_t> off = clampBufferIndexTraced<T>(rawOffset);
				return {ctx.lastPtr - off, val<int32_t>(int32_t(BUFFER_ELEMS - 1)) - off};
			}
			PtrEvalResult<T> inner = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
			val<uint64_t> capacity = static_cast<val<uint64_t>>(inner.index + val<int32_t>(int32_t(1)));
			val<int32_t> off = clampIndexModTraced<T>(rawOffset, capacity);
			return {inner.ptr - off, inner.index - off};
		}
	case Kind::PtrBase:
	default:
		return {ctx.basePtr, val<int32_t>(int32_t(0))};
	}
}

/// Traced mirror of EvalNative.hpp's comparePtrIndices: the shared body of
/// the six Ptr* comparison kinds, producing a real val<bool> from the two
/// val<T*> operator overloads under test.
template <typename T>
val<bool> comparePtrTraced(Kind kind, val<T*> a, val<T*> b) {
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

/// The binary operator @p kind on values of an extension type (extension mode), with the operands made safe as
/// evalNautilusGeneric makes them for the scalar operators. In the edge-arithmetic mode the operators with edge cases
/// stay scalar: a widened operand does not have them.
template <typename T>
std::optional<TracedValue<T>> evalExtensionBinary(Kind kind, const TracedValue<T>& l, TracedValue<T> r, int idx) {
	if constexpr (!std::is_floating_point_v<T>) {
		const bool divides = kind == Kind::Div || kind == Kind::Mod;
		const bool shifts = kind == Kind::Shl || kind == Kind::Shr;
		if (edgeArithmeticMode() && (divides || shifts)) {
			return std::nullopt;
		}
		if (divides) {
			r = safeDivisorTraced<T>(r);
		} else if (shifts) {
			r = r & TracedValue<T>(T(sizeof(T) * 8 - 1));
		}
	}
	return tryExtensionBinary<T>(kind, l, r, idx);
}

/// Kind::Loop with a counter of type @p Counter.
template <typename T, typename Counter>
TracedValue<T> evalNautilusLoop(const Ast& ast, int idx, std::span<const TracedValue<T>> args,
                                TracedEvalContext<T>& ctx) {
	const Node& n = ast.nodes[idx];
	TracedValue<T> rawCount = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
	val<Counter> trips = clampTripCountTraced<T, Counter>(rawCount);
	CarriedValue<T> acc(evalNautilusGeneric<T>(ast, n.kid[1], args, ctx));
	ctx.signalStack.push_back(TracedLoopSignal<T> {});
	if (explicitControlFlow()) {
		For(val<Counter>(0), trips, [&](val<Counter> i) {
			ctx.loopStack.push_back(TracedLoopFrame<T> {static_cast<TracedValue<T>>(i), acc.get(idx), i});
			acc.set(evalNautilusGeneric<T>(ast, n.kid[2], args, ctx));
			ctx.loopStack.pop_back();
			TracedLoopSignal<T>& sig = ctx.signalStack.back();
			val<bool> doBreak = sig.breakRequested;
			sig.breakRequested = val<bool>(false);
			sig.continueRequested = val<bool>(false);
			// a pending continue is the end of the body anyway
			If(doBreak, [&] { Break(); });
		});
		ctx.signalStack.pop_back();
		return acc.get(idx);
	}
	for (val<Counter> i = 0; i < trips; i = i + 1) {
		ctx.loopStack.push_back(TracedLoopFrame<T> {static_cast<TracedValue<T>>(i), acc.get(idx), i});
		acc.set(evalNautilusGeneric<T>(ast, n.kid[2], args, ctx));
		ctx.loopStack.pop_back();
		TracedLoopSignal<T>& sig = ctx.signalStack.back();
		val<bool> doBreak = sig.breakRequested;
		val<bool> doContinue = sig.continueRequested;
		sig.breakRequested = val<bool>(false);
		sig.continueRequested = val<bool>(false);
		if (doBreak) {
			break;
		}
		if (doContinue) {
			continue;
		}
	}
	ctx.signalStack.pop_back();
	return acc.get(idx);
}

/// `left op= right` with the guards of safeDivisorTraced and the shifts. @p left is a variable or an element
/// (`val<T&>`), @p right a value or an element; an element is passed to the operator as it is.
template <typename T, typename Left, typename Right>
void assignTraced(Kind op, Left& left, const Right& right) {
	if constexpr (std::is_integral_v<T>) {
		switch (op) {
		case Kind::And:
			left &= right;
			return;
		case Kind::Or:
			left |= right;
			return;
		case Kind::Xor:
			left ^= right;
			return;
		default:
			break;
		}
	}
	if constexpr (!std::is_same_v<T, bool>) {
		switch (op) {
		case Kind::Add:
			left += right;
			return;
		case Kind::Sub:
			left -= right;
			return;
		case Kind::Mul:
			left *= right;
			return;
		default:
			break;
		}
		if constexpr (std::is_floating_point_v<T>) {
			left /= right;
		} else {
			const bool shifts = op == Kind::Shl || op == Kind::Shr;
			if (!edgeArithmeticMode()) {
				const TracedValue<T> value = right;
				const TracedValue<T> safe =
				    shifts ? TracedValue<T>(value & TracedValue<T>(T(sizeof(T) * 8 - 1))) : safeDivisorTraced<T>(value);
				switch (op) {
				case Kind::Div:
					left /= safe;
					return;
				case Kind::Mod:
					left %= safe;
					return;
				case Kind::Shl:
					left <<= safe;
					return;
				default:
					left >>= safe;
					return;
				}
			}
			switch (op) {
			case Kind::Div:
				left /= right;
				return;
			case Kind::Mod:
				left %= right;
				return;
			case Kind::Shl:
				left <<= right;
				return;
			default:
				left >>= right;
				return;
			}
		}
	}
}

/// `left op right` for Kind::MemBinary, where one of the two is an element.
template <typename T, typename Left, typename Right>
TracedValue<T> elementBinaryTraced(Kind op, const Left& left, const Right& right) {
	const auto truth = [](const val<bool>& b) {
		return select(b, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	};
	switch (op) {
	case Kind::Eq:
		return truth(left == right);
	case Kind::Ne:
		return truth(left != right);
	case Kind::Lt:
		return truth(left < right);
	case Kind::Le:
		return truth(left <= right);
	case Kind::Gt:
		return truth(left > right);
	case Kind::Ge:
		return truth(left >= right);
	case Kind::LAnd:
		return truth(left && right);
	case Kind::LOr:
		return truth(left || right);
	default:
		break;
	}
	if constexpr (std::is_integral_v<T>) {
		switch (op) {
		case Kind::And:
			return static_cast<TracedValue<T>>(left & right);
		case Kind::Or:
			return static_cast<TracedValue<T>>(left | right);
		case Kind::Xor:
			return static_cast<TracedValue<T>>(left ^ right);
		default:
			break;
		}
	}
	if constexpr (std::is_same_v<T, bool>) {
		__builtin_unreachable();
	} else {
		switch (op) {
		case Kind::Add:
			return static_cast<TracedValue<T>>(left + right);
		case Kind::Sub:
			return static_cast<TracedValue<T>>(left - right);
		case Kind::Mul:
			return static_cast<TracedValue<T>>(left * right);
		default:
			break;
		}
		if constexpr (std::is_floating_point_v<T>) {
			return static_cast<TracedValue<T>>(left / right);
		} else {
			const bool guarded = !edgeArithmeticMode();
			const TracedValue<T> mask(T(sizeof(T) * 8 - 1));
			switch (op) {
			case Kind::Div:
				return static_cast<TracedValue<T>>(guarded ? left / safeDivisorTraced<T>(right) : left / right);
			case Kind::Mod:
				return static_cast<TracedValue<T>>(guarded ? left % safeDivisorTraced<T>(right) : left % right);
			case Kind::Shl:
				return static_cast<TracedValue<T>>(guarded ? left << (right & mask) : left << right);
			default:
				return static_cast<TracedValue<T>>(guarded ? left >> (right & mask) : left >> right);
			}
		}
	}
}

/// ++ or -- on a variable or an element, in the form @p imm says.
template <typename T, typename Target>
TracedValue<T> stepTraced(uint64_t imm, Target& target) {
	if constexpr (std::is_same_v<T, bool>) {
		__builtin_unreachable(); // C++ has none for a bool, and neither has val<bool>
	} else if (stepIsPostfix(imm)) {
		return stepIsDecrement(imm) ? target-- : target++;
	} else if (stepIsDecrement(imm)) {
		return --target;
	} else {
		return ++target;
	}
}

/// Traced mirror of EvalNative.hpp's memoryLength, in bytes.
template <typename T>
val<size_t> memoryBytesTraced(const TracedValue<T>& raw, const val<int32_t>& room) {
	if constexpr (std::is_same_v<T,
	                             bool>) { // 0 or 1 element, as the modulo of a bool gives; there is always room for 1
		return select(raw && room > val<int32_t>(0), val<size_t>(sizeof(T)), val<size_t>(size_t(0)));
	} else {
		const val<int32_t> length =
		    clampIndexModTraced<T>(raw, static_cast<val<uint64_t>>(room + val<int32_t>(int32_t(1))));
		return static_cast<val<size_t>>(length) * val<size_t>(sizeof(T));
	}
}

/// Traced mirror of EvalNative.hpp's commonRoom.
inline val<int32_t> commonRoomTraced(const val<int32_t>& a, const val<int32_t>& b, bool disjoint) {
	const val<int32_t> room = val<int32_t>(int32_t(BUFFER_ELEMS)) - select(a > b, a, b);
	if (!disjoint) {
		return room;
	}
	const val<int32_t> distance = select(a > b, a - b, b - a);
	return select(distance < room, distance, room);
}

template <typename T>
TracedValue<T> combineFieldsTraced(const TracedValue<T>& a, const TracedValue<T>& b) {
	if constexpr (std::is_same_v<T, bool>) {
		return a && !b;
	} else {
		return a - b;
	}
}

/// Kind::CallIndirect, through a pointer of type @p Function.
template <typename Function, typename T>
TracedValue<T> callIndirectTraced(const TracedValue<T>& choice, const TracedValue<T>& a, const TracedValue<T>& b) {
	val<Function> callee = static_cast<Function>(&calleeMin<T>);
	if (explicitControlFlow()) {
		If(choice != TracedValue<T>(T(0)), [&] { callee = val<Function>(static_cast<Function>(&calleeMix<T>)); });
	} else if (choice != TracedValue<T>(T(0))) {
		callee = val<Function>(static_cast<Function>(&calleeMix<T>));
	}
	return callee(a, b);
}

/// The loop of a Kind::ColumnLoop over @p rows, and a condition in its body.
template <typename Body>
void eachRow(const val<int64_t>& rows, Body body) {
	if (explicitControlFlow()) {
		For(val<int64_t>(0), val<int64_t>(rows), [&](const val<int64_t>& i) { body(i); });
		return;
	}
	for (val<int64_t> i = 0; i < rows; i = i + 1) {
		body(i);
	}
}
template <typename Then>
void whenRow(const val<bool>& condition, Then then) {
	if (explicitControlFlow()) {
		If(condition, then);
		return;
	}
	if (condition) {
		then();
	}
}

/// Kind::ColumnLoop, written as a kernel over columns is.
template <typename T>
TracedValue<T> columnLoopTraced(const Node& n, const PtrEvalResult<T>& p, const PtrEvalResult<T>& q,
                                const TracedValue<T>& x) {
	const val<int64_t> rows = static_cast<val<int64_t>>(commonRoomTraced(p.index, q.index, false));
	const Kind op = opOf(n.imm);
	switch (static_cast<ColumnLoopOp>(varOf(n.imm))) {
	case ColumnLoopOp::Update:
		eachRow(rows, [&](const val<int64_t>& i) {
			const val<T&> target = p.ptr[i];
			assignTraced<T>(op, target, x);
		});
		return x;
	case ColumnLoopOp::Transform:
		eachRow(rows, [&](const val<int64_t>& i) {
			TracedValue<T> row = q.ptr[i];
			assignTraced<T>(op, row, x);
			p.ptr[i] = row;
		});
		return x;
	case ColumnLoopOp::SumIf: {
		TracedValue<T> acc = x;
		eachRow(rows, [&](const val<int64_t>& i) {
			const TracedValue<T> row = q.ptr[i];
			whenRow(row < x, [&] { acc = acc + row; });
		});
		return acc;
	}
	case ColumnLoopOp::SumSelect: {
		TracedValue<T> acc = x;
		eachRow(rows, [&](const val<int64_t>& i) {
			const TracedValue<T> row = q.ptr[i];
			acc = select(row < x, TracedValue<T>(acc + row), acc);
		});
		return acc;
	}
	default: { // Append
		val<int64_t> count = 0;
		eachRow(rows, [&](const val<int64_t>& i) {
			const TracedValue<T> row = q.ptr[i];
			whenRow(row < x, [&] {
				p.ptr[count] = row;
				count = count + 1;
			});
		});
		return static_cast<TracedValue<T>>(count);
	}
	}
}

/// The mirror of evalNativeRuntime.
template <typename T>
TracedValue<T> evalNautilusRuntime(const Ast& ast, int idx, std::span<const TracedValue<T>> args,
                                   TracedEvalContext<T>& ctx) {
	const Node& n = ast.nodes[idx];
	constexpr bool isBool = std::is_same_v<T, bool>;
	switch (n.kind) {
	case Kind::LoadAs:
		if constexpr (isBool) {
			__builtin_unreachable();
		} else {
			const PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
			return dispatchAnyType(accessType(n.imm), [&]<typename U>() -> TracedValue<T> {
				if constexpr (sizeof(U) > sizeof(T)) {
					__builtin_unreachable();
				} else {
					const val<U*> view = static_cast<val<U*>>(p.ptr);
					const TracedValue<U> part = view[accessLane(n.imm)];
					const TracedValue<T> converted = convertTraced<U, T>(part);
					if constexpr (std::is_floating_point_v<T>) {
						const TracedValue<T> whole = *p.ptr;
						return select(whole != whole, TracedValue<T>(T(0)), converted);
					} else {
						return converted;
					}
				}
			});
		}
	case Kind::StoreAs:
		if constexpr (isBool) {
			__builtin_unreachable();
		} else {
			const PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
			TracedValue<T> v = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
			if constexpr (std::is_floating_point_v<T>) {
				v = select(v != v, TracedValue<T>(T(0)), v);
			}
			return dispatchAnyType(accessType(n.imm), [&]<typename U>() -> TracedValue<T> {
				if constexpr (sizeof(U) > sizeof(T)) {
					__builtin_unreachable();
				} else {
					const TracedValue<U> part = convertTraced<T, U>(v);
					const val<U*> view = static_cast<val<U*>>(p.ptr);
					view[accessLane(n.imm)] = part;
					return convertTraced<U, T>(part);
				}
			});
		}
	case Kind::MemMove: {
		const PtrEvalResult<T> to = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		const PtrEvalResult<T> from = evalNautilusPtr<T>(ast, n.kid[1], args, ctx);
		const TracedValue<T> raw = evalNautilusGeneric<T>(ast, n.kid[2], args, ctx);
		const val<size_t> bytes = memoryBytesTraced<T>(raw, commonRoomTraced(to.index, from.index, flagOf(n.imm)));
		if (flagOf(n.imm)) {
			nautilus::memcpy(static_cast<val<void*>>(to.ptr), static_cast<val<const void*>>(from.ptr), bytes);
		} else {
			nautilus::memmove(static_cast<val<void*>>(to.ptr), static_cast<val<const void*>>(from.ptr), bytes);
		}
		return *to.ptr;
	}
	case Kind::MemFill: {
		const PtrEvalResult<T> to = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		const TracedValue<T> raw = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		const val<size_t> bytes = memoryBytesTraced<T>(raw, val<int32_t>(int32_t(BUFFER_ELEMS)) - to.index);
		nautilus::memset(static_cast<val<void*>>(to.ptr), val<int>(static_cast<int>(n.imm)), bytes);
		return *to.ptr;
	}
	case Kind::MemCompare: {
		const PtrEvalResult<T> a = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		const PtrEvalResult<T> b = evalNautilusPtr<T>(ast, n.kid[1], args, ctx);
		const TracedValue<T> raw = evalNautilusGeneric<T>(ast, n.kid[2], args, ctx);
		const val<size_t> bytes = memoryBytesTraced<T>(raw, commonRoomTraced(a.index, b.index, false));
		const val<int> order =
		    nautilus::memcmp(static_cast<val<const void*>>(a.ptr), static_cast<val<const void*>>(b.ptr), bytes);
		if constexpr (isBool) {
			return order != val<int>(0);
		} else {
			return select(order < val<int>(0), TracedValue<T>(T(-1)),
			              select(order > val<int>(0), TracedValue<T>(T(1)), TracedValue<T>(T(0))));
		}
	}
	case Kind::CallIndirect: {
		const TracedValue<T> choice = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		const TracedValue<T> a = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		const TracedValue<T> b = evalNautilusGeneric<T>(ast, n.kid[2], args, ctx);
		return flagOf(n.imm) ? callIndirectTraced<T (*)(T, T), T>(choice, a, b)
		                     : callIndirectTraced<T (*)(T, T) noexcept, T>(choice, a, b);
	}
	case Kind::CallMayThrow:
		return invoke(&calleeMayThrow<T>, evalNautilusGeneric<T>(ast, n.kid[0], args, ctx));
	case Kind::Scoped: {
		const PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		const TracedValue<T> atExit = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		const val<ScopeGuard<T>> guard(p.ptr, atExit);
		return evalNautilusGeneric<T>(ast, n.kid[2], args, ctx);
	}
	case Kind::LocalStruct: {
		const TracedValue<T> first = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		const TracedValue<T> second = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		val<LocalPair<T>> pair;
		pair.set(&LocalPair<T>::first, first);
		pair.set(&LocalPair<T>::second, second);
		const auto field = [](val<LocalPair<T>>& from, T LocalPair<T>::* member) -> TracedValue<T> {
			return from.get(member);
		};
		switch (static_cast<LocalStructOp>(n.imm)) {
		case LocalStructOp::Copy: {
			val<LocalPair<T>> copy = pair;
			pair.set(&LocalPair<T>::first, second); // the copy keeps the old value
			return combineFieldsTraced<T>(field(copy, &LocalPair<T>::first), field(pair, &LocalPair<T>::first));
		}
		case LocalStructOp::Escape:
			invoke(&calleeExchange<T>, &pair);
			break;
		default:
			break;
		}
		return combineFieldsTraced<T>(field(pair, &LocalPair<T>::first), field(pair, &LocalPair<T>::second));
	}
	case Kind::LibUnary:
		return libUnaryTraced<T>(static_cast<LibUnary>(n.imm), evalNautilusGeneric<T>(ast, n.kid[0], args, ctx));
	case Kind::LibBinary: {
		const TracedValue<T> l = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		const TracedValue<T> r = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		return libBinaryTraced<T>(static_cast<LibBinary>(n.imm), l, r);
	}
	case Kind::LibTernary: {
		const TracedValue<T> a = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		const TracedValue<T> b = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		const TracedValue<T> c = evalNautilusGeneric<T>(ast, n.kid[2], args, ctx);
		return libTernaryTraced<T>(a, b, c);
	}
	case Kind::Overflow: {
		const TracedValue<T> l = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		const TracedValue<T> r = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		return overflowTraced<T>(static_cast<OverflowOp>(n.imm), l, r);
	}
	case Kind::ShiftRotate:
		if constexpr (std::is_integral_v<T> && !isBool) {
			using U = std::make_unsigned_t<T>;
			const TracedValue<U> u = static_cast<TracedValue<U>>(evalNautilusGeneric<T>(ast, n.kid[0], args, ctx));
			const auto left = static_cast<U>(n.imm);
			const auto right = static_cast<U>(sizeof(T) * 8 - n.imm);
			return static_cast<TracedValue<T>>((u << TracedValue<U>(left)) | (u >> TracedValue<U>(right)));
		} else {
			__builtin_unreachable();
		}
	case Kind::ColumnLoop:
		if constexpr (isBool) {
			__builtin_unreachable();
		} else {
			const PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
			const PtrEvalResult<T> q = evalNautilusPtr<T>(ast, n.kid[1], args, ctx);
			return columnLoopTraced<T>(n, p, q, evalNautilusGeneric<T>(ast, n.kid[2], args, ctx));
		}
	default:
		__builtin_unreachable();
	}
}

/// The nodes of the extended grammar that have a value (Kind::Seq.. in Ast.hpp), the mirror of evalNativeExtended.
template <typename T>
TracedValue<T> evalNautilusExtended(const Ast& ast, int idx, std::span<const TracedValue<T>> args,
                                    TracedEvalContext<T>& ctx) {
	const Node& n = ast.nodes[idx];
	// An element, written in one of the ways that name the same one.
	const auto element = [&](const PtrEvalResult<T>& p) -> val<T&> {
		switch (idx % 3) {
		case 0:
			return *p.ptr;
		case 1:
			return p.ptr[0];
		default:
			return ctx.basePtr[p.index];
		}
	};
	switch (n.kind) {
	case Kind::Seq:
		(void) evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		return evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
	case Kind::VarGet:
		return ctx.vars[varOf(n.imm)];
	case Kind::VarSet: {
		TracedValue<T> v = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		return ctx.vars[varOf(n.imm)] = v;
	}
	case Kind::VarStep:
		return stepTraced<T>(n.imm, ctx.vars[varOf(n.imm)]);
	case Kind::VarAssign: {
		TracedValue<T> r = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		TracedValue<T>& var = ctx.vars[varOf(n.imm)];
		assignTraced<T>(opOf(n.imm), var, r);
		return var;
	}
	case Kind::VarAssignMem: {
		PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		TracedValue<T>& var = ctx.vars[varOf(n.imm)];
		assignTraced<T>(opOf(n.imm), var, element(p));
		return var;
	}
	case Kind::VarMove: {
		TracedValue<T> v = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		TracedValue<T>& var = ctx.vars[varOf(n.imm)];
		TracedValue<T> moved = std::move(var);
		var = v;
		return moved;
	}
	case Kind::VarSwap:
		std::swap(ctx.vars[varOf(n.imm)], ctx.vars[(varOf(n.imm) + 1) % NUM_VARS]);
		return ctx.vars[varOf(n.imm)];
	case Kind::MemStep: {
		PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		const val<T&> target = element(p);
		return stepTraced<T>(n.imm, target);
	}
	case Kind::MemAssign: {
		PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		TracedValue<T> r = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		const val<T&> target = element(p);
		assignTraced<T>(opOf(n.imm), target, r);
		return target;
	}
	case Kind::MemAssignMem: {
		PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		PtrEvalResult<T> q = evalNautilusPtr<T>(ast, n.kid[1], args, ctx);
		const val<T&> target = element(p);
		assignTraced<T>(opOf(n.imm), target, element(q));
		return target;
	}
	case Kind::MemBinary: {
		PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
		TracedValue<T> other = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		return flagOf(n.imm) ? elementBinaryTraced<T>(opOf(n.imm), other, element(p))
		                     : elementBinaryTraced<T>(opOf(n.imm), element(p), other);
	}
	case Kind::SelectMixed: {
		TracedValue<T> c = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		TracedValue<T> same = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		TracedValue<T> raw = evalNautilusGeneric<T>(ast, n.kid[2], args, ctx);
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable(); // not in EXT_BOOL_KINDS
		} else {
			val<bool> cond = c != TracedValue<T>(T(0));
			return dispatchAnyType(static_cast<TypeId>(n.imm & 0xFF), [&]<typename U>() -> TracedValue<T> {
				using Common = std::common_type_t<T, U>;
				TracedValue<U> other = convertTraced<T, U>(raw);
				auto result = flagOf(n.imm) ? select(cond, other, same) : select(cond, same, other);
				static_assert(std::is_same_v<decltype(result), val<Common>>);
				return convertTraced<Common, T>(result);
			});
		}
	}
	case Kind::TruthNot: {
		TracedValue<T> v = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		return static_cast<TracedValue<T>>(!v);
	}
	case Kind::TruthAnd:
	case Kind::TruthOr: {
		TracedValue<T> l = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		TracedValue<T> r = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		const val<bool> truth = n.kind == Kind::TruthAnd ? l && r : l || r;
		return static_cast<TracedValue<T>>(truth);
	}
	case Kind::TruthIf: {
		TracedValue<T> c = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		TracedValue<T> result = evalNautilusGeneric<T>(ast, n.kid[2], args, ctx);
		if (explicitControlFlow()) {
			If(static_cast<val<bool>>(c), [&] { result = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx); });
			return result;
		}
		if (c) {
			result = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		}
		return result;
	}
	case Kind::PtrDiff: {
		val<T*> a = evalNautilusPtr<T>(ast, n.kid[0], args, ctx).ptr;
		val<T*> b = evalNautilusPtr<T>(ast, n.kid[1], args, ctx).ptr;
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else {
			return static_cast<TracedValue<T>>(a - b);
		}
	}
	case Kind::IndexedLoad:
	case Kind::IndexedAssign:
		if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
			PtrEvalResult<T> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx);
			TracedValue<T> raw = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
			val<int32_t> i = clampBufferIndexTraced<T>(raw);
			if (n.kind == Kind::IndexedLoad) {
				const val<T&> index = element(p);
				index = static_cast<TracedValue<T>>(i);
				return ctx.basePtr[index];
			}
			TracedValue<T> r = evalNautilusGeneric<T>(ast, n.kid[2], args, ctx);
			const val<T&> index = element(p);
			index = static_cast<TracedValue<T>>(i);
			const val<T&> target = ctx.basePtr[index];
			assignTraced<T>(opOf(n.imm), target, r);
			return target;
		} else {
			__builtin_unreachable();
		}
	default:
		return evalNautilusRuntime<T>(ast, idx, args, ctx);
	}
}

/// Single traced evaluator for both the integer and float domains -- the
/// traced mirror of EvalNative.hpp's evalNativeGeneric, merged from the
/// former evalNautilusInt/evalNautilusFloat pair for the same reason (see
/// evalNativeGeneric's comment): every control-flow, memory, call and
/// comparison case was duplicated verbatim between the two. Only a handful
/// of operations are genuinely domain-specific (float has no bitwise/modulo
/// ops; float division needs no non-zero-divisor guard), gated via
/// `if constexpr`.
template <typename T>
TracedValue<T> evalNautilusGeneric(const Ast& ast, int idx, std::span<const TracedValue<T>> args,
                                   TracedEvalContext<T>& ctx) {
	if (ctx.outlined != nullptr && ctx.outlinedRoot != idx && ctx.outlined->contains(idx)) {
		return ctx.outlined->call(idx, ctx.basePtr, args);
	}
	const Node& n = ast.nodes[idx];
	if (isExtended(n.kind)) {
		return evalNautilusExtended<T>(ast, idx, args, ctx);
	}
	switch (n.kind) {
	case Kind::Const:
		return TracedValue<T>(unpackImm<T>(n.imm));
	case Kind::Param:
		return args[n.imm % args.size()];
	case Kind::LoopIndex:
		return ctx.loopStack.back().index;
	case Kind::LoopAcc:
		return ctx.loopStack.back().acc;
	case Kind::Call:
		return evalNautilusCall<T>(ast, n, args, ctx);
	case Kind::Select: {
		TracedValue<T> c = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		TracedValue<T> t = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		TracedValue<T> f = evalNautilusGeneric<T>(ast, n.kid[2], args, ctx);
		val<bool> cond = c != TracedValue<T>(T(0));
		applyProbabilityHint<T>(n, cond);
		if (auto blended = tryExtensionSelect<T>(cond, t, f, idx)) {
			return *blended;
		}
		return select(cond, t, f);
	}
	case Kind::If: {
		TracedValue<T> c = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		// Else-branch first (unconditional), then conditionally overwrite with
		// the then-branch inside a real traced branch -> produces a phi/merge.
		CarriedValue<T> result(evalNautilusGeneric<T>(ast, n.kid[2], args, ctx));
		val<bool> cond = c != TracedValue<T>(T(0));
		applyProbabilityHint<T>(n, cond);
		if (explicitControlFlow()) {
			If(cond, [&] { result.set(evalNautilusGeneric<T>(ast, n.kid[1], args, ctx)); });
			return result.get(idx);
		}
		if (cond) {
			result.set(evalNautilusGeneric<T>(ast, n.kid[1], args, ctx));
		}
		return result.get(idx);
	}
	case Kind::Loop:
		if constexpr (std::is_same_v<T, bool>) {
			// Loop isn't in BOOL_KINDS (val<bool> has no arithmetic to build a
			// trip count from); guarded so clampTripCountTraced<bool> (which
			// would need a val<bool> -> val<uint64_t> conversion that doesn't
			// exist) is never instantiated.
			__builtin_unreachable();
		} else {
			return ctx.wideCounter(idx) ? evalNautilusLoop<T, int64_t>(ast, idx, args, ctx)
			                            : evalNautilusLoop<T, int32_t>(ast, idx, args, ctx);
		}
	// Traced mirror of EvalNative.hpp's Kind::While: a real traced `for`
	// bounded by the same LOOP_MAX_TRIPS cap (never unrolled), with a real
	// traced conditional exit driven by `cond` -- exercising loop lowering
	// with a data-dependent, hard-capped exit rather than a fixed count.
	// Not in BOOL_KINDS either, but (unlike Loop) needs no gating: the trip
	// bound is a fixed LOOP_MAX_TRIPS, not a T-derived clamp, and the exit
	// condition is a plain `==`/`!=` comparison against T(0), which already
	// compiles for every domain (see Kind::If above).
	case Kind::While: {
		CarriedValue<T> acc(evalNautilusGeneric<T>(ast, n.kid[0], args, ctx));
		ctx.signalStack.push_back(TracedLoopSignal<T> {});
		if (explicitControlFlow()) {
			val<int32_t> trips = 0;
			While([&] { return trips < val<int32_t>(LOOP_MAX_TRIPS); },
			      [&] {
				      {
					      const LoopFrameScope<T> frame(
					          ctx, TracedLoopFrame<T> {static_cast<TracedValue<T>>(trips), acc.get(idx), trips});
					      TracedValue<T> condVal = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
					      If(condVal == TracedValue<T>(T(0)), [&] { Break(); });
					      acc.set(evalNautilusGeneric<T>(ast, n.kid[2], args, ctx));
				      }
				      TracedLoopSignal<T>& sig = ctx.signalStack.back();
				      val<bool> doBreak = sig.breakRequested;
				      sig.breakRequested = val<bool>(false);
				      sig.continueRequested = val<bool>(false);
				      If(doBreak, [&] { Break(); });
				      trips = trips + 1;
			      });
			ctx.signalStack.pop_back();
			return acc.get(idx);
		}
		for (val<int32_t> trips = 0; trips < val<int32_t>(LOOP_MAX_TRIPS); trips = trips + 1) {
			ctx.loopStack.push_back(TracedLoopFrame<T> {static_cast<TracedValue<T>>(trips), acc.get(idx), trips});
			TracedValue<T> condVal = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
			if (condVal == TracedValue<T>(T(0))) {
				ctx.loopStack.pop_back();
				break;
			}
			acc.set(evalNautilusGeneric<T>(ast, n.kid[2], args, ctx));
			ctx.loopStack.pop_back();
			TracedLoopSignal<T>& sig = ctx.signalStack.back();
			val<bool> doBreak = sig.breakRequested;
			val<bool> doContinue = sig.continueRequested;
			sig.breakRequested = val<bool>(false);
			sig.continueRequested = val<bool>(false);
			if (doBreak) {
				break;
			}
			if (doContinue) {
				continue;
			}
		}
		ctx.signalStack.pop_back();
		return acc.get(idx);
	}
	// Conditional early exit: `value` is always evaluated (side-effect
	// parity, same convention as Select), and if `cond` fires (inside a real
	// traced if, see the Kind::LoopBreak comment in Ast.hpp), the innermost
	// breakable loop's real val<bool> signal is set instead.
	case Kind::LoopBreak: {
		TracedValue<T> c = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		if (explicitControlFlow()) {
			TracedValue<T> result = ctx.loopStack.back().acc;
			If(
			    c != TracedValue<T>(T(0)), [&] { ctx.signalStack.back().breakRequested = val<bool>(true); },
			    [&] { result = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx); });
			return result;
		}
		if (c != TracedValue<T>(T(0))) {
			ctx.signalStack.back().breakRequested = val<bool>(true);
			return ctx.loopStack.back().acc;
		}
		return evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
	}
	// Conditional skip-to-next-iteration: same shape as LoopBreak, but sets
	// the continue signal instead.
	case Kind::LoopContinue: {
		TracedValue<T> c = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		if (explicitControlFlow()) {
			TracedValue<T> result = ctx.loopStack.back().acc;
			If(
			    c != TracedValue<T>(T(0)), [&] { ctx.signalStack.back().continueRequested = val<bool>(true); },
			    [&] { result = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx); });
			return result;
		}
		if (c != TracedValue<T>(T(0))) {
			ctx.signalStack.back().continueRequested = val<bool>(true);
			return ctx.loopStack.back().acc;
		}
		return evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
	}
	case Kind::StaticLoop:
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else {
			// Plain C++ loop control over a static_val counter: the tracer
			// unrolls the body, one copy per trip, each seeing its index as a
			// constant (the static_val makes every iteration's snapshot hash
			// unique -- the same pattern as test/common/StaticLoopFunctions.hpp).
			const int64_t trips = static_cast<int64_t>(n.imm);
			TracedValue<T> acc = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
			for (static_val<int64_t> i = 0; i < trips; ++i) {
				ctx.loopStack.push_back(TracedLoopFrame<T> {TracedValue<T>(static_cast<T>(static_cast<int64_t>(i))),
				                                            acc, val<int64_t>(static_cast<int64_t>(i))});
				acc = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
				ctx.loopStack.pop_back();
			}
			return acc;
		}
	case Kind::Neg:
		if constexpr (std::is_same_v<T, bool>) {
			// Neg isn't in BOOL_KINDS -- val<bool> has no unary minus at all.
			__builtin_unreachable();
		} else {
			return -evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		}
	case Kind::Not: {
		TracedValue<T> v = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
		// Bool domain: Not means logical negation (see BOOL_KINDS in
		// Ast.hpp), using val<bool>::operator!. Integer domain only otherwise
		// (FLOAT_KINDS never generates Not); guarded so operator~ doesn't need
		// to exist for val<float>/val<double>.
		if constexpr (std::is_same_v<T, bool>) {
			return !v;
		} else if constexpr (!std::is_floating_point_v<T>) {
			return ~v;
		} else {
			__builtin_unreachable();
		}
	}
	case Kind::LNot: {
		val<bool> b = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx) != TracedValue<T>(T(0));
		return select(!b, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	}
	case Kind::Cast:
		if constexpr (std::is_same_v<T, bool>) {
			// Cast isn't in BOOL_KINDS -- val<bool> never participates in the
			// Cast domain (see Types.hpp's ALL_TYPES/ROOT_TYPES comment);
			// guarded so castThroughTraced<bool> (which would need
			// conversions val<bool> doesn't provide, e.g. to/from val<T*>)
			// is never instantiated.
			__builtin_unreachable();
		} else {
			return castThroughTraced<T>(evalNautilusGeneric<T>(ast, n.kid[0], args, ctx), static_cast<TypeId>(n.imm));
		}
	case Kind::Load: {
		val<T*> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx).ptr;
		TracedValue<T> v = *p;
		return v;
	}
	case Kind::Store: {
		val<T*> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx).ptr;
		TracedValue<T> v = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
		*p = v;
		return v;
	}
	case Kind::PtrToInt:
		if constexpr (std::is_same_v<T, bool>) {
			// PtrToInt isn't in BOOL_KINDS: val<bool*> has no pointer->integer
			// conversion (val_ptr.hpp's cast-to-arithmetic operator explicitly
			// excludes bool), so this must never be instantiated for T=bool.
			__builtin_unreachable();
		} else {
			return static_cast<TracedValue<T>>(evalNautilusPtr<T>(ast, n.kid[0], args, ctx).ptr);
		}
	case Kind::PtrEq:
	case Kind::PtrNe:
	case Kind::PtrLt:
	case Kind::PtrLe:
	case Kind::PtrGt:
	case Kind::PtrGe: {
		val<T*> a = evalNautilusPtr<T>(ast, n.kid[0], args, ctx).ptr;
		val<T*> b = evalNautilusPtr<T>(ast, n.kid[1], args, ctx).ptr;
		val<bool> cmp = comparePtrTraced<T>(n.kind, a, b);
		return select(cmp, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	}
	default:
		break;
	}

	TracedValue<T> l = evalNautilusGeneric<T>(ast, n.kid[0], args, ctx);
	TracedValue<T> r = evalNautilusGeneric<T>(ast, n.kid[1], args, ctx);
	if constexpr (!std::is_same_v<T, bool>) {
		if (extensionMode()) {
			if (auto result = evalExtensionBinary<T>(n.kind, l, r, idx)) {
				return *result;
			}
		}
	}
	switch (n.kind) {
	case Kind::Add:
		if constexpr (std::is_same_v<T, bool>) {
			// None of Add/Sub/Mul/Div/Mod/Shl/Shr are in BOOL_KINDS: val<bool>
			// has no arithmetic or shift operators, and the free operator+/-
			// etc. templates that satisfy is_fundamental_val<val<bool>> would
			// try to promote through val<int> (cast_value in val_details.hpp),
			// which val<bool> has no conversion to. Guarded so none of these
			// are ever instantiated for T=bool.
			__builtin_unreachable();
		} else {
			return l + r;
		}
	case Kind::Sub:
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else {
			return l - r;
		}
	case Kind::Mul:
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else {
			return l * r;
		}
	case Kind::Div:
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else if constexpr (std::is_floating_point_v<T>) {
			return l / r; // well-defined IEEE 754: produces +-inf / NaN for r == 0
		} else {
			if (edgeArithmeticMode()) {
				return l / r;
			}
			return l / safeDivisorTraced<T>(r);
		}
	case Kind::Mod:
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else if constexpr (!std::is_floating_point_v<T>) {
			if (edgeArithmeticMode()) {
				return l % r;
			}
			return l % safeDivisorTraced<T>(r);
		} else {
			__builtin_unreachable();
		}
	case Kind::And:
		if constexpr (!std::is_floating_point_v<T>) {
			return l & r;
		} else {
			__builtin_unreachable();
		}
	case Kind::Or:
		if constexpr (!std::is_floating_point_v<T>) {
			return l | r;
		} else {
			__builtin_unreachable();
		}
	case Kind::Xor:
		if constexpr (!std::is_floating_point_v<T>) {
			return l ^ r;
		} else {
			__builtin_unreachable();
		}
	case Kind::Shl:
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else if constexpr (!std::is_floating_point_v<T>) {
			if (edgeArithmeticMode()) {
				return l << r;
			}
			return l << (r & TracedValue<T>(T(sizeof(T) * 8 - 1)));
		} else {
			__builtin_unreachable();
		}
	case Kind::Shr:
		if constexpr (std::is_same_v<T, bool>) {
			__builtin_unreachable();
		} else if constexpr (!std::is_floating_point_v<T>) {
			if (edgeArithmeticMode()) {
				return l >> r;
			}
			return l >> (r & TracedValue<T>(T(sizeof(T) * 8 - 1)));
		} else {
			__builtin_unreachable();
		}
	case Kind::LAnd: {
		// Real val<bool> conjunction under test. l and r are both already
		// evaluated (side-effect parity with the native oracle regardless of
		// whether && lowers short-circuiting), only the bool combine varies.
		val<bool> lb = l != TracedValue<T>(T(0));
		val<bool> rb = r != TracedValue<T>(T(0));
		return select(lb && rb, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	}
	case Kind::LOr: {
		val<bool> lb = l != TracedValue<T>(T(0));
		val<bool> rb = r != TracedValue<T>(T(0));
		return select(lb || rb, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	}
	case Kind::Eq:
		return select(l == r, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	case Kind::Ne:
		return select(l != r, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	case Kind::Lt:
		return select(l < r, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	case Kind::Le:
		return select(l <= r, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	case Kind::Gt:
		return select(l > r, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	case Kind::Ge:
		return select(l >= r, TracedValue<T>(T(1)), TracedValue<T>(T(0)));
	default:
		return TracedValue<T>(T(0)); // unreachable
	}
}

/// Traced mirror of EvalNative.hpp's evalNativeCall: fetch kids per the
/// selected callee's CallDescriptor (Callees.hpp) -- identical layout logic
/// to the generator and the native evaluator -- then invoke() the same
/// instantiation the native oracle calls directly, so the differential
/// surface is exactly the backend's Call/IndirectCall lowering:
/// argument count/type marshalling, narrow-integer ABI extension, float
/// register passing, void-return handling, and pointer argument marshalling.
template <typename T>
TracedValue<T> evalNautilusCall(const Ast& ast, const Node& n, std::span<const TracedValue<T>> args,
                                TracedEvalContext<T>& ctx) {
	const CallDescriptor callDesc = calleeDescriptor(n.imm);
	const int vStart = callValueKidStart(callDesc);
	TracedValue<T> v[3] = {TracedValue<T>(T(0)), TracedValue<T>(T(0)), TracedValue<T>(T(0))};
	// static_val, not a plain int: this loop's body calls evalNautilusGeneric
	// (and, transitively, invoke()) through one shared call site regardless of
	// which argument index is being evaluated. Nautilus's only sanctioned
	// trace-time-unrolled-loop constructs are val<T> (real runtime loop) and
	// static_val<T>/static_iterable (trace-time unrolled, see docs/loops.md
	// and docs/static-val.md) -- a plain int counter here means two
	// same-shaped sibling arguments (e.g. two bare Const kids) are traced
	// through an identical call-stack shape, which the tracer's Tag identity
	// (a raw __builtin_return_address chain, TagRecorder.cpp) cannot
	// distinguish, aborting with "Invalid trace. This is maybe caused by a
	// constant loop." static_val's counter is folded into the tracer's
	// Snapshot hash on every step specifically to prevent this.
	for (static_val<int> i = 0; i < callDesc.arity; ++i) {
		v[i] = evalNautilusGeneric<T>(ast, n.kid[vStart + i], args, ctx);
	}
	switch (n.imm % NUM_CALLEES) {
	case 0:
		return invoke(&calleeMix<T>, v[0], v[1]);
	case 1:
		return invoke(&calleeMin<T>, v[0], v[1]);
	case 2:
		return invoke(&calleeConstSeven<T>);
	case 3:
		return invoke(&calleeUnary<T>, v[0]);
	case 4:
		return invoke(&calleeSum3<T>, v[0], v[1], v[2]);
	case 5:
		return invoke(&calleeMixedTypes<T>, v[0], toCrossTraced<T>(v[1]));
	case 6:
		return static_cast<TracedValue<T>>(invoke(&calleeNarrowReturn<T>, v[0], v[1]));
	case 7:
		// void return: the node's value is its first value-domain kid,
		// mirroring how Kind::Store evaluates to the value it wrote.
		invoke(&calleeVoidNoop<T>, v[0], v[1]);
		return v[0];
	default: { // ptrSwap: kid[0] is the pointer-domain kid, v[0] is the value written.
		val<T*> p = evalNautilusPtr<T>(ast, n.kid[0], args, ctx).ptr;
		return invoke(&calleePtrSwap<T>, p, v[0]);
	}
	}
}

} // namespace detail

/// NAUTILUS_FUZZ_INJECT_FAULT=1 (tests only): the traced kernel computes its result plus one, as a tracer that records
/// a wrong operation would make it, so every compiling peer disagrees with the oracle and the interpreter does not. The
/// tests of what happens to a finding (its reproducer, the triage) get one this way without a bug in the library.
inline bool injectFault() {
	static const bool on = [] {
		const char* env = std::getenv("NAUTILUS_FUZZ_INJECT_FAULT");
		return env != nullptr && std::string_view(env) == "1";
	}();
	return on;
}

/// @p outlined holds the subtrees that become internal functions, built outside of the traced kernel.
template <typename T>
TracedValue<T> evalNautilus(const Ast& ast, val<T*> basePtr, std::span<const TracedValue<T>> args,
                            detail::OutlinedFunctions<T>* outlined = nullptr) {
	const ControlFlowScope controlFlow(ast);
	auto ctx = detail::makeEvalContext<T>(basePtr, outlined);
	if (usesVars(ast)) {
		ctx.vars.reserve(NUM_VARS);
		for (static_val<int> i = 0; i < NUM_VARS; ++i) {
			ctx.vars.emplace_back(args[static_cast<size_t>(static_cast<int>(i)) % args.size()]);
		}
	}
	if (usesPtrVars(ast)) {
		ctx.ptrVars.reserve(NUM_PTR_VARS);
		ctx.ptrVars.push_back({ctx.basePtr, val<int32_t>(0)});
		ctx.ptrVars.push_back({ctx.lastPtr, val<int32_t>(BUFFER_ELEMS - 1)});
	}
	TracedValue<T> result = detail::evalNautilusGeneric<T>(ast, ast.root, args, ctx);
	// what usesVars and usesPtrVars in Ast.hpp say, in this order
	if (usesPtrVars(ast)) {
		TracedValue<T> first = *ctx.ptrVars[0].ptr;
		TracedValue<T> second = *ctx.ptrVars[1].ptr;
		basePtr[3] = first;
		basePtr[4] = second;
	}
	if (usesVars(ast)) {
		for (static_val<int> i = 0; i < NUM_VARS; ++i) {
			basePtr[5 + static_cast<int>(i)] = ctx.vars[static_cast<size_t>(static_cast<int>(i))];
		}
	}
	if (injectFault() && tracing::inTracer()) {
		if constexpr (std::is_same_v<T, bool>) {
			result = !result;
		} else {
			result = result + TracedValue<T>(T(1));
		}
	}
	return result;
}

/// Traced counterpart of Types.hpp's convertClamped: converts a val<From>
/// kernel-boundary value (an extra "mixed" parameter, or the final result on
/// its way to a narrow/differently-typed return) into a val<To>, well-defined
/// for every input. Reuses detail::clampFloatToIntTraced for the one
/// UB-prone leg (float->int) exactly like castThroughTraced does for a
/// same-domain round-trip Cast; every other direction is a plain
/// static_cast, mirroring Types.hpp::convertClamped so the native oracle and
/// the traced kernel agree on every boundary conversion by construction.
template <typename From, typename To>
TracedValue<To> convertClampedTraced(TracedValue<From> v) {
	return detail::convertTraced<From, To>(v);
}

namespace detail {

template <typename Left, typename Right>
val<bool> compareEnumsTraced(Kind kind, const Left& l, const Right& r) {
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

/// Traced evaluator for the enum domain (see generateEnumAst), the mirror of NativeEnumEvaluator. @p Element is what
/// the buffer holds: in the original grammar the underlying type, so that a load and a store convert between it and the
/// enum, and in the extended one the enum itself.
template <typename E, typename Element>
struct TracedEnumEvaluator {
	using Underlying = std::underlying_type_t<E>;

	const Ast& ast;
	const TracedArgs<E, ENUM_NUM_PARAMS>& args;
	val<Element*> memory;
	std::vector<val<E>> vars;

	/// 0/1 as the enum: by a branch in the original grammar, by a select in the extended one.
	val<E> truth(const val<bool>& condition) {
		if (ast.extended) {
			return select(condition, val<E>(E(1)), E(0));
		}
		val<E> result(E(0));
		if (explicitControlFlow()) {
			If(condition, [&] { result = val<E>(E(1)); });
		} else if (condition) {
			result = val<E>(E(1));
		}
		return result;
	}

	val<E> eval(int idx) {
		const Node& n = ast.nodes[idx];
		switch (n.kind) {
		case Kind::Const:
			return val<E>(unpackImm<E>(n.imm));
		case Kind::Param:
			return args[n.imm % ENUM_NUM_PARAMS];
		case Kind::Load: {
			val<Element> loaded = *memory;
			return val<E>(loaded);
		}
		case Kind::Store: {
			val<E> v = eval(n.kid[1]);
			*memory = static_cast<val<Element>>(v);
			return v;
		}
		case Kind::Eq:
		case Kind::Ne:
		case Kind::Lt:
		case Kind::Le:
		case Kind::Gt:
		case Kind::Ge: {
			val<E> l = eval(n.kid[0]);
			val<E> r = eval(n.kid[1]);
			return truth(compareEnumsTraced(n.kind, l, r));
		}
		case Kind::MemBinary: {
			val<E> other = eval(n.kid[1]);
			if constexpr (std::is_same_v<Element, E>) {
				return truth(flagOf(n.imm) ? compareEnumsTraced(opOf(n.imm), other, *memory)
				                           : compareEnumsTraced(opOf(n.imm), *memory, other));
			} else {
				__builtin_unreachable(); // extended grammar only
			}
		}
		case Kind::Select: {
			val<E> c = eval(n.kid[0]);
			val<E> t = eval(n.kid[1]);
			val<E> f = eval(n.kid[2]);
			return select(c != E(0), t, f);
		}
		case Kind::If: {
			val<E> c = eval(n.kid[0]);
			val<E> result = eval(n.kid[2]);
			if (explicitControlFlow()) {
				If(c != E(0), [&] { result = eval(n.kid[1]); });
			} else if (c != E(0)) {
				result = eval(n.kid[1]);
			}
			return result;
		}
		case Kind::EnumCast: {
			val<E> v = eval(n.kid[0]);
			return dispatchIntType(static_cast<TypeId>(n.imm), [&]<typename To>() -> val<E> {
				return static_cast<val<E>>(static_cast<val<To>>(v));
			});
		}
		case Kind::Seq:
			(void) eval(n.kid[0]);
			return eval(n.kid[1]);
		case Kind::VarGet:
			return vars[varOf(n.imm)];
		case Kind::VarSet: {
			val<E> v = eval(n.kid[0]);
			return vars[varOf(n.imm)] = v;
		}
		case Kind::VarMove: {
			val<E> v = eval(n.kid[0]);
			val<E> moved = std::move(vars[varOf(n.imm)]);
			vars[varOf(n.imm)] = v;
			return moved;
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
val<E> evalNautilusEnum(const Ast& ast, val<Element*> basePtr, const TracedArgs<E, ENUM_NUM_PARAMS>& args) {
	const ControlFlowScope controlFlow(ast);
	detail::TracedEnumEvaluator<E, Element> evaluator {ast, args, basePtr, {}};
	if (usesVars(ast)) {
		evaluator.vars.reserve(NUM_VARS);
		for (static_val<int> i = 0; i < NUM_VARS; ++i) {
			evaluator.vars.push_back(args[static_cast<size_t>(static_cast<int>(i))]);
		}
	}
	val<E> result = evaluator.eval(ast.root);
	if (usesVars(ast)) {
		for (static_val<int> i = 0; i < NUM_VARS; ++i) {
			basePtr[5 + static_cast<int>(i)] =
			    static_cast<val<Element>>(evaluator.vars[static_cast<size_t>(static_cast<int>(i))]);
		}
	}
	return result;
}

} // namespace nautilus::fuzz
