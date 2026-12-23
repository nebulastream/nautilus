#pragma once

#include "ByteReader.hpp"
#include "Callees.hpp"
#include "Types.hpp"
#include <cstdint>
#include <string>
#include <type_traits>
#include <vector>

namespace nautilus::fuzz {

enum class Kind : uint8_t {
	// Leaves
	Const, // imm holds the literal value, packed via packImm<T>
	Param, // imm holds the parameter index in [0, numParams)
	// Binary arithmetic / bitwise (integer domain only, except Add/Sub/Mul/Div which also apply to floats)
	Add,
	Sub,
	Mul,
	Div, // integer domain: divisor forced non-zero
	Mod, // integer domain only
	And, // integer domain only
	Or,  // integer domain only
	Xor, // integer domain only
	Shl, // integer domain only; shift amount masked to [0, bit-width(T))
	Shr, // integer domain only; shift amount masked to [0, bit-width(T))
	// Comparisons, each yielding 0 or 1 (as T)
	Eq,
	Ne,
	Lt,
	Le,
	Gt,
	Ge,
	// Ternaries
	Select, // (cond, t, f): cond != 0 ? t : f, lowered to an IR select
	If,     // (cond, t, e): cond != 0 ? t : e, lowered to real control flow
	// Unary
	Neg, // integer and float domains: -x
	Not, // integer domain only: ~x
	// Logical ops on val<bool>: each operand is first turned into a bool via
	// `!= 0`, the bools are combined with the real val<bool> operator
	// (&&/||/!), and the result is selected back to 0/1 as T -- the same 0/1
	// convention as the comparisons above. Both operands are always evaluated
	// (they are value-domain subtrees evaluated *before* the bool op), so even
	// a short-circuiting && lowering cannot skip a Store side effect.
	LAnd,
	LOr,
	LNot,
	// Call: a real nautilus::invoke() of a pure native helper (Callees.hpp),
	// imm selects which one (modulo NUM_CALLEES). Each callee has its own
	// CallDescriptor (Callees.hpp) describing its kid layout: `arity`
	// value-domain kids (of type T), optionally preceded by one pointer-
	// domain kid (a bare Kind::PtrBase leaf, see pushPtrBase -- unlike
	// Load/Store, it's never a recursive PtrAdd/PtrSub offset expression,
	// since val<T*> arithmetic is already fuzzed there and this keeps the
	// callee's own already call-depth-heavy invoke() from also sitting atop
	// an independently recursive subtree) for the one callee that
	// reads/writes through the shared buffer pointer. Covers arities 0-3, a
	// mixed-fundamental-type signature (T plus a fixed cross-domain type), a
	// narrower-than-T return, a void return (the node's value falls back to
	// its first value-domain kid, mirroring how Kind::Store evaluates to the
	// value it wrote), and a pointer argument with an observable side
	// effect. The native oracle calls the identical instantiation directly,
	// so the differential surface is exactly the backend's Call
	// lowering: argument count/type marshalling, narrow-integer ABI
	// extension, float register passing, void-return handling, and pointer
	// argument marshalling.
	Call,
	// Cast: round-trips the single child through another type, i.e. (T)(To)x.
	// imm holds the target TypeId, drawn from any of the ten types -- this
	// can cross the int/float domain boundary (the output type is always T,
	// the surrounding tree's type, exactly like a same-domain cast; only the
	// intermediate type's domain changes). Whichever leg of the round trip
	// is float->int is range-clamped (NaN -> 0, out-of-range -> min/max) so
	// the cast is well-defined for every input; see castThrough in
	// EvalNative.hpp / EvalNautilus.hpp.
	Cast,
	// Bounded, data-dependent fold: kid[0]=count, kid[1]=init, kid[2]=body.
	// trips = clamp(eval(count)) in [0, LOOP_MAX_TRIPS]; acc = eval(init);
	// acc = eval(body) repeated `trips` times, with LoopIndex/LoopAcc bound
	// to the current iteration inside body. Lowered to a real traced `for`
	// loop on the Nautilus side, exercising loop-lowering (not unrolling).
	Loop,
	// Trace-time unrolled fold: imm = trip count (already in
	// [0, LOOP_MAX_TRIPS], fixed at generation time), kid[0] = init,
	// kid[1] = body. Same LoopIndex/LoopAcc binding as Loop, but the loop
	// control is a plain C++ `for` over a static_val<int64_t> counter, so
	// the tracer unrolls the body once per trip (each iteration sees its
	// index as a *constant*) -- exercising static_val's snapshot-hash
	// machinery and trace-time unrolling instead of loop lowering.
	StaticLoop,
	// Runtime-computed, unclamped-condition fold: kid[0]=init, kid[1]=cond,
	// kid[2]=body. acc = eval(init); then, up to LOOP_MAX_TRIPS times: if
	// eval(cond) == 0, stop; otherwise acc = eval(body) and repeat, with
	// LoopIndex/LoopAcc bound to the current iteration inside both cond and
	// body. Unlike Loop (whose trip count is a single clamped upfront
	// expression), the number of iterations here is discovered
	// incrementally from a loop-carried predicate that can depend on
	// values computed inside the loop -- a different loop CFG (guard +
	// latch) than Loop's counted `for`. Still provably terminating: the
	// hard trip cap is enforced identically on both sides regardless of
	// what the condition evaluates to. Lowered to a real traced loop
	// (bounded `for` with an internal data-dependent exit), never
	// unrolled.
	While,
	// Leaves, only legal while generating inside a Loop/StaticLoop/While
	// body: current iteration index / accumulator of the innermost
	// enclosing loop. No imm payload -- nesting uses simple shadowing
	// (innermost wins).
	LoopIndex,
	LoopAcc,
	// Conditional early exit / skip, only legal while generating inside a
	// Loop/While body (never StaticLoop -- see breakDepth in generateNode):
	// kid[0] = cond, kid[1] = value. `value` is always evaluated (side-effect
	// parity, same convention as Select/If's unconditionally-evaluated arm)
	// and becomes this node's own contribution to the surrounding
	// expression; if eval(cond) != 0, the innermost enclosing breakable
	// loop is additionally signalled to stop (LoopBreak) or move on to its
	// next iteration (LoopContinue) once the current body evaluation
	// finishes, via a real traced conditional break/continue -- exercising
	// the exit-edge / loop-live-out merge (LoopBreak) and the
	// back-edge-from-mid-body merge (LoopContinue) that a run-to-completion
	// loop never forms. If both a LoopBreak and a LoopContinue signal the
	// same iteration, break takes priority, identically on both sides.
	LoopBreak,
	LoopContinue,
	// --- Memory / pointer domain -------------------------------------------
	// A generated program owns one shared, fixed-size `T` buffer (BUFFER_ELEMS
	// elements). kid[0] of Load/Store/PtrToInt and both kids of the Ptr*
	// comparisons are *pointer-domain* nodes (Kind::PtrBase/PtrAdd/PtrSub, see
	// below) built by generatePtrNode, not by generateNode -- they evaluate to
	// a `T*` (val<T*> when traced), never to a `T`.
	//
	// Load: kid[0] = ptr-domain node. Value-domain result: *ptr.
	Load,
	// Store: kid[0] = ptr-domain node, kid[1] = value-domain node. Writes
	// through the pointer and yields the stored value, mirroring the value of
	// a C++ assignment expression (`*ptr = v` evaluates to `v`).
	Store,
	// PtrToInt: kid[0] = ptr-domain node. `(T)(uintptr_t)ptr`, exactly
	// `base_ptr_val`'s pointer -> arithmetic conversion.
	PtrToInt,
	// PtrEq/Ne/Lt/Le/Gt/Ge: both kids are ptr-domain nodes; yields 0/1 as T,
	// same convention as the value-domain comparisons above.
	PtrEq,
	PtrNe,
	PtrLt,
	PtrLe,
	PtrGt,
	PtrGe,
	// --- Pointer-domain nodes -----------------------------------------------
	// Never chosen directly by generateNode/INT_KINDS/FLOAT_KINDS, and never
	// the AST root -- only reachable as a kid of one of the memory-domain
	// nodes above, built by generatePtrNode. Always resolve to an in-bounds
	// index of the shared buffer -- provably so even when PtrAdd/PtrSub nest
	// (see generatePtrNode) -- so every Load/Store/comparison is guaranteed
	// well-defined by construction.
	//
	// PtrBase: the raw pointer parameter, i.e. `&memory[0]`. The only true
	// leaf of the pointer domain; every PtrAdd/PtrSub chain bottoms out here.
	PtrBase,
	// PtrAdd: kid[0] = a nested pointer-domain node (either a Kind::PtrBase
	// leaf, or -- up to PTR_MAX_HOPS deep, see generatePtrNode -- another
	// PtrAdd/PtrSub), kid[1] = value-domain offset expression (type T).
	// Result = `kid[0] + clampIndexMod<T>(offset, capacity)`, where the offset is
	// reduced modulo however much room is left between kid[0]'s (always
	// in-bounds, by induction) index and the end of the buffer, so the
	// result is provably in [0, BUFFER_ELEMS) for *any* value kid[0]
	// resolves to at runtime -- see evalNativePtr/evalNautilusPtr. When
	// kid[0] is the base leaf this reduces to the original single-hop
	// `base + clampBufferIndex<T>(offset)`. Exercises val<T*>::operator+,
	// chained hop-over-hop when nested.
	PtrAdd,
	// PtrSub: same kid layout as PtrAdd. Result = `kid[0] -
	// clampIndexMod<T>(offset, capacity)`, the offset reduced modulo however much
	// room is left between index 0 and kid[0]'s index -- the mirror-image
	// bound of PtrAdd's. When kid[0] is the base leaf this reduces to the
	// original `(base + (BUFFER_ELEMS - 1)) - clampBufferIndex<T>(offset)`.
	// Exercises val<T*>::operator-, chained hop-over-hop when nested.
	PtrSub
};

struct Node {
	Kind kind;
	uint64_t imm = 0;
	int kid[3] = {-1, -1, -1};
};

struct Ast {
	std::vector<Node> nodes;
	int root = -1;
};

/// Depth / node budget bounds. Kept small so each program compiles quickly
/// (this is a soundness fuzzer, not a throughput one) and generation always
/// terminates even on huge inputs.
inline constexpr int MAX_DEPTH = 6;
inline constexpr int MAX_NODES = 64;

/// Upper bound on a Loop node's trip count (inclusive), enforced identically
/// by EvalNative.hpp and EvalNautilus.hpp (and used directly as the bound of
/// StaticLoop's generation-time constant trip count). Compile cost is
/// governed by AST node count for Loop (its body is traced once regardless
/// of how many times the compiled loop executes it), but multiplies trace
/// size for StaticLoop, whose body is unrolled at trace time.
inline constexpr int LOOP_MAX_TRIPS = 8;

/// Number of `T` elements in the shared buffer every generated program is
/// handed a pointer to (see Kind::PtrBase). Every pointer-domain node
/// (generatePtrNode) is constructed so it always lands in [0, BUFFER_ELEMS),
/// so Load/Store/PtrToInt/Ptr-comparisons never read or write out of bounds --
/// small enough to keep the oracle/traced buffers cheap, large enough to make
/// pointer differences/comparisons non-trivial.
inline constexpr int BUFFER_ELEMS = 8;

/// Maximum number of chained `PtrAdd`/`PtrSub` hops `generatePtrNode` may
/// nest on top of the `PtrBase` leaf (a bare `PtrBase` is zero hops; the
/// original single-hop `base + clampBufferIndex(x)`/`end - clampBufferIndex(x)`
/// is one hop). Bounded purely to keep pointer-domain subtrees small and AST
/// generation deterministic/terminating -- staying in bounds does not depend
/// on this constant: `evalNativePtr`/`evalNautilusPtr` derive each hop's
/// clamp modulus from however much room is actually left between the
/// previous hop's (already-proven in-bounds) index and the buffer edge, so
/// the in-bounds invariant holds inductively for a chain of any length.
inline constexpr int PTR_MAX_HOPS = 2;

namespace detail {

// Load/Store/PtrToInt/Ptr-comparisons (below) are appended identically to
// both INT_KINDS and FLOAT_KINDS: a buffer of T is equally meaningful (and
// equally safe, given generatePtrNode's bounded construction) regardless of
// T's domain.
inline constexpr Kind INT_KINDS[] = {
    Kind::Add,    Kind::Sub,   Kind::Mul,        Kind::Div,   Kind::Mod,  Kind::And,   Kind::Or,       Kind::Xor,
    Kind::Shl,    Kind::Shr,   Kind::Eq,         Kind::Ne,    Kind::Lt,   Kind::Le,    Kind::Gt,       Kind::Ge,
    Kind::Select, Kind::If,    Kind::Neg,        Kind::Not,   Kind::LAnd, Kind::LOr,   Kind::LNot,     Kind::Call,
    Kind::Cast,   Kind::Loop,  Kind::StaticLoop, Kind::While, Kind::Load, Kind::Store, Kind::PtrToInt, Kind::PtrEq,
    Kind::PtrNe,  Kind::PtrLt, Kind::PtrLe,      Kind::PtrGt, Kind::PtrGe};

inline constexpr Kind FLOAT_KINDS[] = {
    Kind::Add,   Kind::Sub,   Kind::Mul,    Kind::Div,        Kind::Eq,    Kind::Ne,   Kind::Lt,    Kind::Le,
    Kind::Gt,    Kind::Ge,    Kind::Select, Kind::If,         Kind::Neg,   Kind::LAnd, Kind::LOr,   Kind::LNot,
    Kind::Call,  Kind::Cast,  Kind::Loop,   Kind::StaticLoop, Kind::While, Kind::Load, Kind::Store, Kind::PtrToInt,
    Kind::PtrEq, Kind::PtrNe, Kind::PtrLt,  Kind::PtrLe,      Kind::PtrGt, Kind::PtrGe};

/// val<bool> (val_bool.hpp) is a much smaller specialization than the
/// arithmetic/float types: no arithmetic (+-*/%), no shifts, no real bitwise
/// complement -- only &,|,^ (bitwise, but equivalent to logical for a 0/1
/// domain), &&,||,! (real short-circuit-aware logical ops), ==/!=, and the
/// probability-hint API. `Cast`/`Loop`/`StaticLoop`/`Neg`/`PtrToInt`/the six
/// `Ptr*` comparisons are deliberately excluded -- some because val<bool> (or
/// val<bool*>) has no such operator at all, some (PtrToInt) because
/// val<bool*> has no pointer->integer conversion (val_ptr.hpp's cast operator
/// explicitly excludes bool). `Kind::Not` is generated but is special-cased
/// by both evaluators to mean logical negation (`!`), not the bitwise `~`
/// used for the integer domain -- see the Kind::Not handling in
/// EvalNative.hpp/EvalNautilus.hpp.
inline constexpr Kind BOOL_KINDS[] = {Kind::And,  Kind::Or,     Kind::Xor,  Kind::Not,  Kind::Eq,
                                      Kind::Ne,   Kind::Select, Kind::If,   Kind::LAnd, Kind::LOr,
                                      Kind::LNot, Kind::Call,   Kind::Load, Kind::Store};

inline int arity(Kind k) {
	switch (k) {
	case Kind::Const:
	case Kind::Param:
	case Kind::LoopIndex:
	case Kind::LoopAcc:
	case Kind::PtrBase:
		return 0;
	case Kind::Neg:
	case Kind::Not:
	case Kind::LNot:
	case Kind::Cast:
	case Kind::Load:
	case Kind::PtrToInt:
		return 1;
	case Kind::Select:
	case Kind::If:
	case Kind::Loop:
	case Kind::While:
		return 3;
	default:
		// Includes LoopBreak/LoopContinue (kid[0] = cond, kid[1] = value) and
		// PtrAdd/PtrSub (kid[0] = nested pointer-domain node, kid[1] =
		// value-domain offset expression -- see generatePtrNode).
		return 2;
	}
}

/// True for the six pointer-domain comparison kinds (both kids are
/// pointer-domain nodes, unlike Eq..Ge whose kids are value-domain).
inline bool isPtrCompare(Kind k) {
	return k >= Kind::PtrEq && k <= Kind::PtrGe;
}

template <typename T>
int generateNode(Ast& ast, ByteReader& reader, int depth, int& budget, int loopDepth, int breakDepth,
                 uint32_t numParams);

/// Push a bare `Kind::PtrBase` leaf (the raw buffer pointer, no offset) --
/// used for calleePtrSwap's pointer argument instead of the general
/// generatePtrNode below. Pointer arithmetic through `invoke()` isn't this
/// fuzzer's soundness concern (`val<T*>::operator+/-` is already fuzzed via
/// Load/Store/PtrToInt/Ptr-comparisons); keeping calleePtrSwap's own operand
/// shallow avoids stacking its already call-depth-heavy `invoke()` case atop
/// an independently recursive offset subtree.
inline int pushPtrBase(Ast& ast) {
	Node node;
	node.kind = Kind::PtrBase;
	const int idx = static_cast<int>(ast.nodes.size());
	ast.nodes.push_back(node);
	return idx;
}

/// Build a bounded pointer-domain expression: either the raw base pointer, or
/// an offset from a nested pointer-domain expression (`Kind::PtrAdd`/
/// `Kind::PtrSub`) computed from a value-domain offset expression. May nest
/// up to `PTR_MAX_HOPS` hops deep (`hopsRemaining` counts hops still
/// available, decremented on each recursive call for kid[0], the nested
/// pointer -- kid[1], the offset expression, is always value-domain, never
/// pointer-domain, so nesting only ever grows along kid[0]). Every pointer
/// this can produce is still provably in [0, BUFFER_ELEMS) by construction:
/// `evalNativePtr`/`evalNautilusPtr` never apply a fixed modulus to a hop's
/// offset, they derive it from however much room is actually left between
/// the *previous* hop's (already-proven in-bounds) index and the relevant
/// buffer edge, so nesting to any depth preserves the invariant inductively
/// -- `PTR_MAX_HOPS` only bounds tree size/generation cost, not soundness.
/// `depth`/`budget`/`loopDepth`/`breakDepth`/`numParams` are threaded through
/// exactly like generateNode's, so the shared node budget still bounds total
/// tree size.
template <typename T>
int generatePtrNode(Ast& ast, ByteReader& reader, int depth, int& budget, int loopDepth, int breakDepth,
                    uint32_t numParams, int hopsRemaining = PTR_MAX_HOPS) {
	const uint8_t sel = reader.byte();
	bool leaf = depth <= 0 || budget <= 1 || reader.exhausted() || hopsRemaining <= 0 || (sel & 0x1) == 0;
	if constexpr (std::is_same_v<T, bool>) {
		// val<bool> has no arithmetic to build a PtrAdd/PtrSub offset from (see
		// BOOL_KINDS); every bool-domain pointer node stays at the buffer's
		// base slot instead.
		leaf = true;
	}

	Node node;
	if (leaf) {
		node.kind = Kind::PtrBase;
		const int idx = static_cast<int>(ast.nodes.size());
		ast.nodes.push_back(node);
		return idx;
	}

	node.kind = (sel & 0x2) ? Kind::PtrAdd : Kind::PtrSub;
	--budget;
	node.kid[0] =
	    generatePtrNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams, hopsRemaining - 1);
	node.kid[1] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
	const int idx = static_cast<int>(ast.nodes.size());
	ast.nodes.push_back(node);
	return idx;
}

/// `loopDepth` counts how many Loop/StaticLoop/While bodies the recursion is
/// currently nested inside; LoopIndex/LoopAcc are only legal leaves while
/// it's > 0. `breakDepth` counts how many Loop/While bodies specifically
/// (never StaticLoop) the recursion is nested inside; LoopBreak/LoopContinue
/// are only legal while it's > 0, since a trace-time-unrolled StaticLoop has
/// no real per-iteration branch to hook a data-dependent early exit/skip
/// into -- unrolling always runs every iteration regardless of runtime data.
/// Both are passed by value: they naturally "pop" back down via the call
/// stack on return, no explicit restore needed. `numParams` is the number of
/// value-domain kernel parameters Kind::Param may reference (the AST's
/// logical arity, independent of the concrete kernel signature the harness
/// eventually compiles it into).
template <typename T>
int generateNode(Ast& ast, ByteReader& reader, int depth, int& budget, int loopDepth, int breakDepth,
                 uint32_t numParams) {
	const uint8_t sel = reader.byte();
	const bool forcedLeaf = depth <= 0 || budget <= 1 || reader.exhausted();
	// Bias toward smaller trees: ~1/4 of eligible nodes become leaves.
	const bool leaf = forcedLeaf || (sel & 0x3) == 0;

	Node node;
	if (leaf) {
		// ~1/4 of in-loop leaves reference the innermost loop's index/acc. A leaf that the bias chose has the two low
		// bits clear, so its choice is in the high ones: tested against the low bits it could never be true, and the
		// bodies of random loops would hardly use their loop.
		if (loopDepth > 0 && (forcedLeaf ? (sel & 0x6) == 0x6 : (sel & 0x18) == 0x18)) {
			node.kind = (sel & (forcedLeaf ? 0x1 : 0x20)) ? Kind::LoopAcc : Kind::LoopIndex;
		} else if (sel & 0x4) {
			node.kind = Kind::Param;
			node.imm = reader.byte() % numParams;
		} else {
			node.kind = Kind::Const;
			node.imm = packImm<T>(reader.consume<T>());
		}
		const int idx = static_cast<int>(ast.nodes.size());
		ast.nodes.push_back(node);
		return idx;
	}

	if (breakDepth > 0 && (sel & 0x18) == 0x18) {
		// ~1/16 chance inside a real (non-unrolled) loop body: emit a
		// conditional break/continue instead of consulting the normal kind
		// table below.
		node.kind = (sel & 0x1) ? Kind::LoopContinue : Kind::LoopBreak;
	} else if constexpr (std::is_floating_point_v<T>) {
		constexpr uint32_t kindCount = sizeof(FLOAT_KINDS) / sizeof(FLOAT_KINDS[0]);
		node.kind = FLOAT_KINDS[reader.byte() % kindCount];
	} else if constexpr (std::is_same_v<T, bool>) {
		constexpr uint32_t kindCount = sizeof(BOOL_KINDS) / sizeof(BOOL_KINDS[0]);
		node.kind = BOOL_KINDS[reader.byte() % kindCount];
	} else {
		constexpr uint32_t kindCount = sizeof(INT_KINDS) / sizeof(INT_KINDS[0]);
		node.kind = INT_KINDS[reader.byte() % kindCount];
	}
	--budget;

	if (node.kind == Kind::Cast) {
		// Target may be any of the ten types, crossing the int/float domain
		// boundary (see the Kind::Cast comment for why this stays sound).
		constexpr uint32_t typeCount = sizeof(ALL_TYPES) / sizeof(ALL_TYPES[0]);
		node.imm = static_cast<uint64_t>(ALL_TYPES[reader.byte() % typeCount]);
	} else if (node.kind == Kind::Call) {
		node.imm = reader.byte() % NUM_CALLEES;
	}

	if constexpr (std::is_same_v<T, bool>) {
		// Exercise val<bool>::setIsTrueProbability(): on some If/Select nodes,
		// pack a "has hint" flag (bit 0) plus a probability byte (bits 8-15)
		// into imm, otherwise unused for these kinds. This is decoded and
		// applied only by the traced evaluator (EvalNautilus.hpp) -- the
		// native oracle never reads it, matching that this is a codegen hint
		// only and must never change the computed result (the differential
		// check against the oracle is exactly what verifies that).
		if (node.kind == Kind::Select || node.kind == Kind::If) {
			const uint8_t hintSel = reader.byte();
			if (hintSel & 0x1) {
				const uint8_t probByte = reader.byte();
				node.imm = uint64_t(1) | (uint64_t(probByte) << 8);
			}
		}
	}

	const int childCount = arity(node.kind);
	// Children must be generated before the parent is pushed so that parent
	// indices stay greater than their children (handy for evaluation/printing).
	int kids[3] = {-1, -1, -1};
	if (node.kind == Kind::Loop) {
		// count (kid[0]) and init (kid[1]) live in the *outer* scope -- they
		// must not see this loop's own LoopIndex/LoopAcc. Only the body
		// (kid[2]) is generated one loop (and one break scope) deeper.
		kids[0] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
		kids[1] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
		kids[2] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth + 1, breakDepth + 1, numParams);
	} else if (node.kind == Kind::While) {
		// init (kid[0]) lives in the *outer* scope. cond (kid[1]) and body
		// (kid[2]) both see this loop's LoopIndex/LoopAcc and are legal
		// LoopBreak/LoopContinue sites.
		kids[0] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
		kids[1] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth + 1, breakDepth + 1, numParams);
		kids[2] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth + 1, breakDepth + 1, numParams);
	} else if (node.kind == Kind::StaticLoop) {
		// Trip count is a generation-time constant (imm), not an expression:
		// a trace-time loop cannot depend on runtime data by definition. The
		// body is one loop deeper (LoopIndex/LoopAcc legal) but *not* one
		// break scope deeper (LoopBreak/LoopContinue stay illegal -- see
		// generateNode's breakDepth comment).
		node.imm = reader.byte() % (LOOP_MAX_TRIPS + 1);
		kids[0] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
		kids[1] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth + 1, breakDepth, numParams);
	} else if (node.kind == Kind::Load || node.kind == Kind::PtrToInt) {
		kids[0] = generatePtrNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
	} else if (node.kind == Kind::Store) {
		kids[0] = generatePtrNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
		kids[1] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
	} else if (node.kind == Kind::Call) {
		// Kid layout driven by the callee's own CallDescriptor (Callees.hpp),
		// not a fixed arity, so the generator can never drift from what the
		// evaluators expect for a given callee -- see callValueKidStart.
		const CallDescriptor callDesc = calleeDescriptor(node.imm);
		int slot = 0;
		if (callDesc.usesPointer) {
			kids[slot++] = pushPtrBase(ast);
		}
		for (int i = 0; i < callDesc.arity; ++i) {
			kids[slot++] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
		}
	} else if (isPtrCompare(node.kind)) {
		kids[0] = generatePtrNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
		kids[1] = generatePtrNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
	} else {
		for (int i = 0; i < childCount; ++i) {
			kids[i] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
		}
	}
	node.kid[0] = kids[0];
	node.kid[1] = kids[1];
	node.kid[2] = kids[2];
	const int idx = static_cast<int>(ast.nodes.size());
	ast.nodes.push_back(node);
	return idx;
}

} // namespace detail

