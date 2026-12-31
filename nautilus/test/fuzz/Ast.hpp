#pragma once

#include "ByteReader.hpp"
#include "Callees.hpp"
#include "LibraryOps.hpp"
#include "Types.hpp"
#include <algorithm>
#include <cstdint>
#include <iterator>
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
	PtrSub,
	// --- Extended grammar -----------------------------------------------------
	// Generated only for an Ast with `extended` set (see there). These nodes read and write the variables of the
	// program: NUM_VARS values of type T, `v0`.., which start as the parameters, and NUM_PTR_VARS pointers into the
	// buffer, `q0`.., which start at its first and its last element. A variable is one `val` for the whole kernel, so
	// an assignment in a branch or a loop body is a merge or a loop-carried value. imm says which variable (varOf) and
	// which operation (opOf, flagOf). A kid is evaluated before the variable or element is read, as C++ evaluates the
	// right side of an assignment first.
	//
	// Seq: evaluates kid[0], then kid[1], and is the value of the latter: the `;` of the language.
	Seq,
	VarGet,       // leaf: a copy of the variable
	VarSet,       // v = kid[0]
	VarStep,      // ++v, v++, --v or v--
	VarAssign,    // v op= kid[0]
	VarAssignMem, // v op= *kid[0], with the element as the operand
	VarMove,      // auto y = std::move(v); v = kid[0]; the value is y, which the assignment must not change
	VarSwap,      // std::swap(v, w); the value is v
	MemStep,      // ++*p, (*p)++, --*p or (*p)--
	MemAssign,    // *kid[0] op= kid[1]
	MemAssignMem, // *kid[0] op= *kid[1]
	MemBinary,    // *kid[0] op kid[1], or the other way around: the element itself is the operand, loaded last
	SelectMixed,  // kid[0] != 0 ? kid[1] : (U)kid[2] in the common type of T and U, converted to T
	TruthNot,     // !kid[0] on the number itself, not on `kid[0] != 0`
	TruthAnd,     // kid[0] && kid[1], both evaluated
	TruthOr,      // kid[0] || kid[1], both evaluated
	TruthIf,      // If, with the number itself as the condition
	PtrDiff,      // (T)(kid[0] - kid[1])
	// The element `mem[*q]`, with q = kid[0] and `*q = idx(kid[1])` stored right before, so the index read from memory
	// is in bounds. IndexedAssign: mem[*q] op= kid[2]. Integers only.
	IndexedLoad,
	IndexedAssign,
	// Pointer-domain nodes of the extended grammar
	PtrVar,       // leaf: a copy of the pointer variable
	PtrVarSet,    // q = kid[0]
	PtrVarMove,   // auto p = std::move(q); q = kid[0]; the value is p
	PtrVarSwap,   // std::swap(q0, q1); the value is q0
	PtrVarStep,   // ++q, q++, --q or q--, in a branch that is taken if q stays in the buffer
	PtrVarMoveBy, // q += n or q -= n with the offset kid[0], reduced as that of PtrAdd and PtrSub
	PtrVarCast,   // auto c = (U*)q; c += n; the value is (T*)c. q must stay where it is
	// Enum domain only: static_cast<E>(static_cast<U>(kid[0])) with an integer type U.
	EnumCast,
	// The buffer as elements of another type U of at most the size of T (accessType and accessLane of imm): the element
	// kid[0], read or written through a U*, at the offset of one of the U that it has room for. Not for bool. A float
	// that is NaN is not read this way: which NaN an operation returns is not defined.
	LoadAs,  // (T)((U*)kid[0])[lane]
	StoreAs, // ((U*)kid[0])[lane] = (U)kid[1]; the value is that U, converted back to T
	// The functions of nautilus/val_memcpy.hpp on elements of the buffer. The number of elements is as large as kid[2]
	// asks for and the buffer (for memcpy: the distance of the two ranges) allows.
	MemMove,    // memmove(kid[0], kid[1], n), or memcpy if flagOf; the value is *kid[0] afterwards
	MemFill,    // memset(kid[0], byte, n elements), with n from kid[1]; the value is *kid[0] afterwards
	MemCompare, // the sign of memcmp(kid[0], kid[1], n) as -1, 0 or 1 (converted to T). Integers only
	// f(kid[1], kid[2]) with f = kid[0] != 0 ? mix : min, a pointer the kernel chooses at runtime. With flagOf, a
	// pointer to a function that may throw.
	CallIndirect,
	// calleeMayThrow(kid[0]), which throws CalleeException for some arguments. That ends the program.
	CallMayThrow,
	// { ScopeGuard guard(kid[0], kid[1]); kid[2] }: the destructor of the guard stores kid[1] into the element, also
	// when kid[2] throws.
	Scoped,
	// A struct on the stack of the kernel, with the fields kid[0] and kid[1]. imm says what happens to it, see
	// LocalStructOp.
	LocalStruct,
	// The functions of LibraryOps.hpp; imm is the operation.
	LibUnary,
	LibBinary,
	LibTernary, // floating point only
	Overflow,   // integers only
	// (u << k) | (u >> (width - k)) of the unsigned u = kid[0]: the rotation that a backend has to recognize. imm is k,
	// from 1 to the width less one. Integers only.
	ShiftRotate,
	// A loop over n elements at p = kid[0] and q = kid[1], as many as the buffer has room for, with x = kid[2]; see
	// ColumnLoopOp. The ranges may overlap. Its counter has 64 bits and nothing leaves it early, which is what the loop
	// vectorizer and strength reduction look for, and what the loops of Kind::Loop hardly ever are. Not for bool.
	ColumnLoop
};

