#include "IfConversion.hpp"
#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <algorithm>
#include <span>
#include <utility>
#include <vector>

namespace nautilus::wasm::detail {
namespace {

using nir::CastKind;
using nir::NONE;
using nir::Ref;
using nir::TypeId;
using N = nir::Op;
using passes::MBlock;
using passes::MInst;
using passes::MutableFunction;

/// What both sides of an `if` may cost together, in simple operations, and how many values it may choose.
constexpr uint32_t MAX_COST = 6, MAX_SELECTS = 3;
constexpr uint32_t REFUSED = MAX_COST + 1;

/// The cost of computing an instruction although its result may not be needed, `REFUSED` if it must not be.
uint32_t costOf(const nir::Inst& inst, const SpareMemory& memory) {
	switch (static_cast<N>(inst.op)) {
	case N::PtrConst:
	case N::DataAddr:
	case N::BindAddr:
	case N::FuncAddr:
	case N::Alloca:
		return 0;
	case N::Add:
	case N::Sub:
	case N::Mul:
	case N::FNeg:
	case N::And:
	case N::Or:
	case N::Not:
	case N::BAnd:
	case N::BOr:
	case N::BXor:
	case N::BNot:
	case N::Shl:
	case N::Shr:
	case N::Cmp:
	case N::Select:
		return 1;
	case N::Cast: {
		// (the conversion of a float to an integer checks its bounds)
		const auto kind = nir::castKind(inst.flags);
		return kind == CastKind::FpToSi || kind == CastKind::FpToUi ? REFUSED : 1;
	}
	case N::Load:
		return memory.readableNull ? 2 : REFUSED; // with the choice of its address
	case N::Store:
		return memory.scratch != nullptr ? 2 : REFUSED;
	default:
		return REFUSED;
	}
}

/// A branch that is known to go one way almost always is predicted.
bool isPredicted(uint32_t probability) {
	return probability != NONE && (probability < (1u << 28) || probability > ~(1u << 28));
}

/// Whether function `f` may have something to convert, without decoding it: a branch to a block that could be a side.
bool hasCandidate(const nir::Module& m, uint32_t f, const SpareMemory& memory) {
	const auto insts = m.functionInsts(f);
	const auto blocks = m.functionBlocks(f);
	const auto maybeSide = [&](uint32_t b) {
		const auto& block = blocks[b];
		if (block.argCount != 0 || static_cast<N>(insts[block.first + block.count - 1].op) != N::Br) {
			return false;
		}
		uint32_t cost = 0;
		for (uint32_t i = block.first; i + 1 < block.first + block.count && cost <= MAX_COST; ++i) {
			cost += costOf(insts[i], memory);
		}
		return cost <= MAX_COST;
	};
	return std::any_of(blocks.begin(), blocks.end(), [&](const auto& block) {
		const auto& last = insts[block.first + block.count - 1];
		if (static_cast<N>(last.op) != N::CondBr) {
			return false;
		}
		const auto list = nir::condBrList(m.extra.data() + last.c);
		return !isPredicted(list.probability()) &&
		       (last.b == list.falseBlock() || maybeSide(last.b) || maybeSide(list.falseBlock()));
	});
}

class IfConverter {
public:
	IfConverter(MutableFunction& fn, nir::Module& out, const SpareMemory& memory)
	    : fn_(fn), out_(out), memory_(memory), index_(fn.blockIndex()), entries_(fn.blocks.size(), 0),
	      types_(fn.nextUid, TypeId::Void), replacement_(fn.nextUid, NONE), dead_(fn.blocks.size(), 0) {
		for (const auto& block : fn_.blocks) {
			for (const auto& mi : block.insts) {
				types_[mi.uid] = static_cast<TypeId>(mi.inst.type);
				passes::forEachBlock(mi, [&](const uint32_t& uid) { ++entries_[index_[uid]]; });
			}
		}
	}