/// Build a random, always-valid AST of type T from the reader. Never returns
/// an empty tree: an empty buffer yields a single Const(0) leaf. `numParams`
/// bounds which parameter indices Kind::Param leaves may reference (must be
/// >= 1); it is independent of the concrete kernel signature the harness
/// eventually compiles the AST into.
template <typename T>
Ast generate(ByteReader& reader, uint32_t numParams) {
	Ast ast;
	ast.nodes.reserve(MAX_NODES + 1);
	int budget = MAX_NODES;
	ast.root = detail::generateNode<T>(ast, reader, MAX_DEPTH, budget, /*loopDepth=*/0, /*breakDepth=*/0, numParams);
	return ast;
}

namespace detail {

/// val<enum> (val_enum.hpp) supports only construction/copy, ==/!=, and (via
/// the underlying-integer buffer the harness hands it -- see
/// evalNautilusFuzzEnum and checkOneEnum in Harness.hpp) Load/Store: no
/// arithmetic, bitwise, or pointer-offset operator exists for it at all.
/// Generation is therefore a small, bespoke function rather than another
/// generateNode<T> instantiation. Load/Store always target the buffer's base
/// slot -- there is no offset-producing operator to build a PtrAdd/PtrSub
/// from -- represented by a Kind::PtrBase leaf so the shared pretty-printer
/// (print<T> below) renders it unchanged.
inline constexpr Kind ENUM_KINDS[] = {Kind::Eq, Kind::Ne, Kind::Load, Kind::Store};

inline int generateEnumNode(Ast& ast, ByteReader& reader, int depth, int& budget) {
	const uint8_t sel = reader.byte();
	const bool leaf = depth <= 0 || budget <= 1 || reader.exhausted() || (sel & 0x3) == 0;

	Node node;
	if (leaf) {
		if (sel & 0x4) {
			node.kind = Kind::Param;
			node.imm = reader.byte() % ENUM_NUM_PARAMS;
		} else {
			node.kind = Kind::Const;
			node.imm = packImm<FuzzEnum>(reader.consume<FuzzEnum>());
		}
		const int idx = static_cast<int>(ast.nodes.size());
		ast.nodes.push_back(node);
		return idx;
	}

	constexpr uint32_t kindCount = sizeof(ENUM_KINDS) / sizeof(ENUM_KINDS[0]);
	node.kind = ENUM_KINDS[reader.byte() % kindCount];
	--budget;

	if (node.kind == Kind::Load || node.kind == Kind::Store) {
		Node ptrBase;
		ptrBase.kind = Kind::PtrBase;
		node.kid[0] = static_cast<int>(ast.nodes.size());
		ast.nodes.push_back(ptrBase);
		if (node.kind == Kind::Store) {
			node.kid[1] = generateEnumNode(ast, reader, depth - 1, budget);
		}
	} else { // Kind::Eq / Kind::Ne
		node.kid[0] = generateEnumNode(ast, reader, depth - 1, budget);
		node.kid[1] = generateEnumNode(ast, reader, depth - 1, budget);
	}
	const int idx = static_cast<int>(ast.nodes.size());
	ast.nodes.push_back(node);
	return idx;
}

} // namespace detail