/// The body of a Kind::ColumnLoop (in opOf(imm) an operator of the compound assignments, where it says `op`). Rows are
/// kept if `q[i] < x`. The value is that of `acc`, which starts at x, or the number of rows that were appended.
enum class ColumnLoopOp : uint8_t {
	Update,    // p[i] = p[i] op x
	Transform, // p[i] = q[i] op x
	SumIf,     // if (kept) acc += q[i]
	SumSelect, // acc = kept ? acc + q[i] : acc
	Append     // if (kept) p[count++] = q[i]
};
inline constexpr uint32_t NUM_COLUMN_LOOP_OPS = 5;

/// What Kind::LocalStruct does with its struct before it reads the result from it.
enum class LocalStructOp : uint8_t {
	Fields, // first ^ second for an integer or a bool, first - second for a float: both fields are read
	Copy,   // copies the struct and overwrites the original; the value is the field of the copy
	Escape  // passes the address to a native function, which exchanges the fields
};
inline constexpr uint32_t NUM_LOCAL_STRUCT_OPS = 3;

/// The access of a LoadAs or StoreAs: the type U, and which U of the element.
inline constexpr TypeId accessType(uint64_t imm) {
	return static_cast<TypeId>(imm & 0xFF);
}
inline constexpr int accessLane(uint64_t imm) {
	return static_cast<int>((imm >> 8) & 0xFF);
}
inline constexpr int typeSize(TypeId type) {
	switch (type) {
	case TypeId::I8:
	case TypeId::U8:
		return 1;
	case TypeId::I16:
	case TypeId::U16:
		return 2;
	case TypeId::I32:
	case TypeId::U32:
	case TypeId::F32:
		return 4;
	default:
		return 8;
	}
}

/// The fields of Node::imm of the nodes that work on variables and elements: the variable, a flag, and the operator of
/// a compound assignment or a binary operation.
inline constexpr uint64_t packOp(uint32_t var, bool flag, Kind op) {
	return uint64_t(var) | (uint64_t(flag) << 8) | (uint64_t(op) << 16);
}
inline constexpr int varOf(uint64_t imm) {
	return static_cast<int>(imm & 0xFF);
}
inline constexpr bool flagOf(uint64_t imm) {
	return ((imm >> 8) & 1) != 0;
}
inline constexpr Kind opOf(uint64_t imm) {
	return static_cast<Kind>((imm >> 16) & 0xFF);
}
/// The forms of a VarStep, MemStep or PtrVarStep, in bits 16 and 17.
inline constexpr bool stepIsPostfix(uint64_t imm) {
	return ((imm >> 16) & 1) != 0;
}
inline constexpr bool stepIsDecrement(uint64_t imm) {
	return ((imm >> 16) & 2) != 0;
}

struct Node {
	Kind kind;
	uint64_t imm = 0;
	int kid[3] = {-1, -1, -1};
};

struct Ast {
	std::vector<Node> nodes;
	int root = -1;
	/// Whether the program is drawn from the extended grammar (the kinds from Kind::Seq on, besides the others). It is
	/// chosen by the first byte of the input (Harness.hpp), so that every input for the original grammar keeps decoding
	/// to the program it always was.
	bool extended = false;
};