	bool run() {
		bool changed = false;
		// from the last block to the first: an `if` in a side of another one, or behind it, comes before that one
		for (uint32_t b = static_cast<uint32_t>(fn_.blocks.size()); b-- > 0;) {
			changed |= !dead_[b] && convert(b);
		}
		if (changed) {
			passes::substitute(fn_, replacement_);
			std::vector<MBlock> kept;
			kept.reserve(fn_.blocks.size());
			for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
				if (!dead_[b]) {
					kept.push_back(std::move(fn_.blocks[b]));
				}
			}
			fn_.blocks = std::move(kept);
			passes::mergeStraightLines(fn_);
		}
		return changed;
	}

private:
	/// One side of an `if`: the blocks that only it enters, which follow each other, the block where it joins the other
	/// side, and what it passes there.
	struct Side {
		std::vector<uint32_t> blocks;
		uint32_t join = NONE;
		std::span<const uint32_t> args;
	};

	MutableFunction& fn_;
	nir::Module& out_;
	const SpareMemory& memory_;
	std::vector<uint32_t> index_;    ///< of a block, by its uid
	std::vector<uint32_t> entries_;  ///< the edges into a block, by its index
	std::vector<TypeId> types_;      ///< by uid
	std::vector<Ref> replacement_;   ///< the values that the parameters of blocks with one edge left are, by uid
	std::vector<uint8_t> dead_;      ///< blocks that were moved into the branch that entered them
	std::vector<MInst> code_;        ///< what goes in front of the terminator

	Ref resolved(Ref ref) const {
		while (nir::isValueRef(ref) && replacement_[ref] != NONE) {
			ref = replacement_[ref];
		}
		return ref;
	}
	TypeId typeOf(Ref ref) const {
		return nir::isConstRef(ref) ? static_cast<TypeId>(out_.consts.record(ref).type) : types_[ref];
	}

	Side sideOf(uint32_t from, uint32_t target, std::span<const uint32_t> args, uint32_t& budget) const {
		Side side {{}, index_[target], args};
		while (true) {
			const auto& block = fn_.blocks[side.join];
			if (side.join == from || entries_[side.join] != 1 || block.isPad() || block.argCount() != 0 ||
			    static_cast<N>(block.terminator().inst.op) != N::Br) {
				return side;
			}
			uint32_t cost = 0;
			for (size_t i = 0; i + 1 < block.insts.size() && cost <= budget; ++i) {
				cost += costOf(block.insts[i].inst, memory_);
			}
			if (cost > budget) {
				return side;
			}
			budget -= cost;
			side.blocks.push_back(side.join);
			const auto& last = block.terminator();
			side.args = {last.list.data() + 1, last.list[0]};
			side.join = index_[last.inst.a];
		}
	}

	/// The operation of a side that gives `value`, if nothing else uses it.
	MInst* onlyDefinition(const Side& side, Ref value) {
		if (!nir::isValueRef(value)) {
			return nullptr;
		}
		MInst* definition = nullptr;
		uint32_t uses = 0;
		for (const uint32_t b : side.blocks) {
			for (auto& mi : fn_.blocks[b].insts) {
				if (mi.uid == value) {
					definition = &mi;
				}
				passes::forEachValue(std::as_const(mi), [&](const Ref& ref) { uses += resolved(ref) == value; });
			}
		}
		// (the arguments are those of the last `br` of the side, which the loop has seen)
		return uses == 1 ? definition : nullptr;
	}

	/// `if (c) s = s op x`: the operand x that is as good as no operation if it is the constant `neutral`.
	struct Update {
		MInst* operation = nullptr;
		Ref x = NONE;
		uint64_t neutral = 0;
	};
	/// Whether a side gives an update of `old`, which the other side passes on.
	Update updateOf(const Side& side, Ref value, Ref old) {
		MInst* mi = onlyDefinition(side, value);
		if (mi == nullptr) {
			return {};
		}
		const auto type = static_cast<TypeId>(mi->inst.type);
		const Ref a = resolved(mi->inst.a), b = resolved(mi->inst.b);
		const bool isDouble = type == TypeId::F64;
		switch (static_cast<N>(mi->inst.op)) {
		case N::Add:
			// x + -0.0 is x for every x, x + 0.0 is not for -0.0
			if (a == old || (b == old && type != TypeId::Ptr)) {
				const uint64_t minusZero = isDouble ? uint64_t {1} << 63 : uint64_t {1} << 31;
				return {mi, a == old ? b : a, nir::isFloat(type) ? minusZero : 0};
			}
			return {};
		case N::BOr:
		case N::BXor:
			if (a == old || b == old) {
				return {mi, a == old ? b : a, 0};
			}
			return {};
		case N::Sub:
		case N::Shl:
		case N::Shr:
			if (a == old) {
				return {mi, b, 0};
			}
			return {};
		default:
			return {};
		}
	}

