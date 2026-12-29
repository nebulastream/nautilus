#include "AssumptionPass.hpp"
#include "ValueFacts.hpp"
#include "assume_stubs.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include "nautilus/specialization/profile.hpp"
#include <bit>
#include <functional>
#include <map>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

namespace nautilus::specialization {

namespace sem = nir::semantics;
using nir::CastKind;
using nir::Inst;
using nir::NONE;
using nir::Op;
using nir::Ref;
using passes::Cfg;
using passes::MBlock;
using passes::MInst;
using passes::MutableFunction;

namespace {

/// `Guard` is the call in the cold path of a guard of specialized code (`profile.hpp`): it stays, but the branch in
/// front of it says something about the specialized path.
enum class AssumeKind : uint8_t { None, Condition, Aligned, Constant, Range, NonZero, SeparateStorage, Guard };

constexpr bool isAssumption(AssumeKind kind) {
	return kind != AssumeKind::None && kind != AssumeKind::Guard;
}

/// The function an external or intrinsic callee calls: the tracer records a call of a hint by its address. Null if it
/// is neither, or if the address of a portable module does not resolve, which the backend reports.
const void* functionOf(const nir::Module& m, const nir::CalleeRecord& callee, const engine::Options& options) {
	if (callee.kind == static_cast<uint8_t>(nir::CalleeKind::Intrinsic)) {
		const auto* info = nir::intrinsicOf(m, callee);
		return info == nullptr ? nullptr : info->fallback;
	}
	if (callee.kind != static_cast<uint8_t>(nir::CalleeKind::External)) {
		return nullptr;
	}
	const auto& pointer = m.pointers[callee.target];
	if (pointer.mode == static_cast<uint8_t>(nir::PointerMode::ProcessLocal)) {
		return reinterpret_cast<const void*>(pointer.address);
	}
	try {
		const auto host = compiler::nirbackend::hostEnvironmentFor(nullptr, options);
		return compiler::nirbackend::resolvePointer(m, callee.target, host);
	} catch (const RuntimeException&) {
		return nullptr;
	}
}

/// The kind of each callee of the module; empty if all are `None`.
std::vector<AssumeKind> assumeCallees(const nir::Module& m, const engine::Options& options) {
	static const std::pair<const void*, AssumeKind> stubs[] = {
	    {reinterpret_cast<const void*>(&nautlis_assume_stub), AssumeKind::Condition},
	    {reinterpret_cast<const void*>(&nautilus_assume_aligned_stub), AssumeKind::Aligned},
	    {reinterpret_cast<const void*>(&nautilus_assume_constant_stub), AssumeKind::Constant},
	    {reinterpret_cast<const void*>(&nautilus_assume_range_stub), AssumeKind::Range},
	    {reinterpret_cast<const void*>(&nautilus_assume_nonzero_stub), AssumeKind::NonZero},
	    {reinterpret_cast<const void*>(&nautilus_assume_separate_storage_stub), AssumeKind::SeparateStorage},
	    {reinterpret_cast<const void*>(&details::missedValue), AssumeKind::Guard},
	    {reinterpret_cast<const void*>(&details::missedRange), AssumeKind::Guard},
	    {reinterpret_cast<const void*>(&details::missedCondition), AssumeKind::Guard},
	};
	std::vector<AssumeKind> kinds;
	for (size_t c = 0; c < m.callees.size(); ++c) {
		const void* function = functionOf(m, m.callees[c], options);
		if (function == nullptr) {
			continue;
		}
		for (const auto& [stub, kind] : stubs) {
			if (function == stub) {
				kinds.resize(m.callees.size(), AssumeKind::None);
				kinds[c] = kind;
			}
		}
	}
	return kinds;
}

Op opOf(const MInst& mi) {
	return static_cast<Op>(mi.inst.op);
}
TypeId typeOf(const MInst& mi) {
	return static_cast<TypeId>(mi.inst.type);
}
bool isPure(const MInst& mi) {
	if (!nir::isCoreOp(mi.inst.op)) {
		const auto* info = ext::ExtensionRegistry::instance().op(mi.inst.op);
		return info != nullptr && (info->traits & ext::TraitPure) != 0;
	}
	const auto op = opOf(mi);
	if (op == Op::Div || op == Op::Rem) {
		return !nir::isChecked(mi.inst.flags);
	}
	return (nir::coreOpInfo(mi.inst.op)->flags & nir::OpPure) != 0;
}

/// Calls `f(targetUid, arguments, argumentCount)` for every edge of a terminator; `arguments` is a position in its list
/// and the count is the word before it.
template <class F>
void forEachEdge(const MInst& term, F&& f) {
	if (opOf(term) == Op::Br) {
		f(term.inst.a, size_t {1}, term.list[0]);
	} else if (opOf(term) == Op::CondBr) {
		const uint32_t trueArgs = term.list[1];
		f(term.inst.b, size_t {2}, trueArgs);
		f(nir::condBrList(term.list).falseBlock(), size_t {4} + trueArgs, nir::condBrList(term.list).falseArgc());
	}
}

/// The assumptions of one function, folded into it.
class FunctionFolder {
public:
	FunctionFolder(MutableFunction& fn, nir::Module& out, const std::vector<AssumeKind>& kinds,
	               AssumptionReport& report)
	    : fn_(fn), out_(out), kinds_(kinds), report_(report) {
	}

	/// What holds for a value from the entry of the function on: @p uid is an argument of the entry block.
	void assumeOnEntry(uint32_t uid, const Fact& fact) {
		onEntry_.emplace_back(uid, fact);
	}

	void run() {
		// A round folds what the facts decide. A folded branch removes edges, which can make a block argument a plain
		// value and a merge a straight line, so that facts reach further.
		constexpr int maxRounds = 4;
		for (int round = 0; round < maxRounds; ++round) {
			const bool branchesFolded = foldOnce();
			if (!branchesFolded) {
				break;
			}
			passes::removeUnreachableBlocks(fn_);
			foldBlockArguments();
			passes::mergeStraightLines(fn_);
			graphChanged_ = true;
		}
		if (graphChanged_) {
			passes::layoutBlocks(fn_);
		}
	}

private:
	// ---- values ----------------------------------------------------------------------------------------------------