/// The first value of an input's first byte that selects the extended grammar.
inline constexpr uint8_t EXTENDED_GRAMMAR = 0x80;

/// The variables of a program of the extended grammar, see Kind::Seq.
inline constexpr int NUM_VARS = 3;
inline constexpr int NUM_PTR_VARS = 2;

inline bool usesVars(Kind k) {
	return k >= Kind::VarGet && k <= Kind::VarSwap;
}
inline bool usesPtrVars(Kind k) {
	return k >= Kind::PtrVar && k <= Kind::PtrVarCast;
}
/// Whether the program reads or writes variables. If so, it ends by storing them into the buffer (storeVariables in the
/// evaluators): mem[3] and mem[4] become *q0 and *q1, and mem[5] to mem[7] the values. The buffer is compared like the
/// result, so an assignment is checked whether or not the program reads the variable again.
inline bool usesVars(const Ast& ast) {
	return std::any_of(ast.nodes.begin(), ast.nodes.end(), [](const Node& n) { return usesVars(n.kind); });
}
inline bool usesPtrVars(const Ast& ast) {
	return std::any_of(ast.nodes.begin(), ast.nodes.end(), [](const Node& n) { return usesPtrVars(n.kind); });
}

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

/// The kinds that the extended grammar adds for a value of an integer type, a floating-point type and bool. Frequent
/// ones are listed twice: a program needs an assignment before anything can be wrong with a variable.
inline constexpr Kind EXT_INT_KINDS[] = {
    Kind::Seq,           Kind::Seq,         Kind::VarSet,       Kind::VarSet,     Kind::VarStep,
    Kind::VarAssign,     Kind::VarAssign,   Kind::VarAssignMem, Kind::VarMove,    Kind::VarSwap,
    Kind::MemStep,       Kind::MemAssign,   Kind::MemAssignMem, Kind::MemBinary,  Kind::SelectMixed,
    Kind::TruthNot,      Kind::TruthAnd,    Kind::TruthOr,      Kind::TruthIf,    Kind::PtrDiff,
    Kind::IndexedAssign, Kind::IndexedLoad, Kind::LoadAs,       Kind::LoadAs,     Kind::StoreAs,
    Kind::StoreAs,       Kind::MemMove,     Kind::MemFill,      Kind::MemCompare, Kind::CallIndirect,
    Kind::CallMayThrow,  Kind::Scoped,      Kind::LocalStruct,  Kind::LibUnary,   Kind::LibUnary,
    Kind::LibBinary,     Kind::Overflow,    Kind::ShiftRotate,  Kind::ColumnLoop, Kind::ColumnLoop};
inline constexpr Kind EXT_FLOAT_KINDS[] = {
    Kind::Seq,          Kind::Seq,          Kind::VarSet,       Kind::VarSet,       Kind::VarStep,    Kind::VarAssign,
    Kind::VarAssign,    Kind::VarAssignMem, Kind::VarMove,      Kind::VarSwap,      Kind::MemStep,    Kind::MemAssign,
    Kind::MemAssignMem, Kind::MemBinary,    Kind::SelectMixed,  Kind::TruthNot,     Kind::TruthAnd,   Kind::TruthOr,
    Kind::TruthIf,      Kind::PtrDiff,      Kind::LoadAs,       Kind::LoadAs,       Kind::StoreAs,    Kind::StoreAs,
    Kind::MemMove,      Kind::MemFill,      Kind::CallIndirect, Kind::CallMayThrow, Kind::Scoped,     Kind::LocalStruct,
    Kind::LibUnary,     Kind::LibUnary,     Kind::LibBinary,    Kind::LibTernary,   Kind::ColumnLoop, Kind::ColumnLoop};
inline constexpr Kind EXT_BOOL_KINDS[] = {
    Kind::Seq,          Kind::Seq,     Kind::VarSet,     Kind::VarSet,    Kind::VarAssign,    Kind::VarAssign,
    Kind::VarAssignMem, Kind::VarMove, Kind::VarSwap,    Kind::MemAssign, Kind::MemAssignMem, Kind::MemBinary,
    Kind::TruthIf,      Kind::While,   Kind::MemMove,    Kind::MemFill,   Kind::MemCompare,   Kind::CallIndirect,
    Kind::CallMayThrow, Kind::Scoped,  Kind::LocalStruct};

/// The operators of the compound assignments.
inline constexpr Kind INT_ASSIGN_OPS[] = {Kind::Add, Kind::Sub, Kind::Mul, Kind::Div, Kind::Mod,
                                          Kind::And, Kind::Or,  Kind::Xor, Kind::Shl, Kind::Shr};
