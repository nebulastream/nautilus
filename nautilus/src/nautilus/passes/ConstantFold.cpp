#include "nautilus/passes/ConstantFold.hpp"
#include "nautilus/nir/Semantics.hpp"
#include "nautilus/passes/Cfg.hpp"
#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>
#include <vector>

namespace nautilus::passes {

namespace {

using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;
namespace sem = nir::semantics;

Op opOf(const MInst& mi) {
	return static_cast<Op>(mi.inst.op);
}

bool isIntegral(TypeId type) {
	return type == TypeId::Bool || nir::isInteger(type);
}

/// Calls `f(targetUid, first, count)` for every edge of a terminator: its arguments are the `count` words of the list
/// from `first`, and the count is the word before them.
template <class F>
void forEachEdge(const MInst& term, F&& f) {
	if (opOf(term) == Op::Br) {
		f(term.inst.a, size_t {1}, term.list[0]);
	} else if (opOf(term) == Op::CondBr) {
		const uint32_t trueArgs = term.list[1];
		f(term.inst.b, size_t {2}, trueArgs);
		f(term.list[2 + trueArgs], size_t {4} + trueArgs, term.list[3 + trueArgs]);
	}
}

class Folder {
public:
	Folder(MutableFunction& fn, nir::Module& out) : fn_(fn), out_(out), types_(fn.nextUid, TypeId::Void) {
		for (const auto& block : fn_.blocks) {
			for (const auto& mi : block.insts) {
				types_[mi.uid] = static_cast<TypeId>(mi.inst.type);
			}
		}
	}

	FoldReport run() {
		// A folded branch takes edges away, which can leave a block argument with a single value; if that is a
		// constant, the next round folds what it decides.
		constexpr int maxRounds = 8;
		for (int round = 0; round < maxRounds; ++round) {
			if (!foldInstructions()) {
				break;
			}
			removeUnreachableBlocks();
			foldBlockArguments();
		}
		if (report_.branches != 0) {
			mergeStraightLines();
		}
		if (report_.changed()) {
			removeDeadValues();
		}
		if (report_.branches != 0) {
			// a block that left a loop (an early return that is now taken for sure) must not stay between its blocks
			layoutBlocks(fn_);
		}
		return report_;
	}

private:
	TypeId typeOf(Ref ref) const {
		if (nir::isConstRef(ref)) {
			return static_cast<TypeId>(out_.consts.record(ref).type);
		}
		return nir::isValueRef(ref) ? types_[ref] : TypeId::Void;
	}

	/// The bits of an integer or bool constant.
	std::optional<uint64_t> constantOf(Ref ref) const {
		if (!nir::isConstRef(ref) || !isIntegral(typeOf(ref))) {
			return std::nullopt;
		}
		return out_.consts.record(ref).bits;
	}

	nir::Provenance provenanceOf(Ref ref) const {
		return static_cast<nir::Provenance>(out_.consts.record(ref).provenance);
	}

	/// The value that an instruction computes, if its operands decide it: a constant or one of the operands.
	Ref simplified(const MInst& mi) {
		if (!nir::isCoreOp(mi.inst.op)) {
			return NONE;
		}
		const auto op = opOf(mi);
		const auto type = static_cast<TypeId>(mi.inst.type);
		const Ref a = mi.inst.a, b = mi.inst.b;
		if (op == Op::Select) {
			if (const auto condition = constantOf(a)) {
				++report_.decisions;
				return (*condition & 1) != 0 ? b : mi.inst.c;
			}
			return NONE;
		}
		if (op == Op::And || op == Op::Or) {
			// one constant operand is enough: it is the result, or leaves the other operand
			const auto x = constantOf(a), y = constantOf(b);
			if (x.has_value() != y.has_value()) {
				const bool absorbs = ((x ? *x : *y) & 1) == (op == Op::Or ? 1u : 0u);
				return absorbs ? (x ? a : b) : (x ? b : a);
			}
		}
		if (!isIntegral(type)) {
			return NONE;
		}
		std::optional<uint64_t> bits;
		auto provenance = nir::Provenance::Literal;
		switch (op) {
		case Op::Add:
		case Op::Sub:
		case Op::Mul:
		case Op::And:
		case Op::Or:
		case Op::BAnd:
		case Op::BOr:
		case Op::BXor:
		case Op::Shl:
		case Op::Shr:
		case Op::Cmp: {
			const auto x = constantOf(a), y = constantOf(b);
			if (!x || !y) {
				break;
			}
			provenance = nir::leastTrusted(provenanceOf(a), provenanceOf(b));
			bits = op == Op::Cmp ? std::optional(sem::evalCompare(mi.inst.flags, *x, *y, typeOf(a)))
			                     : sem::evalBinary(op, mi.inst.flags, type, *x, *y);
			break;
		}
		case Op::Not:
		case Op::BNot:
			if (const auto x = constantOf(a)) {
				provenance = provenanceOf(a);
				bits = sem::evalUnary(op, type, *x);
			}
			break;
		case Op::Cast:
			if (const auto x = constantOf(a)) {
				provenance = provenanceOf(a);
				bits = sem::evalCast(mi.inst.flags & nir::CAST_KIND_MASK, *x, typeOf(a), type);
			}
			break;
		default:
			break;
		}
		return bits ? out_.consts.intern(type, provenance, sem::canon(*bits, type)) : NONE;
	}