	Ref resolve(Ref r) const {
		while (nir::isValueRef(r) && replacement_[r] != NONE) {
			r = replacement_[r];
		}
		return r;
	}
	const MInst* def(Ref r) const {
		return nir::isValueRef(r) ? defs_[r] : nullptr;
	}
	TypeId valueType(Ref r) const {
		if (nir::isConstRef(r)) {
			return static_cast<TypeId>(out_.consts.record(r).type);
		}
		const auto* d = def(r);
		return d == nullptr ? TypeId::Void : typeOf(*d);
	}
	std::optional<uint64_t> constantOf(Ref r) const {
		if (!nir::isConstRef(r) || !nir::isScalar(valueType(r))) {
			return std::nullopt;
		}
		return out_.consts.record(r).bits;
	}
	Ref constant(TypeId t, uint64_t bits) {
		return out_.consts.intern(t, nir::Provenance::Literal, sem::canon(bits, t));
	}

	/// What is known about @p ref here: the learned facts, and what follows from those of its operands. A value that
	/// was computed before the assumption profits from it this way.
	///
	/// The operands are followed `FACT_DEPTH` definitions deep. An answer of that depth is kept until something is
	/// learned or forgotten, and an operand that has one uses it: in code that only computes, every value is derived
	/// once and from all that is known of its operands, however far back that reaches.
	Fact factOf(Ref ref, int depth = FACT_DEPTH) const {
		ref = resolve(ref);
		const auto t = valueType(ref);
		if (const auto bits = constantOf(ref)) {
			return Fact::constant(*bits, t);
		}
		if (!nir::isValueRef(ref)) {
			return Fact::any(t);
		}
		if (derivedAt_[ref] == learned_) {
			return derived_[ref];
		}
		Fact f = known_[ref] ? facts_[ref] : Fact::any(t);
		if (const auto* d = def(ref); d != nullptr && depth > 0) {
			f = f.meet(derivedFact(*d, depth - 1), t);
		}
		if (depth == FACT_DEPTH) { // (a shallower answer may know less than the next question wants)
			derivedAt_[ref] = learned_;
			derived_[ref] = f;
		}
		return f;
	}
	Fact derivedFact(const MInst& mi, int depth) const {
		const auto t = typeOf(mi);
		switch (opOf(mi)) {
		case Op::Add:
		case Op::Sub:
		case Op::Mul:
		case Op::Div:
		case Op::Rem:
		case Op::BAnd:
		case Op::BOr:
		case Op::BXor:
		case Op::Shl:
		case Op::Shr: {
			if (!hasFacts(t)) {
				break;
			}
			const auto a = factOf(mi.inst.a, depth), b = factOf(mi.inst.b, depth);
			if (!a.empty && !b.empty) {
				return binaryFact(opOf(mi), mi.inst.flags, t, a, b);
			}
			break;
		}
		case Op::Cast: {
			const auto from = valueType(resolve(mi.inst.a));
			if (!hasFacts(t) || !hasFacts(from)) {
				break;
			}
			const auto a = factOf(mi.inst.a, depth);
			if (!a.empty) {
				return castFact(static_cast<CastKind>(mi.inst.flags & nir::CAST_KIND_MASK), from, t, a);
			}
			break;
		}
		case Op::Select: {
			if (!hasFacts(t)) {
				break;
			}
			const auto b = factOf(mi.inst.b, depth), c = factOf(mi.inst.c, depth);
			if (!b.empty && !c.empty) {
				return b.join(c);
			}
			break;
		}
		default:
			break;
		}
		return Fact::any(t);
	}

	std::optional<bool> knownBool(Ref ref, int depth = 4) const {
		ref = resolve(ref);
		if (const auto bits = constantOf(ref)) {
			return (*bits & 1) != 0;
		}
		if (!nir::isValueRef(ref)) {
			return std::nullopt;
		}
		if (known_[ref]) {
			if (const auto bits = facts_[ref].single(TypeId::Bool)) {
				return *bits != 0;
			}
		}
		const auto* d = def(ref);
		if (d == nullptr || depth == 0) {
			return std::nullopt;
		}
		switch (opOf(*d)) {
		case Op::Not:
			if (const auto a = knownBool(d->inst.a, depth - 1)) {
				return !*a;
			}
			return std::nullopt;
		case Op::And:
		case Op::Or: {
			const bool absorbing = opOf(*d) == Op::Or;
			const auto a = knownBool(d->inst.a, depth - 1), b = knownBool(d->inst.b, depth - 1);
			if (a == absorbing || b == absorbing) {
				return absorbing;
			}
			if (a && b) {
				return !absorbing;
			}
			return std::nullopt;
		}
		case Op::Cmp:
			return knownCompare(d->inst.flags, d->inst.a, d->inst.b);
		default:
			return std::nullopt;
		}
	}

	// ---- comparisons -----------------------------------------------------------------------------------------------

	/// A comparison in the form the facts are kept in: `x == y` or `x < y`, possibly negated. Ordered float predicates
	/// have no negation (NaN), so they keep `<=` as a third relation.
	struct Relation {
		enum Kind : uint8_t { Equal, LessSigned, LessUnsigned, LessEqualFloat } kind;
		Ref x, y;
		bool negated;
	};
	static Relation relationOf(uint8_t flags, Ref a, Ref b, TypeId t) {
		const auto less = nir::cmpIsUnsigned(flags) || t == TypeId::Ptr ? Relation::LessUnsigned : Relation::LessSigned;
		const bool isFloat = nir::isFloat(t);
		switch (nir::cmpPredicate(flags)) {
		case nir::CMP_EQ:
			return {Relation::Equal, std::min(a, b), std::max(a, b), false};
		case nir::CMP_NE:
			return {Relation::Equal, std::min(a, b), std::max(a, b), true};
		case nir::CMP_LT:
			return {less, a, b, false};
		case nir::CMP_LE:
			return isFloat ? Relation {Relation::LessEqualFloat, a, b, false} : Relation {less, b, a, true};
		case nir::CMP_GT:
			return {less, b, a, false};
		default:
			return isFloat ? Relation {Relation::LessEqualFloat, b, a, false} : Relation {less, a, b, true};
		}
	}