inline constexpr Kind FLOAT_ASSIGN_OPS[] = {Kind::Add, Kind::Sub, Kind::Mul, Kind::Div};
inline constexpr Kind BOOL_ASSIGN_OPS[] = {Kind::And, Kind::Or, Kind::Xor};

/// What Kind::MemBinary has besides those: the operators whose result is a bool.
inline constexpr Kind TRUTH_OPS[] = {Kind::Eq, Kind::Ne, Kind::Lt, Kind::Le, Kind::Gt, Kind::Ge, Kind::LAnd, Kind::LOr};

/// The pointer-domain kinds of the extended grammar. A bool program has no offsets, so it uses the first ones only.
inline constexpr Kind EXT_PTR_KINDS[] = {Kind::PtrVarSet,  Kind::PtrVarMove,   Kind::PtrVarSwap,
                                         Kind::PtrVarStep, Kind::PtrVarMoveBy, Kind::PtrVarCast};
inline constexpr uint32_t EXT_PTR_KINDS_BOOL = 4;

/// The kids of the kinds of the extended grammar, in the order in which they are generated and evaluated: 'p' is a
/// pointer-domain node, 'v' a value.
inline const char* extendedKids(Kind k) {
	switch (k) {
	case Kind::VarSet:
	case Kind::VarAssign:
	case Kind::VarMove:
	case Kind::TruthNot:
	case Kind::PtrVarMoveBy:
	case Kind::PtrVarCast:
	case Kind::EnumCast:
	case Kind::CallMayThrow:
	case Kind::LibUnary:
	case Kind::ShiftRotate:
		return "v";
	case Kind::LocalStruct:
	case Kind::LibBinary:
	case Kind::Overflow:
	case Kind::Seq:
	case Kind::TruthAnd:
	case Kind::TruthOr:
		return "vv";
	case Kind::CallIndirect:
	case Kind::LibTernary:
	case Kind::SelectMixed:
	case Kind::TruthIf:
		return "vvv";
	case Kind::VarAssignMem:
	case Kind::MemStep:
	case Kind::PtrVarSet:
	case Kind::PtrVarMove:
	case Kind::LoadAs:
		return "p";
	case Kind::StoreAs:
	case Kind::MemFill:
	case Kind::MemAssign:
	case Kind::MemBinary:
	case Kind::IndexedLoad:
		return "pv";
	case Kind::MemAssignMem:
	case Kind::PtrDiff:
		return "pp";
	case Kind::IndexedAssign:
	case Kind::Scoped:
		return "pvv";
	case Kind::MemMove:
	case Kind::MemCompare:
	case Kind::ColumnLoop:
		return "ppv";
	default: // the leaves, VarStep, VarSwap, PtrVarSwap and PtrVarStep
		return "";
	}
}

inline bool isExtended(Kind k) {
	return k >= Kind::Seq;
}

template <typename T>
Kind pickAssignOp(ByteReader& reader) {
	if constexpr (std::is_same_v<T, bool>) {
		return BOOL_ASSIGN_OPS[reader.byte() % std::size(BOOL_ASSIGN_OPS)];
	} else if constexpr (std::is_floating_point_v<T>) {
		return FLOAT_ASSIGN_OPS[reader.byte() % std::size(FLOAT_ASSIGN_OPS)];
	} else {
		return INT_ASSIGN_OPS[reader.byte() % std::size(INT_ASSIGN_OPS)];
	}
}