/// Build a random enum-domain AST (see detail::generateEnumNode). Mirrors
/// generate<T> for the other domains but is not an instantiation of it --
/// val<enum>'s much smaller operator set doesn't fit generateNode<T>'s shared
/// machinery (see the Kind::Not/Cast/PtrToInt gating in
/// EvalNative.hpp/EvalNautilus.hpp for how much extra care even val<bool>,
/// which fits far more of that machinery, already needs).
inline Ast generateFuzzEnumAst(ByteReader& reader) {
	Ast ast;
	ast.nodes.reserve(MAX_NODES + 1);
	int budget = MAX_NODES;
	ast.root = detail::generateEnumNode(ast, reader, MAX_DEPTH, budget);
	return ast;
}

namespace detail {

inline const char* opSymbol(Kind k) {
	switch (k) {
	case Kind::Add:
		return "+";
	case Kind::Sub:
		return "-";
	case Kind::Mul:
		return "*";
	case Kind::Div:
		return "/";
	case Kind::Mod:
		return "%";
	case Kind::And:
		return "&";
	case Kind::Or:
		return "|";
	case Kind::Xor:
		return "^";
	case Kind::Shl:
		return "<<";
	case Kind::Shr:
		return ">>";
	case Kind::Eq:
		return "==";
	case Kind::Ne:
		return "!=";
	case Kind::Lt:
		return "<";
	case Kind::Le:
		return "<=";
	case Kind::Gt:
		return ">";
	case Kind::Ge:
		return ">=";
	default:
		return "?";
	}
}

template <typename T>
void print(const Ast& ast, int idx, std::string& out) {
	const Node& n = ast.nodes[idx];
	switch (n.kind) {
	case Kind::Const:
		out += formatValue<T>(unpackImm<T>(n.imm)) + typeSuffix<T>();
		return;
	case Kind::Param:
		out += "p" + std::to_string(n.imm);
		return;
	case Kind::LoopIndex:
		// Always refers to the innermost enclosing loop -- ambiguous to read
		// back out of a nested-loop printout, but this is a debug-only
		// printer; crash reports also include the full args + expected/got.
		out += "li";
		return;
	case Kind::LoopAcc:
		out += "la";
		return;
	case Kind::Neg:
		out += "(-";
		print<T>(ast, n.kid[0], out);
		out += ")";
		return;
	case Kind::Not:
		// Bool domain: Not means logical negation, not bitwise complement --
		// see the Kind::Not handling in EvalNative.hpp/EvalNautilus.hpp.
		out += std::is_same_v<T, bool> ? "(!" : "(~";
		print<T>(ast, n.kid[0], out);
		out += ")";
		return;
	case Kind::LNot:
		out += "(!(";
		print<T>(ast, n.kid[0], out);
		out += " != 0) ? 1 : 0)";
		return;
	case Kind::LAnd:
	case Kind::LOr:
		out += "((";
		print<T>(ast, n.kid[0], out);
		out += " != 0 ";
		out += (n.kind == Kind::LAnd) ? "&&" : "||";
		out += " ";
		print<T>(ast, n.kid[1], out);
		out += " != 0) ? 1 : 0)";
		return;
	case Kind::Call: {
		const CallDescriptor callDesc = calleeDescriptor(n.imm);
		out += calleeName(n.imm);
		out += "(";
		bool firstArg = true;
		if (callDesc.usesPointer) {
			print<T>(ast, n.kid[0], out);
			firstArg = false;
		}
		const int vStart = callValueKidStart(callDesc);
		for (int i = 0; i < callDesc.arity; ++i) {
			if (!firstArg) {
				out += ", ";
			}
			print<T>(ast, n.kid[vStart + i], out);
			firstArg = false;
		}
		out += ")";
		return;
	}
	case Kind::Cast: {
		const TypeId target = static_cast<TypeId>(n.imm);
		out += "(";
		out += typeName(target);
		out += ")(";
		print<T>(ast, n.kid[0], out);
		out += ")";
		return;
	}
	case Kind::Select:
		out += "sel(";
		print<T>(ast, n.kid[0], out);
		out += " != 0, ";
		print<T>(ast, n.kid[1], out);
		out += ", ";
		print<T>(ast, n.kid[2], out);
		out += ")";
		return;
	case Kind::If:
		out += "if(";
		print<T>(ast, n.kid[0], out);
		out += " != 0, ";
		print<T>(ast, n.kid[1], out);
		out += ", ";
		print<T>(ast, n.kid[2], out);
		out += ")";
		return;
	case Kind::Loop:
		out += "loop(count=";
		print<T>(ast, n.kid[0], out);
		out += ", init=";
		print<T>(ast, n.kid[1], out);
		out += ", body=";
		print<T>(ast, n.kid[2], out);
		out += ")";
		return;
	case Kind::StaticLoop:
		out += "sloop(trips=" + std::to_string(n.imm) + ", init=";
		print<T>(ast, n.kid[0], out);
		out += ", body=";
		print<T>(ast, n.kid[1], out);
		out += ")";
		return;
	case Kind::While:
		out += "while(init=";
		print<T>(ast, n.kid[0], out);
		out += ", cond=";
		print<T>(ast, n.kid[1], out);
		out += ", body=";
		print<T>(ast, n.kid[2], out);
		out += ")";
		return;
	case Kind::LoopBreak:
		out += "brk(cond=";
		print<T>(ast, n.kid[0], out);
		out += ", value=";
		print<T>(ast, n.kid[1], out);
		out += ")";
		return;
	case Kind::LoopContinue:
		out += "cont(cond=";
		print<T>(ast, n.kid[0], out);
		out += ", value=";
		print<T>(ast, n.kid[1], out);
		out += ")";
		return;
	case Kind::Load:
		out += "*(";
		print<T>(ast, n.kid[0], out);
		out += ")";
		return;
	case Kind::Store:
		out += "(*(";
		print<T>(ast, n.kid[0], out);
		out += ") = ";
		print<T>(ast, n.kid[1], out);
		out += ")";
		return;
	case Kind::PtrToInt:
		out += "(uintptr_t)(";
		print<T>(ast, n.kid[0], out);
		out += ")";
		return;
	case Kind::PtrEq:
	case Kind::PtrNe:
	case Kind::PtrLt:
	case Kind::PtrLe:
	case Kind::PtrGt:
	case Kind::PtrGe: {
		const char* sym = "?";
		switch (n.kind) {
		case Kind::PtrEq:
			sym = "==";
			break;
		case Kind::PtrNe:
			sym = "!=";
			break;
		case Kind::PtrLt:
			sym = "<";
			break;
		case Kind::PtrLe:
			sym = "<=";
			break;
		case Kind::PtrGt:
			sym = ">";
			break;
		default:
			sym = ">=";
			break;
		}
		out += "((";
		print<T>(ast, n.kid[0], out);
		out += " ";
		out += sym;
		out += " ";
		print<T>(ast, n.kid[1], out);
		out += ") ? 1 : 0)";
		return;
	}
	case Kind::PtrBase:
		out += "mem";
		return;
	case Kind::PtrAdd:
		out += "(";
		print<T>(ast, n.kid[0], out);
		out += " + idx(";
		print<T>(ast, n.kid[1], out);
		out += "))";
		return;
	case Kind::PtrSub:
		out += "(";
		print<T>(ast, n.kid[0], out);
		out += " - idx(";
		print<T>(ast, n.kid[1], out);
		out += "))";
		return;
	default:
		break;
	}
	// Binary node: comparisons are wrapped so the 0/1 result is explicit.
	const bool isCmp = n.kind >= Kind::Eq && n.kind <= Kind::Ge;
	if (isCmp) {
		out += "(";
	}
	out += "(";
	print<T>(ast, n.kid[0], out);
	out += " ";
	out += opSymbol(n.kind);
	out += " ";
	print<T>(ast, n.kid[1], out);
	out += ")";
	if (isCmp) {
		out += " ? 1 : 0)";
	}
}

} // namespace detail

/// Render the AST as a human-readable expression for failure reports and for
/// turning a saved crash input into a fixed regression test.
template <typename T>
std::string toString(const Ast& ast) {
	std::string out;
	if (ast.root >= 0) {
		detail::print<T>(ast, ast.root, out);
	}
	return out;
}

} // namespace nautilus::fuzz