	std::optional<bool> knownCompare(uint8_t flags, Ref a, Ref b) const {
		a = resolve(a);
		b = resolve(b);
		const auto t = valueType(a);
		if (const auto x = constantOf(a), y = constantOf(b); x && y) {
			return sem::evalCompare(flags, *x, *y, t) != 0;
		}
		const auto r = relationOf(flags, a, b, t);
		if (const auto it = relations_.find({r.kind, r.x, r.y}); it != relations_.end()) {
			return it->second != r.negated;
		}
		if (!hasFacts(t)) {
			return std::nullopt;
		}
		if (a == b) {
			return (r.kind == Relation::Equal) != r.negated;
		}
		const auto x = factOf(r.x), y = factOf(r.y);
		if (x.empty || y.empty) {
			return std::nullopt;
		}
		std::optional<bool> holds;
		switch (r.kind) {
		case Relation::Equal: {
			const auto both = x.meet(y, t);
			const auto sx = x.single(t), sy = y.single(t);
			if (both.empty || (sx == uint64_t {0} && y.nonZero) || (sy == uint64_t {0} && x.nonZero)) {
				holds = false;
			} else if (sx && sy) {
				holds = *sx == *sy;
			}
			break;
		}
		case Relation::LessSigned:
			holds = x.smax < y.smin ? std::optional(true) : x.smin >= y.smax ? std::optional(false) : std::nullopt;
			break;
		case Relation::LessUnsigned:
			holds = x.umax < y.umin ? std::optional(true) : x.umin >= y.umax ? std::optional(false) : std::nullopt;
			break;
		default:
			break;
		}
		if (!holds) {
			return std::nullopt;
		}
		return *holds != r.negated;
	}

	// ---- learning --------------------------------------------------------------------------------------------------
	// Everything learned is undone when the walk leaves the blocks it holds in (`rollback`).

	void replaceHere(uint32_t value, Ref by) {
		undo_.push_back(Undo {Undo::Replacement, 0, value, replacement_[value], {}, {}});
		replacement_[value] = by;
		++learned_;
	}
	void learnRelation(Relation::Kind kind, Ref x, Ref y, bool holds) {
		const RelationKey key {kind, x, y};
		if (relations_.emplace(key, holds).second) {
			undo_.push_back(Undo {Undo::RelationLearned, 0, NONE, NONE, {}, key});
		}
	}

	void learnFact(Ref ref, const Fact& fact) {
		ref = resolve(ref);
		if (!nir::isValueRef(ref)) {
			return;
		}
		const auto t = valueType(ref);
		if (!hasFacts(t)) {
			return;
		}
		const auto merged = factOf(ref).meet(fact, t);
		if (merged.empty || (known_[ref] && facts_[ref] == merged)) {
			// an assumption that contradicts what is known: the code does not run, and is left as it is
			return;
		}
		undo_.push_back(Undo {Undo::FactLearned, known_[ref], ref, NONE, facts_[ref], {}});
		known_[ref] = 1;
		facts_[ref] = merged;
		++learned_;
		const auto single = merged.single(t);
		const auto* d = def(ref);
		if (single && t != TypeId::Ptr) { // `ptr` has no constants
			replaceHere(ref, constant(t, *single));
			if (t == TypeId::Bool && d != nullptr) {
				learnOperands(*d, *single != 0);
			}
		}
		// the operand of a cast has the same value, if its type can represent it
		if (d != nullptr && opOf(*d) == Op::Cast) {
			const auto from = valueType(resolve(d->inst.a));
			if (!hasFacts(from)) {
				return;
			}
			Fact operand = Fact::any(from);
			switch (static_cast<CastKind>(d->inst.flags & nir::CAST_KIND_MASK)) {
			case CastKind::Sext:
				if (from == TypeId::Bool) {
					return;
				}
				operand.smin = std::max(operand.smin, merged.smin);
				operand.smax = std::min(operand.smax, merged.smax);
				break;
			case CastKind::Zext:
			case CastKind::PtrToInt:
			case CastKind::IntToPtr:
				operand.umin = std::max(operand.umin, merged.umin);
				operand.umax = std::min(operand.umax, merged.umax);
				break;
			default:
				return;
			}
			operand.nonZero = merged.nonZero;
			if (from != TypeId::Bool) {
				operand.trailingZeros =
				    static_cast<uint8_t>(std::min<uint32_t>(merged.trailingZeros, sem::widthOf(from)));
			}
			operand = operand.normalized(from);
			if (!operand.empty) {
				learnFact(d->inst.a, operand);
			}
		}
	}

	void learnBool(Ref ref, bool value) {
		learnFact(ref, Fact::constant(value ? 1 : 0, TypeId::Bool));
	}

	/// @p mi computes a `bool` that is known to be @p value: what follows for its operands.
	void learnOperands(const MInst& mi, bool value) {
		switch (opOf(mi)) {
		case Op::Not:
			learnBool(mi.inst.a, !value);
			break;
		case Op::And:
		case Op::Or:
			if (value == (opOf(mi) == Op::And)) {
				learnBool(mi.inst.a, value);
				learnBool(mi.inst.b, value);
			}
			break;
		case Op::Cmp:
			learnCompare(mi.inst.flags, mi.inst.a, mi.inst.b, value);
			break;
		default:
			break;
		}
	}