	Ref add(MInst mi, TypeId type) {
		mi.inst.type = static_cast<uint8_t>(type);
		mi.uid = fn_.freshUid();
		types_.push_back(type);
		replacement_.push_back(NONE);
		code_.push_back(std::move(mi));
		return code_.back().uid;
	}
	Ref add(const MInst& origin, N op, TypeId type, Ref a, Ref b = 0, Ref c = 0, uint8_t flags = 0) {
		MInst mi;
		mi.inst.op = static_cast<uint16_t>(op);
		mi.inst.flags = flags;
		mi.inst.a = a;
		mi.inst.b = b;
		mi.inst.c = c;
		mi.location = origin.location;
		mi.region = origin.region;
		return add(std::move(mi), type);
	}
	Ref constant(TypeId type, uint64_t bits) {
		return out_.consts.intern(type, nir::Provenance::AuditedInvariant, bits);
	}
	/// The entry of the scratch cell among the pointers of the module.
	uint32_t scratch() {
		if (out_.module.processToken == 0) {
			out_.module.processToken = nir::currentProcessToken();
		}
		return out_.internPointer({static_cast<uint8_t>(nir::PointerKind::TracedAddress),
		                           static_cast<uint8_t>(nir::PointerMode::ProcessLocal),
		                           static_cast<uint8_t>(nir::Provenance::RawProcessValue), 0, 0,
		                           reinterpret_cast<uintptr_t>(memory_.scratch), 0});
	}
	/// `condition == whenTrue ? value : other`
	Ref choose(const MInst& branch, bool whenTrue, Ref value, Ref other) {
		return add(branch, N::Select, typeOf(value), branch.inst.a, whenTrue ? value : other, whenTrue ? other : value);
	}
	/// The operand of an update, or its neutral element if the condition says that there is none.
	Ref chooseOperand(const MInst& branch, bool whenTrue, const Update& update) {
		const TypeId type = typeOf(update.x);
		if (nir::isFloat(type)) {
			const TypeId bits = type == TypeId::F64 ? TypeId::I64 : TypeId::I32;
			const auto bitcast = static_cast<uint8_t>(CastKind::Bitcast);
			const Ref x = add(branch, N::Cast, bits, update.x, 0, 0, bitcast);
			const Ref chosen = choose(branch, whenTrue, x, constant(bits, update.neutral));
			return add(branch, N::Cast, type, chosen, 0, 0, bitcast);
		}
		if (whenTrue && nir::isInteger(type) && nir::isConstRef(update.x) && out_.consts.record(update.x).bits == 1) {
			return add(branch, N::Cast, type, branch.inst.a, 0, 0, static_cast<uint8_t>(CastKind::Zext));
		}
		return choose(branch, whenTrue, update.x, constant(type, update.neutral));
	}