	/// One sweep: the values that constants decide and the branches on a constant. Returns whether a branch was
	/// folded.
	bool foldInstructions() {
		std::vector<Ref> replacement(fn_.nextUid, NONE);
		bool values = false, branches = false;
		for (auto& block : fn_.blocks) {
			for (auto& mi : block.insts) {
				forEachValue(mi, [&](Ref& ref) {
					while (nir::isValueRef(ref) && replacement[ref] != NONE) {
						ref = replacement[ref];
					}
				});
				if (opOf(mi) == Op::CondBr) {
					if (const auto condition = constantOf(mi.inst.a)) {
						foldBranch(mi, (*condition & 1) != 0);
						branches = true;
					}
				} else if (const Ref value = simplified(mi); value != NONE) {
					replacement[mi.uid] = value;
					values = true;
					++report_.values;
				}
			}
		}
		if (values) {
			substitute(fn_, replacement); // the uses that the layout has before the definition, and those of the pads
			for (auto& block : fn_.blocks) {
				std::erase_if(block.insts, [&](const MInst& mi) { return replacement[mi.uid] != NONE; });
			}
		}
		return branches;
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
		term.inst = nir::Inst {static_cast<uint16_t>(Op::Br), static_cast<uint8_t>(TypeId::Void), 0, target, 0, 0};
		term.list = WordList(list);
		++report_.branches;
		++report_.decisions;
	}

	void removeUnreachableBlocks() {
		const auto index = fn_.blockIndex();
		std::vector<char> reachable(fn_.blocks.size(), 0);
		std::vector<uint32_t> work {0};
		reachable[0] = 1;
		while (!work.empty()) {
			const uint32_t b = work.back();
			work.pop_back();
			for (const auto& mi : fn_.blocks[b].insts) {
				forEachBlock(mi, [&](const uint32_t& uid) {
					if (!reachable[index[uid]]) {
						reachable[index[uid]] = 1;
						work.push_back(index[uid]);
					}
				});
			}
		}
		std::vector<MBlock> kept;
		kept.reserve(fn_.blocks.size());
		for (size_t b = 0; b < fn_.blocks.size(); ++b) {
			if (reachable[b]) {
				kept.push_back(std::move(fn_.blocks[b]));
			}
		}
		fn_.blocks = std::move(kept);
	}