	void learnCompare(uint8_t flags, Ref a, Ref b, bool value) {
		a = resolve(a);
		b = resolve(b);
		const auto t = valueType(a);
		const auto r = relationOf(flags, a, b, t);
		const bool holds = value != r.negated;
		learnRelation(r.kind, r.x, r.y, holds);
		if (nir::isFloat(t) || !hasFacts(t)) {
			return;
		}
		const auto x = factOf(r.x), y = factOf(r.y);
		if (x.empty || y.empty) {
			return;
		}
		if (r.kind == Relation::Equal) {
			if (holds) {
				learnFact(r.x, y);
				learnFact(r.y, x);
				return;
			}
			learnNotEqual(r.x, y.single(t), t);
			learnNotEqual(r.y, x.single(t), t);
			return;
		}
		if (holds) { // x < y
			learnRelation(r.kind, r.y, r.x, false);
			learnRelation(Relation::Equal, std::min(r.x, r.y), std::max(r.x, r.y), false);
		}
		Fact upper = Fact::any(t), lower = Fact::any(t); // of the smaller and the greater side
		const auto& small = holds ? x : y;
		const auto& great = holds ? y : x;
		if (r.kind == Relation::LessSigned) {
			if (holds && (great.smax == signedMin(t) || small.smin == signedMax(t))) {
				return;
			}
			upper.smax = great.smax - (holds ? 1 : 0);
			lower.smin = small.smin + (holds ? 1 : 0);
		} else {
			if (holds && (great.umax == 0 || small.umin == unsignedMax(t))) {
				return;
			}
			upper.umax = great.umax - (holds ? 1 : 0);
			lower.umin = small.umin + (holds ? 1 : 0);
		}
		learnFact(holds ? r.x : r.y, upper.normalized(t));
		learnFact(holds ? r.y : r.x, lower.normalized(t));
	}

	/// `ref != other`: an interval that ends in `other` shrinks by it.
	void learnNotEqual(Ref ref, std::optional<uint64_t> other, TypeId t) {
		if (!other || !nir::isValueRef(ref)) {
			return;
		}
		Fact f = factOf(ref);
		const auto s = asSigned(*other, t);
		if (f.umin == f.umax) {
			return;
		}
		f.umin += f.umin == *other;
		f.umax -= f.umax == *other;
		if (f.smin != f.smax) {
			f.smin += f.smin == s;
			f.smax -= f.smax == s;
		}
		f.nonZero = f.nonZero || *other == 0;
		learnFact(ref, f.normalized(t));
	}

	void learnAssumption(AssumeKind kind, const MInst& call) {
		const uint32_t* args = call.list.data() + 1;
		switch (kind) {
		case AssumeKind::Condition:
			learnBool(args[0], true);
			break;
		case AssumeKind::Constant:
			learnCompare(0, args[0], args[1], true);
			break;
		case AssumeKind::Range: {
			const auto lo = constantOf(resolve(args[1])), hi = constantOf(resolve(args[2]));
			if (lo && hi) {
				const auto from = static_cast<int64_t>(*lo), to = static_cast<int64_t>(*hi);
				if (from <= to) {
					learnFact(args[0], Fact::signedRange(from, to, TypeId::I64));
				}
			}
			break;
		}
		case AssumeKind::NonZero:
			learnNotEqual(resolve(args[0]), 0, TypeId::I64);
			break;
		case AssumeKind::Aligned: {
			const auto alignment = constantOf(resolve(args[1]));
			if (alignment && std::has_single_bit(*alignment)) {
				Fact f = Fact::any(TypeId::Ptr);
				f.trailingZeros = static_cast<uint8_t>(std::countr_zero(*alignment));
				learnFact(args[0], f.normalized(TypeId::Ptr));
			}
			break;
		}
		default: // separate storage: nothing here moves memory accesses
			break;
		}
	}

	// ---- folding ---------------------------------------------------------------------------------------------------

	/// The value that a pure instruction computes, if it is a constant or one of its operands.
	Ref simplified(const MInst& mi) {
		const auto op = opOf(mi);
		const auto t = typeOf(mi);
		const Ref a = mi.inst.a, b = mi.inst.b;
		const auto info = nir::coreOpInfo(mi.inst.op);
		if (info == nullptr || info->a != nir::OperandKind::Value || !nir::isScalar(t)) {
			return NONE;
		}
		if (op == Op::Select) {
			if (const auto condition = knownBool(a)) {
				return *condition ? b : mi.inst.c;
			}
			return b == mi.inst.c ? b : NONE;
		}
		if (t == TypeId::Bool) {
			if (const auto value = op == Op::Cmp ? knownCompare(mi.inst.flags, a, b) : knownFromOperands(mi)) {
				return constant(TypeId::Bool, *value ? 1 : 0);
			}
			if (op == Op::And || op == Op::Or) {
				// the other operand is not the absorbing constant, so a known one is neutral
				return knownBool(a) ? b : knownBool(b) ? a : NONE;
			}
			return NONE;
		}
		const auto ca = constantOf(a);
		if (op == Op::Cast) {
			if (ca && t != TypeId::Ptr) {
				if (const auto bits = sem::evalCast(mi.inst.flags & nir::CAST_KIND_MASK, *ca, valueType(a), t)) {
					return constant(t, *bits);
				}
			}
		} else if (info->b == nir::OperandKind::Unused) {
			if (ca) {
				if (const auto bits = sem::evalUnary(op, t, *ca)) {
					return constant(t, *bits);
				}
			}
			return NONE;
		} else if (const auto cb = constantOf(b); ca && cb) {
			if (const auto bits = sem::evalBinary(op, mi.inst.flags, t, *ca, *cb)) {
				return constant(t, *bits);
			}
			return NONE;
		}
		if (!hasFacts(t)) {
			return NONE;
		}
		if (t != TypeId::Ptr) {
			if (const auto bits = derivedFact(mi, 2).single(t)) {
				return constant(t, *bits);
			}
		}
		return op == Op::Cast ? NONE : neutralOperand(op, t, a, b);
	}
	std::optional<bool> knownFromOperands(const MInst& mi) const {
		switch (opOf(mi)) {
		case Op::Not:
			if (const auto a = knownBool(mi.inst.a)) {
				return !*a;
			}
			return std::nullopt;
		case Op::And:
		case Op::Or: {
			const bool absorbing = opOf(mi) == Op::Or;
			const auto a = knownBool(mi.inst.a), b = knownBool(mi.inst.b);
			if (a == absorbing || b == absorbing) {
				return absorbing;
			}
			if (a && b) {
				return !absorbing;
			}
			return std::nullopt;
		}
		default:
			return std::nullopt;
		}
	}
	/// The operand that `a op b` equals because the other one does not change it.
	Ref neutralOperand(Op op, TypeId t, Ref a, Ref b) const {
		const auto fa = factOf(a), fb = factOf(b);
		if (fa.empty || fb.empty) {
			return NONE;
		}
		const auto sa = fa.single(valueType(a)), sb = fb.single(valueType(b));
		switch (op) {
		case Op::Add:
		case Op::BOr:
		case Op::BXor:
			if (sa == uint64_t {0} && t != TypeId::Ptr) {
				return b;
			}
			return sb == uint64_t {0} ? a : NONE;
		case Op::Sub:
		case Op::Shl:
		case Op::Shr:
			return sb == uint64_t {0} ? a : NONE;
		case Op::Mul:
			return sa == uint64_t {1} ? b : sb == uint64_t {1} ? a : NONE;
		case Op::Div:
			return sb == uint64_t {1} ? a : NONE;
		case Op::Rem: // the dividend is already smaller
			return fa.smin >= 0 && fb.smin >= 0 && fa.umax < fb.umin ? a : NONE;
		case Op::BAnd: { // a mask that keeps every bit the value can have
			auto keeps = [](const Fact& value, std::optional<uint64_t> mask) {
				return mask && (~*mask & (value.umax == 0 ? 0 : ~0ull >> std::countl_zero(value.umax)) &
				                (value.trailingZeros >= 64 ? 0 : ~0ull << value.trailingZeros)) == 0;
			};
			return keeps(fa, sb) ? a : keeps(fb, sa) ? b : NONE;
		}
		default:
			return NONE;
		}
	}