/// The imm of a node of the extended grammar, from as many bytes as its kind has choices.
template <typename T>
uint64_t extendedImm(Kind k, ByteReader& reader) {
	switch (k) {
	case Kind::VarGet:
	case Kind::VarSet:
	case Kind::VarMove:
	case Kind::VarSwap: // with the next variable
		return reader.byte() % NUM_VARS;
	case Kind::PtrVarSet:
	case Kind::PtrVarMove:
		return reader.byte() % NUM_PTR_VARS;
	case Kind::PtrVarMoveBy:
	case Kind::PtrVarCast: {
		const uint8_t choice = reader.byte();
		return packOp(choice % NUM_PTR_VARS, (choice & 0x2) != 0, Kind::Const);
	}
	case Kind::VarStep: {
		const uint8_t var = reader.byte() % NUM_VARS;
		return uint64_t(var) | (uint64_t(reader.byte() % 4) << 16);
	}
	case Kind::PtrVarStep: {
		const uint8_t choice = reader.byte();
		return uint64_t(choice % NUM_PTR_VARS) | (uint64_t((choice >> 1) % 4) << 16);
	}
	case Kind::MemStep:
		return uint64_t(reader.byte() % 4) << 16;
	case Kind::VarAssign:
	case Kind::VarAssignMem: {
		const uint32_t var = reader.byte() % NUM_VARS;
		return packOp(var, false, pickAssignOp<T>(reader));
	}
	case Kind::MemAssign:
	case Kind::MemAssignMem:
	case Kind::IndexedAssign:
		return packOp(0, false, pickAssignOp<T>(reader));
	case Kind::MemBinary: {
		const uint8_t choice = reader.byte();
		const bool elementOnTheRight = (choice & 1) != 0;
		if ((choice & 2) == 0) {
			return packOp(0, elementOnTheRight, pickAssignOp<T>(reader));
		}
		return packOp(0, elementOnTheRight, TRUTH_OPS[(choice >> 2) % std::size(TRUTH_OPS)]);
	}
	case Kind::SelectMixed: {
		const uint8_t choice = reader.byte();
		return uint64_t(ALL_TYPES[(choice >> 1) % std::size(ALL_TYPES)]) | (uint64_t(choice & 1) << 8);
	}
	case Kind::LoadAs:
	case Kind::StoreAs: {
		TypeId fitting[std::size(ALL_TYPES)] = {};
		uint32_t count = 0;
		for (const TypeId type : ALL_TYPES) {
			if (typeSize(type) <= static_cast<int>(sizeof(T))) {
				fitting[count++] = type;
			}
		}
		const uint8_t choice = reader.byte();
		const TypeId type = fitting[choice % count];
		const int lanes = static_cast<int>(sizeof(T)) / typeSize(type);
		return uint64_t(type) | (uint64_t((choice / count) % static_cast<uint32_t>(lanes)) << 8);
	}
	case Kind::MemMove:
	case Kind::CallIndirect:
		return packOp(0, (reader.byte() & 1) != 0, Kind::Const);
	case Kind::MemFill: { // the byte; an element of type bool may only hold 0 or 1
		const uint8_t value = reader.byte();
		return std::is_same_v<T, bool> ? value & 1 : value;
	}
	case Kind::LocalStruct:
		return reader.byte() % NUM_LOCAL_STRUCT_OPS;
	case Kind::LibUnary:
		return static_cast<uint64_t>(pickLibUnary<T>(reader.byte()));
	case Kind::LibBinary:
		return static_cast<uint64_t>(pickLibBinary<T>(reader.byte()));
	case Kind::Overflow:
		return reader.byte() % NUM_OVERFLOW_OPS;
	case Kind::ShiftRotate:
		return 1 + reader.byte() % (sizeof(T) * 8 - 1);
	case Kind::ColumnLoop: {
		const uint32_t form = reader.byte() % NUM_COLUMN_LOOP_OPS;
		return packOp(form, false, pickAssignOp<T>(reader));
	}
	default:
		return 0;
	}
}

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
	if (ast.extended && (sel & 0x4) != 0) { // a pointer variable, or an operation on one
		Node node;
		node.kind = Kind::PtrVar;
		if (depth > 0 && budget > 1 && !reader.exhausted() && (sel & 0x1) != 0) {
			const uint32_t count = std::is_same_v<T, bool> ? EXT_PTR_KINDS_BOOL : std::size(EXT_PTR_KINDS);
			node.kind = EXT_PTR_KINDS[(sel >> 3) % count];
			--budget;
			node.imm = extendedImm<T>(node.kind, reader);
			// Besides a pointer that is assigned (it does not add a hop), the only kid is an offset.
			if (const char kid = extendedKids(node.kind)[0]; kid == 'p') {
				node.kid[0] =
				    generatePtrNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams, hopsRemaining);
			} else if (kid == 'v') {
				node.kid[0] = generateNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
			}
		} else {
			node.imm = (sel >> 3) % NUM_PTR_VARS;
		}
		const int idx = static_cast<int>(ast.nodes.size());
		ast.nodes.push_back(node);
		return idx;
	}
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
		} else if (ast.extended && (sel & 0x40) != 0) {
			node.kind = Kind::VarGet;
			node.imm = extendedImm<T>(node.kind, reader);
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
	} else if (ast.extended && (sel & 0x60) != 0) { // three of four
		if constexpr (std::is_floating_point_v<T>) {
			node.kind = EXT_FLOAT_KINDS[reader.byte() % std::size(EXT_FLOAT_KINDS)];
		} else if constexpr (std::is_same_v<T, bool>) {
			node.kind = EXT_BOOL_KINDS[reader.byte() % std::size(EXT_BOOL_KINDS)];
		} else {
			node.kind = EXT_INT_KINDS[reader.byte() % std::size(EXT_INT_KINDS)];
		}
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
	} else if (isExtended(node.kind)) {
		node.imm = extendedImm<T>(node.kind, reader);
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
	if (isExtended(node.kind)) {
		int slot = 0;
		for (const char* kid = extendedKids(node.kind); *kid != '\0'; ++kid) {
			kids[slot++] = *kid == 'p'
			                   ? generatePtrNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams)
			                   : generateNode<T>(ast, reader, depth - 1, budget, loopDepth, breakDepth, numParams);
		}
	} else if (node.kind == Kind::Loop) {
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
/// eventually compiles the AST into. @p extended draws the program from the extended grammar (Ast::extended).
template <typename T>
Ast generate(ByteReader& reader, uint32_t numParams, bool extended = false) {
	Ast ast;
	ast.extended = extended;
	ast.nodes.reserve(MAX_NODES + 1);
	int budget = MAX_NODES;
	ast.root = detail::generateNode<T>(ast, reader, MAX_DEPTH, budget, /*loopDepth=*/0, /*breakDepth=*/0, numParams);
	return ast;
}

namespace detail {

/// The enum domain has a generator of its own, because an enum has none of the arithmetic that generateNode<T> is
/// about. The original grammar (ENUM_KINDS) has == and != and loads and stores the first element of the buffer, which
/// is of the underlying type. The extended one adds what a val<enum> has besides: the order, select, a branch, casts to
/// every integer type and back, variables that are copied, moved and swapped, and a buffer of enums.
inline constexpr Kind ENUM_KINDS[] = {Kind::Eq, Kind::Ne, Kind::Load, Kind::Store};
inline constexpr Kind EXT_ENUM_KINDS[] = {Kind::Eq,       Kind::Ne,     Kind::Lt,      Kind::Le,      Kind::Gt,
                                          Kind::Ge,       Kind::Select, Kind::Select,  Kind::If,      Kind::If,
                                          Kind::Load,     Kind::Store,  Kind::Seq,     Kind::VarSet,  Kind::VarSet,
                                          Kind::EnumCast, Kind::Seq,    Kind::VarMove, Kind::VarSwap, Kind::MemBinary};

/// The kids of a node of the enum domain, as extendedKids: 'p' is the first element of the buffer.
inline const char* enumKids(Kind k) {
	switch (k) {
	case Kind::Load:
		return "p";
	case Kind::Store:
		return "pv";
	case Kind::Select:
	case Kind::If:
		return "vvv";
	default:
		return isExtended(k) ? extendedKids(k) : "vv";
	}
}

template <typename E>
int generateEnumNode(Ast& ast, ByteReader& reader, int depth, int& budget) {
	const uint8_t sel = reader.byte();
	const bool leaf = depth <= 0 || budget <= 1 || reader.exhausted() || (sel & 0x3) == 0;

	Node node;
	if (leaf) {
		if (ast.extended && (sel & 0x40) != 0) {
			node.kind = Kind::VarGet;
			node.imm = extendedImm<E>(node.kind, reader);
		} else if (sel & 0x4) {
			node.kind = Kind::Param;
			node.imm = reader.byte() % ENUM_NUM_PARAMS;
		} else {
			node.kind = Kind::Const;
			node.imm = packImm<E>(reader.consume<E>());
		}
		const int idx = static_cast<int>(ast.nodes.size());
		ast.nodes.push_back(node);
		return idx;
	}

	if (ast.extended) {
		node.kind = EXT_ENUM_KINDS[reader.byte() % std::size(EXT_ENUM_KINDS)];
	} else {
		node.kind = ENUM_KINDS[reader.byte() % std::size(ENUM_KINDS)];
	}
	--budget;
	if (node.kind == Kind::EnumCast) {
		node.imm = static_cast<uint64_t>(INT_TYPE_IDS[reader.byte() % std::size(INT_TYPE_IDS)]);
	} else if (node.kind == Kind::MemBinary) { // the comparisons of an element
		const uint8_t choice = reader.byte();
		node.imm = packOp(0, (choice & 1) != 0, static_cast<Kind>(static_cast<uint8_t>(Kind::Eq) + (choice >> 1) % 6));
	} else if (isExtended(node.kind)) {
		node.imm = extendedImm<E>(node.kind, reader);
	}
	int slot = 0;
	for (const char* kid = enumKids(node.kind); *kid != '\0'; ++kid) {
		node.kid[slot++] = *kid == 'p' ? pushPtrBase(ast) : generateEnumNode<E>(ast, reader, depth - 1, budget);
	}
	const int idx = static_cast<int>(ast.nodes.size());
	ast.nodes.push_back(node);
	return idx;
}

} // namespace detail

/// Build a random enum-domain AST (see detail::generateEnumNode), the counterpart of generate<T>.
template <typename E>
Ast generateEnumAst(ByteReader& reader, bool extended) {
	Ast ast;
	ast.extended = extended;
	ast.nodes.reserve(MAX_NODES + 1);
	int budget = MAX_NODES;
	ast.root = detail::generateEnumNode<E>(ast, reader, MAX_DEPTH, budget);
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
	case Kind::LAnd:
		return "&&";
	case Kind::LOr:
		return "||";
	default:
		return "?";
	}
}