	/// Removes the block arguments that every edge passes the same value for (or the argument itself, around a loop).
	/// One look at every edge: an argument that only becomes single-valued because another one went waits for the
	/// next round.
	void foldBlockArguments() {
		const auto index = fn_.blockIndex();
		const size_t blocks = fn_.blocks.size();
		enum : char { Unseen, One, Many };
		std::vector<std::vector<char>> state(blocks);
		std::vector<std::vector<Ref>> value(blocks);
		for (size_t s = 1; s < blocks; ++s) { // (the arguments of the entry block are the parameters)
			const auto arguments = fn_.blocks[s].isPad() ? 0 : fn_.blocks[s].argCount();
			state[s].assign(arguments, Unseen);
			value[s].assign(arguments, NONE);
		}
		for (const auto& block : fn_.blocks) {
			forEachEdge(block.terminator(), [&](uint32_t uid, size_t first, uint32_t count) {
				const uint32_t s = index[uid];
				for (uint32_t j = 0; j < count && j < state[s].size(); ++j) {
					const Ref passed = block.terminator().list[first + j];
					if (passed == fn_.blocks[s].insts[j].uid) {
						continue;
					}
					if (state[s][j] == Unseen) {
						state[s][j] = One;
						value[s][j] = passed;
					} else if (value[s][j] != passed) {
						state[s][j] = Many;
					}
				}
			});
		}
		std::vector<Ref> replacement(fn_.nextUid, NONE);
		std::vector<std::vector<char>> drop(blocks);
		bool changed = false;
		for (size_t s = 0; s < blocks; ++s) {
			drop[s].assign(state[s].size(), 0);
			for (size_t j = 0; j < state[s].size(); ++j) {
				if (state[s][j] == One) {
					drop[s][j] = 1;
					replacement[fn_.blocks[s].insts[j].uid] = value[s][j];
					changed = true;
					++report_.blockArguments;
				}
			}
		}
		if (!changed) {
			return;
		}
		// Two arguments that have only each other for a value would be a chain without an end; they cannot be
		// reached from the entry block, whose edge would give one of them a value of its own, and so are gone.
		dropArguments(index, drop);
		substitute(fn_, replacement);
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

	/// Appends a block to its only predecessor if that ends in a jump to it: what the folded branches leave of a
	/// decision is a line.
	void mergeStraightLines() {
		const auto index = fn_.blockIndex();
		const size_t blocks = fn_.blocks.size();
		std::vector<uint32_t> references(blocks, 0);
		for (const auto& block : fn_.blocks) {
			for (const auto& mi : block.insts) {
				forEachBlock(mi, [&](const uint32_t& uid) { ++references[index[uid]]; });
			}
		}
		std::vector<char> merged(blocks, 0);
		for (size_t b = 0; b < blocks; ++b) {
			auto& block = fn_.blocks[b];
			while (!merged[b] && opOf(block.terminator()) == Op::Br) {
				const auto& term = block.terminator();
				const uint32_t s = index[term.inst.a];
				auto& next = fn_.blocks[s];
				if (s == 0 || s == b || references[s] != 1 || next.isPad() || next.argCount() != 0 ||
				    term.list[0] != 0) {
					break;
				}
				block.insts.pop_back();
				block.insts.insert(block.insts.end(), std::make_move_iterator(next.insts.begin()),
				                   std::make_move_iterator(next.insts.end()));
				next.insts.clear();
				merged[s] = 1;
			}
		}
		std::vector<MBlock> kept;
		kept.reserve(blocks);
		for (size_t b = 0; b < blocks; ++b) {
			if (!merged[b]) {
				kept.push_back(std::move(fn_.blocks[b]));
			}
		}
		fn_.blocks = std::move(kept);
	}

	bool isPure(const MInst& mi) const {
		if (!nir::isCoreOp(mi.inst.op)) {
			return false; // (an extension operation may be; this fold does not ask)
		}
		const auto op = opOf(mi);
		if (op == Op::Div || op == Op::Rem) {
			return (mi.inst.flags & 2) == 0;
		}
		return (nir::coreOpInfo(mi.inst.op)->flags & nir::OpPure) != 0;
	}

	/// Removes the pure instructions that nothing uses: what computed the conditions and operands that were folded.
	void removeDeadValues() {
		std::vector<uint32_t> uses(fn_.nextUid, 0);
		std::vector<const MInst*> defs(fn_.nextUid, nullptr);
		std::vector<char> dead(fn_.nextUid, 0);
		std::vector<uint32_t> work;
		for (const auto& block : fn_.blocks) {
			for (const auto& mi : block.insts) {
				defs[mi.uid] = &mi;
				forEachValue(mi, [&](const Ref& ref) {
					if (nir::isValueRef(ref)) {
						++uses[ref];
					}
				});
			}
		}
		for (const auto& block : fn_.blocks) {
			for (const auto& mi : block.insts) {
				if (static_cast<TypeId>(mi.inst.type) != TypeId::Void && uses[mi.uid] == 0) {
					work.push_back(mi.uid);
				}
			}
		}
		bool any = false;
		while (!work.empty()) {
			const uint32_t uid = work.back();
			work.pop_back();
			if (dead[uid] || uses[uid] != 0 || !isPure(*defs[uid])) {
				continue;
			}
			dead[uid] = 1;
			any = true;
			forEachValue(*defs[uid], [&](const Ref& ref) {
				if (nir::isValueRef(ref) && --uses[ref] == 0) {
					work.push_back(ref);
				}
			});
		}
		if (any) {
			for (auto& block : fn_.blocks) {
				std::erase_if(block.insts, [&](const MInst& mi) { return dead[mi.uid] != 0; });
			}
		}
	}

	MutableFunction& fn_;
	nir::Module& out_;
	std::vector<TypeId> types_;
	FoldReport report_;
};

} // namespace

FoldReport foldConstants(MutableFunction& fn, nir::Module& out) {
	if (fn.blocks.empty()) {
		return {};
	}
	return Folder(fn, out).run();
}

} // namespace nautilus::passes