	/// Drops the divisor check the facts make redundant, and turns a division whose operands are not negative into its
	/// unsigned form, by a power of two into a shift or a mask.
	void improveDivision(MInst& mi) {
		const auto t = typeOf(mi);
		if (!nir::isInteger(t)) {
			return;
		}
		const auto a = factOf(mi.inst.a), b = factOf(mi.inst.b);
		if (a.empty || b.empty) {
			return;
		}
		const bool isUnsigned = nir::hasUnsignedBit(mi.inst.flags);
		const bool overflows = !isUnsigned && a.smin == signedMin(t) && b.smin <= -1 && b.smax >= -1;
		if (!b.nonZero || overflows) {
			return;
		}
		if (nir::isChecked(mi.inst.flags)) {
			mi.inst.flags &= static_cast<uint8_t>(~2u);
			mi.inst.c = 0;
			++report_.uncheckedDivs;
		}
		if (!isUnsigned && b.smin == -1 && b.smax == -1) {
			// 13 §5.10: an unchecked division has no divisor -1, so it becomes 0 - a, the remainder a & 0
			const bool rem = opOf(mi) == Op::Rem;
			mi.inst.op = static_cast<uint16_t>(rem ? Op::BAnd : Op::Sub);
			mi.inst.flags = 0;
			mi.inst.b = rem ? constant(t, 0) : mi.inst.a;
			mi.inst.a = rem ? mi.inst.a : constant(t, 0);
			++report_.reducedDivs;
			return;
		}
		bool reduced = false;
		if (!isUnsigned && a.smin >= 0 && b.smin >= 0) {
			mi.inst.flags |= 1;
			reduced = true;
		}
		const auto divisor = b.single(t);
		if (nir::hasUnsignedBit(mi.inst.flags) && divisor && std::has_single_bit(*divisor)) {
			const bool rem = opOf(mi) == Op::Rem;
			mi.inst.op = static_cast<uint16_t>(rem ? Op::BAnd : Op::Shr);
			mi.inst.flags = rem ? 0 : 1;
			mi.inst.b = constant(t, rem ? *divisor - 1 : static_cast<uint64_t>(std::countr_zero(*divisor)));
			reduced = true;
		}
		report_.reducedDivs += reduced ? 1 : 0;
	}

	// ---- the walk --------------------------------------------------------------------------------------------------

	/// Visits the blocks in dominator-tree order with the facts that hold on entry of each. Returns whether a branch
	/// was folded.
	bool foldOnce() {
		const Cfg cfg(fn_);
		const auto n = cfg.size();
		defs_.assign(fn_.nextUid, nullptr);
		facts_.assign(fn_.nextUid, Fact {});
		known_.assign(fn_.nextUid, 0);
		replacement_.assign(fn_.nextUid, NONE);
		folded_.assign(fn_.nextUid, NONE);
		derived_.assign(fn_.nextUid, Fact {});
		derivedAt_.assign(fn_.nextUid, 0);
		++learned_;
		relations_.clear();
		for (const auto& block : fn_.blocks) {
			for (const auto& mi : block.insts) {
				defs_[mi.uid] = &mi;
			}
		}
		std::vector<std::vector<uint32_t>> children(n);
		for (size_t i = 1; i < cfg.rpo.size(); ++i) {
			children[cfg.idom(cfg.rpo[i])].push_back(cfg.rpo[i]);
		}
		bool branchFolded = false;
		struct Visit {
			uint32_t block;
			size_t nextChild;
			size_t undoMark;
		};
		std::vector<Visit> stack;
		auto enter = [&](uint32_t b) {
			const size_t mark = undo_.size();
			if (!learnEdge(cfg, b)) {
				rollback(mark);
				return; // the one edge into the block was folded away, and with it everything the block dominates
			}
			if (b == 0) {
				for (const auto& [uid, fact] : onEntry_) {
					learnFact(uid, fact);
				}
			}
			branchFolded = foldBlock(fn_.blocks[b]) || branchFolded;
			stack.push_back({b, 0, mark});
		};
		enter(0);
		while (!stack.empty()) {
			auto& top = stack.back();
			if (top.nextChild < children[top.block].size()) {
				enter(children[top.block][top.nextChild++]);
				continue;
			}
			rollback(top.undoMark);
			stack.pop_back();
		}
		passes::substitute(fn_, folded_); // the uses in landing pads, which the walk does not visit
		for (auto& block : fn_.blocks) {
			std::erase_if(block.insts, [&](const MInst& mi) { return folded_[mi.uid] != NONE; });
		}
		return branchFolded;
	}