/// @p operand with the ++ or -- of a VarStep, MemStep or PtrVarStep.
inline std::string stepped(uint64_t imm, const std::string& operand) {
	const std::string op = stepIsDecrement(imm) ? "--" : "++";
	return "(" + (stepIsPostfix(imm) ? operand + op : op + operand) + ")";
}

template <typename T>
void print(const Ast& ast, int idx, std::string& out);

/// The printer of the extended grammar.
template <typename T>
void printExtended(const Ast& ast, const Node& n, std::string& out) {
	const auto kid = [&](int i) {
		std::string text;
		print<T>(ast, n.kid[i], text);
		return text;
	};
	const auto element = [&](int i) {
		return "*(" + kid(i) + ")";
	};
	const std::string var = "v" + std::to_string(varOf(n.imm));
	const std::string ptr = "q" + std::to_string(varOf(n.imm));
	const std::string op = opSymbol(opOf(n.imm));
	switch (n.kind) {
	case Kind::Seq:
		out += "(" + kid(0) + ", " + kid(1) + ")";
		return;
	case Kind::VarGet:
		out += var;
		return;
	case Kind::VarSet:
		out += "(" + var + " = " + kid(0) + ")";
		return;
	case Kind::VarStep:
		out += stepped(n.imm, var);
		return;
	case Kind::VarAssign:
		out += "(" + var + " " + op + "= " + kid(0) + ")";
		return;
	case Kind::VarAssignMem:
		out += "(" + var + " " + op + "= " + element(0) + ")";
		return;
	case Kind::VarMove:
		out += "move(" + var + ", then " + var + " = " + kid(0) + ")";
		return;
	case Kind::VarSwap:
		out += "swap(" + var + ", v" + std::to_string((varOf(n.imm) + 1) % NUM_VARS) + ")";
		return;
	case Kind::MemStep:
		out += stepped(n.imm, "(" + element(0) + ")");
		return;
	case Kind::MemAssign:
		out += "(" + element(0) + " " + op + "= " + kid(1) + ")";
		return;
	case Kind::MemAssignMem:
		out += "(" + element(0) + " " + op + "= " + element(1) + ")";
		return;
	case Kind::MemBinary:
		out += flagOf(n.imm) ? "(" + kid(1) + " " + op + " " + element(0) + ")"
		                     : "(" + element(0) + " " + op + " " + kid(1) + ")";
		return;
	case Kind::SelectMixed: {
		const std::string other = std::string("(") + typeName(static_cast<TypeId>(n.imm & 0xFF)) + ")(" + kid(2) + ")";
		out += "sel(" + kid(0) + " != 0, " + (flagOf(n.imm) ? other + ", " + kid(1) : kid(1) + ", " + other) + ")";
		return;
	}
	case Kind::TruthNot:
		out += "(!" + kid(0) + ")";
		return;
	case Kind::TruthAnd:
	case Kind::TruthOr:
		out += "(" + kid(0) + (n.kind == Kind::TruthAnd ? " && " : " || ") + kid(1) + ")";
		return;
	case Kind::TruthIf:
		out += "if(" + kid(0) + ", " + kid(1) + ", " + kid(2) + ")";
		return;
	case Kind::PtrDiff:
		out += "(" + kid(0) + " - " + kid(1) + ")";
		return;
	case Kind::IndexedLoad:
		out += "mem[" + element(0) + " = idx(" + kid(1) + ")]";
		return;
	case Kind::IndexedAssign:
		out += "(mem[" + element(0) + " = idx(" + kid(1) + ")] " + op + "= " + kid(2) + ")";
		return;
	case Kind::PtrVar:
		out += ptr;
		return;
	case Kind::PtrVarSet:
		out += "(" + ptr + " = " + kid(0) + ")";
		return;
	case Kind::PtrVarMove:
		out += "move(" + ptr + ", then " + ptr + " = " + kid(0) + ")";
		return;
	case Kind::PtrVarSwap:
		out += "swap(q0, q1)";
		return;
	case Kind::PtrVarStep:
		out += stepped(n.imm, ptr);
		return;
	case Kind::PtrVarMoveBy:
		out += "(" + ptr + (flagOf(n.imm) ? " -= idx(" : " += idx(") + kid(0) + "))";
		return;
	case Kind::PtrVarCast:
		out += "((T*)(" + std::string(flagOf(n.imm) ? "(const T*)" : "(char*)") + ptr + " + idx(" + kid(0) + ")))";
		return;
	case Kind::EnumCast:
		out += std::string("(enum)(") + typeName(static_cast<TypeId>(n.imm)) + ")(" + kid(0) + ")";
		return;
	case Kind::LoadAs:
	case Kind::StoreAs: {
		const std::string type = typeName(accessType(n.imm));
		const std::string access = "((" + type + "*)(" + kid(0) + "))[" + std::to_string(accessLane(n.imm)) + "]";
		out += n.kind == Kind::LoadAs ? access : "(" + access + " = (" + type + ")(" + kid(1) + "))";
		return;
	}
	case Kind::MemMove:
		out += std::string(flagOf(n.imm) ? "memcpy" : "memmove") + "(" + kid(0) + ", " + kid(1) + ", len(" + kid(2) +
		       "))[0]";
		return;
	case Kind::MemFill:
		out += "memset(" + kid(0) + ", " + std::to_string(n.imm) + ", len(" + kid(1) + "))[0]";
		return;
	case Kind::MemCompare:
		out += "sign(memcmp(" + kid(0) + ", " + kid(1) + ", len(" + kid(2) + ")))";
		return;
	case Kind::CallIndirect:
		out += std::string("(") + kid(0) + " != 0 ? &mix : &min)" + (flagOf(n.imm) ? "/*may throw*/" : "") + "(" +
		       kid(1) + ", " + kid(2) + ")";
		return;
	case Kind::CallMayThrow:
		out += "mayThrow(" + kid(0) + ")";
		return;
	case Kind::Scoped:
		out += "{ on exit: " + element(0) + " = " + kid(1) + "; " + kid(2) + " }";
		return;
	case Kind::LocalStruct: {
		constexpr const char* names[] = {"fields", "copy", "escape"};
		out += std::string("struct:") + names[n.imm] + "{" + kid(0) + ", " + kid(1) + "}";
		return;
	}
	case Kind::LibUnary:
		out += std::string(libraryName(static_cast<LibUnary>(n.imm))) + "(" + kid(0) + ")";
		return;
	case Kind::LibBinary:
		out += std::string(libraryName(static_cast<LibBinary>(n.imm))) + "(" + kid(0) + ", " + kid(1) + ")";
		return;
	case Kind::ShiftRotate:
		out += "shift_rotl(" + kid(0) + ", " + std::to_string(n.imm) + ")";
		return;
	case Kind::ColumnLoop: {
		constexpr const char* names[] = {"update", "transform", "sum_if", "sum_select", "append"};
		out += std::string("column_") + names[varOf(n.imm)] + "[" + op + "](" + kid(0) + ", " + kid(1) + ", " + kid(2) +
		       ")";
		return;
	}
	case Kind::LibTernary:
		out += "fma(" + kid(0) + ", " + kid(1) + ", " + kid(2) + ")";
		return;
	case Kind::Overflow:
		out += std::string(libraryName(static_cast<OverflowOp>(n.imm))) + "(" + kid(0) + ", " + kid(1) + ")";
		return;
	default:
		return;
	}
}

template <typename T>
void print(const Ast& ast, int idx, std::string& out) {
	const Node& n = ast.nodes[idx];
	if (isExtended(n.kind)) {
		printExtended<T>(ast, n, out);
		return;
	}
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