	bool convert(uint32_t b) {
		const MInst branch = fn_.blocks[b].terminator();
		if (static_cast<N>(branch.inst.op) != N::CondBr || nir::isConstRef(branch.inst.a)) {
			return false;
		}
		const auto list = nir::condBrList(branch.list);
		if (isPredicted(list.probability())) {
			return false;
		}
		uint32_t budget = MAX_COST;
		const Side yes = sideOf(b, branch.inst.b, list.trueArgs(), budget);
		const Side no = sideOf(b, list.falseBlock(), list.falseArgs(), budget);
		if (yes.join != no.join) {
			return false;
		}

		// what the join gets: the same value from both sides, an update of one that the other passes on, or a choice
		struct Argument {
			Ref onTrue, onFalse;
			bool updatedOnTrue = false;
			Update update;
		};
		std::vector<Argument> arguments;
		uint32_t selects = 0;
		for (size_t i = 0; i < yes.args.size(); ++i) {
			Argument argument {resolved(yes.args[i]), resolved(no.args[i]), false, {}};
			if (argument.onTrue != argument.onFalse) {
				const TypeId type = typeOf(argument.onTrue);
				argument.update = updateOf(yes, argument.onTrue, argument.onFalse);
				argument.updatedOnTrue = argument.update.operation != nullptr;
				if (!argument.updatedOnTrue) {
					argument.update = updateOf(no, argument.onFalse, argument.onTrue);
				}
				if (++selects > MAX_SELECTS || nir::isExtension(type) ||
				    (nir::isFloat(type) && argument.update.operation == nullptr)) {
					return false;
				}
			}
			arguments.push_back(argument);
		}

		code_.clear();
		for (const Side* side : {&yes, &no}) {
			for (const uint32_t s : side->blocks) {
				auto& insts = fn_.blocks[s].insts;
				for (size_t i = 0; i + 1 < insts.size(); ++i) {
					const auto isUpdate = [&](const Argument& arg) { return arg.update.operation == &insts[i]; };
					if (std::any_of(arguments.begin(), arguments.end(), isUpdate)) {
						continue; // written with the chosen operand below
					}
					MInst mi = insts[i];
					if (const auto op = static_cast<N>(mi.inst.op); op == N::Load || op == N::Store) {
						const Ref spare = add(branch, N::PtrConst, TypeId::Ptr, op == N::Load ? NONE : scratch());
						mi.inst.a = choose(branch, side == &yes, mi.inst.a, spare);
					}
					code_.push_back(std::move(mi));
				}
			}
		}
		passes::WordList args {static_cast<uint32_t>(arguments.size())};
		for (const auto& argument : arguments) {
			if (argument.onTrue == argument.onFalse) {
				args.push_back(argument.onTrue);
			} else if (const auto& update = argument.update; update.operation != nullptr) {
				MInst mi = *update.operation;
				const Ref old = argument.updatedOnTrue ? argument.onFalse : argument.onTrue;
				mi.inst.a = old;
				mi.inst.b = chooseOperand(branch, argument.updatedOnTrue, update);
				args.push_back(add(std::move(mi), static_cast<TypeId>(update.operation->inst.type)));
			} else {
				args.push_back(choose(branch, true, argument.onTrue, argument.onFalse));
			}
		}

		for (const Side* side : {&yes, &no}) {
			for (const uint32_t s : side->blocks) {
				dead_[s] = 1;
			}
		}
		const uint32_t join = yes.join;
		if (--entries_[join] == 1 && join != 0 && !fn_.blocks[join].isPad() && join != b) {
			// this is the only edge left: the parameters are what it passes
			auto& insts = fn_.blocks[join].insts;
			const uint16_t count = fn_.blocks[join].argCount();
			for (uint16_t i = 0; i < count; ++i) {
				replacement_[insts[i].uid] = args[1 + i];
			}
			insts.erase(insts.begin(), insts.begin() + count);
			args = {0};
		}
		auto& insts = fn_.blocks[b].insts;
		insts.pop_back();
		insts.insert(insts.end(), std::make_move_iterator(code_.begin()), std::make_move_iterator(code_.end()));
		MInst jump;
		jump.inst.op = static_cast<uint16_t>(N::Br);
		jump.inst.type = static_cast<uint8_t>(TypeId::Void);
		jump.inst.a = fn_.blocks[join].uid;
		jump.list = std::move(args);
		jump.uid = branch.uid;
		jump.location = branch.location;
		jump.region = branch.region;
		insts.push_back(std::move(jump));
		return true;
	}
};

} // namespace

std::optional<nir::Module> convertIfs(const nir::Module& module, const SpareMemory& memory) {
	const auto count = static_cast<uint32_t>(module.functions.size());
	std::vector<uint8_t> candidates(count, 0);
	for (uint32_t f = 0; f < count; ++f) {
		candidates[f] = module.functions[f].level == static_cast<uint8_t>(nir::Level::SSA) &&
		                hasCandidate(module, f, memory);
	}
	if (std::find(candidates.begin(), candidates.end(), 1) == candidates.end()) {
		return std::nullopt;
	}
	auto out = passes::copyForRewrite(module);
	bool changed = false;
	for (uint32_t f = 0; f < count; ++f) {
		if (!candidates[f]) {
			passes::copyFunction(module, f, out);
			continue;
		}
		auto fn = passes::decode(module, f);
		if (IfConverter(fn, out, memory).run()) {
			changed = true;
			passes::encode(fn, out);
		} else {
			passes::copyFunction(module, f, out);
		}
	}
	return changed ? std::optional(std::move(out)) : std::nullopt;
}

} // namespace nautilus::wasm::detail