	void rollback(size_t mark) {
		if (undo_.size() > mark) {
			++learned_;
		}
		while (undo_.size() > mark) {
			const auto& undo = undo_.back();
			switch (undo.kind) {
			case Undo::Replacement:
				replacement_[undo.ref] = undo.replacement;
				break;
			case Undo::RelationLearned:
				relations_.erase(undo.relation);
				break;
			case Undo::FactLearned:
				known_[undo.ref] = undo.known;
				facts_[undo.ref] = undo.fact;
				break;
			}
			undo_.pop_back();
		}
	}

	/// The condition of the branch that is the only way into @p b. Returns false if that branch no longer goes there.
	bool learnEdge(const Cfg& cfg, uint32_t b) {
		if (b == 0 || cfg.preds[b].size() != 1) {
			return true;
		}
		const auto& term = fn_.blocks[cfg.preds[b][0]].terminator();
		const uint32_t uid = fn_.blocks[b].uid;
		if (opOf(term) == Op::Br) {
			return term.inst.a == uid;
		}
		learnBool(term.inst.a, term.inst.b == uid);
		return true;
	}

	bool foldBlock(MBlock& block) {
		for (auto& mi : block.insts) {
			passes::forEachValue(mi, [&](Ref& r) { r = resolve(r); });
			const auto op = opOf(mi);
			if (op == Op::Call && isAssumption(kinds_[mi.inst.a])) {
				learnAssumption(kinds_[mi.inst.a], mi);
				continue;
			}
			if (op == Op::CondBr) {
				if (const auto taken = knownBool(mi.inst.a)) {
					foldBranch(mi, *taken);
					return true;
				}
				continue;
			}
			if (op == Op::Div || op == Op::Rem) {
				improveDivision(mi);
			}
			if (!nir::isCoreOp(mi.inst.op) || !isPure(mi)) {
				continue;
			}
			if (const Ref value = simplified(mi); value != NONE) {
				folded_[mi.uid] = value;
				// for good: the definition is what dominates every use. (No kept fact is of a value that uses this
				// one: those are defined behind it.)
				replacement_[mi.uid] = value;
				++report_.foldedValues;
			}
		}
		return false;
	}

	void foldBranch(MInst& term, bool taken) {
		uint32_t target = NONE;
		std::vector<uint32_t> list {0};
		bool isTrueEdge = true;
		forEachEdge(term, [&](uint32_t uid, size_t first, uint32_t count) {
			if (isTrueEdge == taken) {
				target = uid;
				list[0] = count;
				list.insert(list.end(), term.list.begin() + static_cast<ptrdiff_t>(first),
				            term.list.begin() + static_cast<ptrdiff_t>(first + count));
			}
			isTrueEdge = false;
		});
		term.inst = Inst {static_cast<uint16_t>(Op::Br), static_cast<uint8_t>(TypeId::Void), 0, target, 0, 0};
		term.list = std::move(list);
		++report_.foldedBranches;
	}

	// ---- the graph after a folded branch ---------------------------------------------------------------------------

	/// Removes the block arguments that every edge passes the same value for. An argument that goes can make another
	/// one the same on all edges, down a chain of merges or around a loop, so a sweep per link of such a chain would be
	/// quadratic. Instead every argument reads its values once: it stops at the first that differs from the ones before
	/// and goes on when one of the two, or the argument itself, has become another value.
	void foldBlockArguments() {
		const auto index = fn_.blockIndex();
		const size_t blocks = fn_.blocks.size();
		struct Slot {
			uint32_t block, argument; ///< the uid of the argument
			uint32_t next, end;       ///< of `passed`: the values before `next` are `one` or the argument itself
			Ref one = NONE;
			uint32_t waitsAt = NONE; ///< `next` when the slot was last put into the lists
			bool dropped = false;
		};
		std::vector<uint32_t> firstSlot(blocks + 1, 0);
		for (size_t s = 1; s < blocks; ++s) {
			firstSlot[s + 1] = fn_.blocks[s].isPad() ? 0 : fn_.blocks[s].argCount();
		}
		for (size_t s = 0; s < blocks; ++s) {
			firstSlot[s + 1] += firstSlot[s];
		}
		std::vector<Slot> slots(firstSlot[blocks]);
		for (size_t s = 0; s < blocks; ++s) {
			for (uint32_t i = firstSlot[s]; i < firstSlot[s + 1]; ++i) {
				slots[i].block = static_cast<uint32_t>(s);
				slots[i].argument = fn_.blocks[s].insts[i - firstSlot[s]].uid;
				slots[i].end = 0;
			}
		}
		if (slots.empty()) {
			return;
		}
		auto forEachPassed = [&](auto&& f) {
			for (const auto& block : fn_.blocks) {
				const auto& term = block.terminator();
				forEachEdge(term, [&](uint32_t uid, size_t first, uint32_t count) {
					const uint32_t s = index[uid];
					const uint32_t arguments = firstSlot[s + 1] - firstSlot[s];
					for (uint32_t j = 0; j < count && j < arguments; ++j) {
						f(slots[firstSlot[s] + j], term.list[first + j]);
					}
				});
			}
		};
		forEachPassed([](Slot& slot, Ref) { ++slot.end; });
		uint32_t total = 0;
		for (auto& slot : slots) {
			slot.next = total;
			total += std::exchange(slot.end, total);
		}
		std::vector<Ref> passed(total);
		forEachPassed([&](Slot& slot, Ref value) { passed[slot.end++] = value; });

		std::vector<Ref> subst(fn_.nextUid, NONE);
		auto final = [&](Ref r) {
			Ref last = r;
			while (nir::isValueRef(last) && subst[last] != NONE) {
				last = subst[last];
			}
			while (nir::isValueRef(r) && subst[r] != NONE) {
				r = std::exchange(subst[r], last);
			}
			return last;
		};
		// by the uid of a value that is not replaced: the slots that go on when it is
		std::vector<std::vector<uint32_t>> waiting(fn_.nextUid);
		std::vector<uint32_t> work(slots.size());
		for (uint32_t i = 0; i < slots.size(); ++i) {
			work[i] = static_cast<uint32_t>(slots.size()) - 1 - i;
		}
		bool changed = false;
		while (!work.empty()) {
			const uint32_t i = work.back();
			work.pop_back();
			auto& slot = slots[i];
			if (slot.dropped) {
				continue;
			}
			Ref one = slot.one == NONE ? NONE : final(slot.one);
			if (one == slot.argument) {
				one = NONE; // the values so far have become the argument itself
			}
			Ref other = NONE;
			for (; slot.next < slot.end; ++slot.next) {
				const Ref value = final(passed[slot.next]);
				if (value == slot.argument || value == one) {
					continue;
				}
				if (one != NONE) {
					other = value;
					break;
				}
				one = value;
			}
			slot.one = one;
			if (other != NONE) {
				if (slot.waitsAt != slot.next) {
					// (the lists follow their values, so a slot that did not move is still in them)
					slot.waitsAt = slot.next;
					for (const Ref r : {one, other, static_cast<Ref>(slot.argument)}) {
						if (nir::isValueRef(r)) {
							waiting[r].push_back(i);
						}
					}
				}
				continue;
			}
			if (one == NONE) {
				continue;
			}
			subst[slot.argument] = one;
			slot.dropped = true;
			changed = true;
			// Two values have become one: a slot that waits for both is in the shorter list, which is why only that
			// one is looked at, and why a slot is looked at a logarithmic number of times.
			auto& from = waiting[slot.argument];
			if (nir::isValueRef(one)) {
				auto& to = waiting[one];
				if (from.size() > to.size()) {
					std::swap(from, to);
				}
				work.insert(work.end(), from.begin(), from.end());
				to.insert(to.end(), from.begin(), from.end());
			} else {
				work.insert(work.end(), from.begin(), from.end());
			}
			std::vector<uint32_t>().swap(from);
		}
		if (!changed) {
			return;
		}
		std::vector<std::vector<char>> drop(blocks);
		for (size_t s = 0; s < blocks; ++s) {
			drop[s].resize(firstSlot[s + 1] - firstSlot[s]);
			for (uint32_t i = firstSlot[s]; i < firstSlot[s + 1]; ++i) {
				drop[s][i - firstSlot[s]] = slots[i].dropped;
			}
		}
		dropArguments(index, drop);
		passes::substitute(fn_, subst);
	}

	void dropArguments(const std::vector<uint32_t>& index, const std::vector<std::vector<char>>& drop) {
		for (size_t s = 0; s < fn_.blocks.size(); ++s) {
			auto& insts = fn_.blocks[s].insts;
			const auto& flags = drop[s];
			uint32_t kept = 0;
			for (size_t j = 0; j < flags.size(); ++j) {
				if (!flags[j]) {
					if (kept != j) {
						insts[kept] = std::move(insts[j]);
					}
					insts[kept].inst.a = kept;
					++kept;
				}
			}
			insts.erase(insts.begin() + kept, insts.begin() + static_cast<ptrdiff_t>(flags.size()));
		}
		std::vector<uint32_t> words;
		for (auto& block : fn_.blocks) {
			auto& term = block.terminator();
			if (opOf(term) != Op::Br && opOf(term) != Op::CondBr) {
				continue;
			}
			// the list again without the arguments that went; the words between the arguments of the edges stay
			const auto& old = term.list;
			words.clear();
			size_t copied = 0;
			forEachEdge(term, [&](uint32_t uid, size_t first, uint32_t count) {
				const auto& flags = drop[index[uid]];
				words.insert(words.end(), old.begin() + copied, old.begin() + first);
				const size_t countAt = words.size() - 1;
				for (size_t j = 0; j < count; ++j) {
					if (j >= flags.size() || !flags[j]) {
						words.push_back(old[first + j]);
					}
				}
				words[countAt] = static_cast<uint32_t>(words.size() - 1 - countAt);
				copied = first + count;
			});
			words.insert(words.end(), old.begin() + copied, old.end());
			term.list.assign(words.begin(), words.end());
		}
	}

	using RelationKey = std::tuple<Relation::Kind, Ref, Ref>;

	MutableFunction& fn_;
	nir::Module& out_;
	const std::vector<AssumeKind>& kinds_;
	AssumptionReport& report_;
	std::vector<std::pair<uint32_t, Fact>> onEntry_;
	std::vector<const MInst*> defs_;
	std::vector<Fact> facts_; ///< valid where `known_` is set
	std::vector<char> known_;
	std::vector<Ref> replacement_; ///< what a value is known to equal here
	std::vector<Ref> folded_;      ///< what replaces an instruction everywhere
	std::map<RelationKey, bool> relations_;
	/// What to put back when the walk leaves the block something was learned in. (A record and not a closure: one is
	/// made for every fact, and a closure of this size is an allocation.)
	struct Undo {
		enum Kind : uint8_t { Replacement, RelationLearned, FactLearned } kind;
		char known;
		uint32_t ref;
		Ref replacement;
		Fact fact;
		RelationKey relation;
	};
	std::vector<Undo> undo_;
	static constexpr int FACT_DEPTH = 3;
	mutable std::vector<Fact> derived_; ///< `factOf` at full depth, valid where `derivedAt_` is `learned_`
	mutable std::vector<uint64_t> derivedAt_;
	uint64_t learned_ = 0; ///< counts the changes of `facts_` and `replacement_`
	bool graphChanged_ = false;
};

/// Removes the assume calls, and the pure instructions nothing uses afterwards.
void strip(MutableFunction& fn, const std::vector<AssumeKind>& kinds, AssumptionReport& report) {
	std::vector<uint32_t> uses(fn.nextUid, 0);
	std::vector<const MInst*> defs(fn.nextUid, nullptr);
	std::vector<char> dead(fn.nextUid, 0);
	std::vector<uint32_t> work;
	for (const auto& block : fn.blocks) {
		for (const auto& mi : block.insts) {
			defs[mi.uid] = &mi;
			passes::forEachValue(mi, [&](const Ref& r) {
				if (nir::isValueRef(r)) {
					++uses[r];
				}
			});
		}
	}
	auto remove = [&](const MInst& mi) {
		dead[mi.uid] = 1;
		passes::forEachValue(mi, [&](const Ref& r) {
			if (nir::isValueRef(r) && --uses[r] == 0) {
				work.push_back(r);
			}
		});
	};
	for (const auto& block : fn.blocks) {
		for (const auto& mi : block.insts) {
			if (opOf(mi) == Op::Call && isAssumption(kinds[mi.inst.a])) {
				remove(mi);
				++report.assumptions;
			} else if (typeOf(mi) != TypeId::Void && uses[mi.uid] == 0) {
				work.push_back(mi.uid);
			}
		}
	}
	while (!work.empty()) {
		const uint32_t uid = work.back();
		work.pop_back();
		if (!dead[uid] && uses[uid] == 0 && isPure(*defs[uid])) {
			remove(*defs[uid]);
		}
	}
	for (auto& block : fn.blocks) {
		std::erase_if(block.insts, [&](const MInst& mi) { return dead[mi.uid] != 0; });
	}
}

} // namespace

std::optional<nir::Module> consumeAssumptions(const nir::Module& in, const engine::Options& options,
                                              AssumptionReport& report) {
	const auto kinds = assumeCallees(in, options);
	if (kinds.empty()) {
		return std::nullopt;
	}
	const bool fold = options.getOptionOrDefault("specialization.foldAssumptions", true);
	// a function beyond this size is only stripped: the walk is linear, but every fact costs a few lookups
	constexpr size_t maxInstructions = 200000;
	nir::Module out = passes::copyForRewrite(in);
	for (uint32_t f = 0; f < in.functions.size(); ++f) {
		auto fn = passes::decode(in, f);
		bool assumes = false;
		for (const auto& inst : in.functionInsts(f)) {
			assumes = assumes || (inst.op == static_cast<uint16_t>(Op::Call) && kinds[inst.a] != AssumeKind::None);
		}
		if (assumes) {
			if (fold && fn.instCount() <= maxInstructions) {
				FunctionFolder(fn, out, kinds, report).run();
			} else if (fold) {
				++report.foldingRejected;
			}
			strip(fn, kinds, report);
		}
		passes::encode(fn, out);
	}
	const bool changed =
	    report.assumptions + report.foldedValues + report.foldedBranches + report.uncheckedDivs + report.reducedDivs !=
	    0;
	return changed ? std::optional(std::move(out)) : std::nullopt;
}

passes::FoldReport foldParameterRanges(MutableFunction& root, nir::Module& out,
                                       std::span<const passes::ParameterConstraint> ranges) {
	passes::FoldReport folded;
	constexpr size_t maxInstructions = 200000; // as `consumeAssumptions`
	if (root.blocks.empty() || root.instCount() > maxInstructions) {
		return folded;
	}
	// (no callee is an assumption here: a module that has assume calls loses them in the pass, after this)
	const std::vector<AssumeKind> kinds(out.callees.size(), AssumeKind::None);
	AssumptionReport report;
	FunctionFolder folder(root, out, kinds, report);
	const auto& entry = root.blocks.front();
	bool any = false;
	for (const auto& range : ranges) {
		if (range.parameter >= entry.insts.size() || opOf(entry.insts[range.parameter]) != Op::BlockArg) {
			continue;
		}
		const auto& argument = entry.insts[range.parameter];
		if (!nir::isInteger(typeOf(argument))) {
			continue;
		}
		folder.assumeOnEntry(argument.uid, Fact::signedRange(range.low, range.high, typeOf(argument)));
		any = true;
	}
	if (!any) {
		return folded;
	}
	folder.run();
	strip(root, kinds, report); // what computed the folded conditions
	folded.values = report.foldedValues + report.uncheckedDivs + report.reducedDivs;
	folded.branches = report.foldedBranches;
	// Under a range a value that folds is a comparison or a check that the range decides, never data.
	folded.decisions = folded.values + folded.branches;
	return folded;
}

void registerAssumptionPass() {
	static bool registered = false; // static initializers run on one thread
	if (std::exchange(registered, true)) {
		return;
	}
	// the variants of a hot function may rely on the sign of an argument (20-function-tiering.md §5.4)
	passes::setRangeFolder(&foldParameterRanges);
	ext::PassInfo info;
	info.name = "specialization.assume";
	info.point = ext::PassPoint::BeforeLowering;
	// required: without it the calls of the empty stubs would reach the generated code of a latency-critical compile
	info.requirement = ext::PassRequirement::Required;
	info.run = [](const nir::Module& module, const ext::PassEnvironment& environment) -> std::optional<nir::Module> {
		// LLVM does more with an assumption than this pass; the intrinsic handlers of MLIR hand it over
		if (environment.backend == "mlir") {
			return std::nullopt;
		}
		AssumptionReport report;
		auto result = consumeAssumptions(module, environment.options, report);
		if (result && environment.statistics != nullptr) {
			auto& statistics = *environment.statistics;
			statistics.set("specialization.assumptions", static_cast<int64_t>(report.assumptions));
			statistics.set("specialization.foldedValues", static_cast<int64_t>(report.foldedValues));
			statistics.set("specialization.foldedBranches", static_cast<int64_t>(report.foldedBranches));
			statistics.set("specialization.uncheckedDivisions", static_cast<int64_t>(report.uncheckedDivs));
			statistics.set("specialization.reducedDivisions", static_cast<int64_t>(report.reducedDivs));
		}
		return result;
	};
	ext::ExtensionRegistry::instance().registerPass(std::move(info));
}

} // namespace nautilus::specialization
