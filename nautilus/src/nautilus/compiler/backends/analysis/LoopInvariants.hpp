#pragma once

#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Semantics.hpp"
#include <algorithm>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

namespace nautilus::compiler {

/// Chooses the instructions that the lowerings compute ahead of a loop instead of in every iteration: `i * n` in
/// `a[i * n + k]`, where the loop counts k. The module is not changed: the lowerings emit these instructions at the
/// end of the block that enters the loop, and skip them where they stand.
///
/// This is narrower than the LICM pass (`ir.enableLICM`), because a value that is computed ahead takes a register
/// throughout the loop: only operations that take several cycles, or that compute with such a value alone, are worth
/// it. An addition or a shift is as cheap as the copy it would save, and is often part of an address that costs
/// nothing.
class LoopInvariants {
public:
	/// Finds the instructions and sets their entry of `blockOf`, which maps each instruction to its block, to the block
	/// that computes them.
	void find(const nir::Module& module, std::span<const nir::Inst> insts, std::span<const nir::BlockRecord> blocks,
	          std::vector<uint32_t>& blockOf) {
		hoisted_.clear();
		if (findLoops(module, insts, blocks)) {
			findIn(module, insts, blocks);
		}
		for (const auto& [entry, id] : hoisted_) {
			blockOf[id] = entry;
		}
	}

	/// The second half of `find`, for a function in which `findLoops` found some.
	void findIn(const nir::Module& module, std::span<const nir::Inst> insts, std::span<const nir::BlockRecord> blocks) {
		hoisted_.clear();
		ids_.clear();
		uint32_t firstMoved = nir::NONE;
		for (uint32_t b = 1; b < blocks.size(); ++b) {
			const uint32_t header = loops_[b].innermost;
			if (!canTakeMore(header)) {
				continue;
			}
			const uint32_t loopBegin = blocks[header].first, last = blocks[b].first + blocks[b].count - 1;
			for (uint32_t id = blocks[b].first + blocks[b].argCount; id < last; ++id) {
				// most instructions vary: they use a value of the loop, mostly as their first operand
				const nir::Ref a = insts[id].a;
				if (a >= loopBegin && a < id && (a < firstMoved || !isMoved(a))) {
					continue;
				}
				const auto cost = costOf(module, insts[id]);
				if ((cost == Cost::High || (cost == Cost::Cheap && !ids_.empty())) &&
				    hoist(id, b, cost, insts, blocks)) {
					firstMoved = ids_.front();
					if (!canTakeMore(header)) {
						break;
					}
				}
			}
		}
		std::sort(hoisted_.begin(), hoisted_.end());
	}

	/// Finds the loops: blocks are laid out with every loop in one piece, its header first (13 §6.3).
	/// Returns whether there are any that can be told apart.
	bool findLoops(const nir::Module& module, std::span<const nir::Inst> insts,
	               std::span<const nir::BlockRecord> blocks) {
		const auto forEachTarget = [&](uint32_t b, auto&& visit) {
			const auto& last = insts[blocks[b].first + blocks[b].count - 1];
			if (last.op == static_cast<uint16_t>(nir::Op::Br)) {
				visit(last.a, true);
			} else if (last.op == static_cast<uint16_t>(nir::Op::CondBr)) {
				const uint32_t* list = module.extra.data() + last.c;
				visit(last.b, false);
				visit(nir::condBrList(list).falseBlock(), false);
			}
		};
		loops_.clear();
		bool any = false;
		for (uint32_t b = 0; b < blocks.size(); ++b) {
			forEachTarget(b, [&](uint32_t to, bool) {
				if (to <= b) {
					if (!any) {
						loops_.assign(blocks.size(), Loop {});
						any = true;
					}
					loops_[to].end = std::max(loops_[to].end, b);
				}
			});
		}
		if (!any) {
			return false;
		}
		for (uint32_t header = 0; header < blocks.size(); ++header) {
			auto& loop = loops_[header];
			if (loop.end == 0) {
				continue;
			}
			loop.parent = loop.innermost;
			if (loop.parent != 0 && loop.end > loops_[loop.parent].end) {
				loops_.clear(); // not nested: an irreducible region
				return false;
			}
			for (uint32_t b = header; b <= loop.end; ++b) {
				loops_[b].innermost = header;
			}
		}
		for (uint32_t from = 0; from < blocks.size(); ++from) {
			forEachTarget(from, [&](uint32_t to, bool only) {
				for (uint32_t h = loops_[to].innermost; h != 0 && (from < h || from > loops_[h].end);
				     h = loops_[h].parent) {
					auto& loop = loops_[h];
					loop.usable = loop.usable && to == h && only && from < h && ++loop.entries == 1;
					loop.entry = from;
				}
			});
		}
		return true;
	}

	/// The header and the last block of the innermost loop around block `b`, once `findLoops` ran; {0, 0} without one.
	std::pair<uint32_t, uint32_t> loopAround(uint32_t b) const {
		const uint32_t header = loops_.empty() ? 0 : loops_[b].innermost;
		return {header, header == 0 ? 0 : loops_[header].end};
	}

	void clear() {
		hoisted_.clear();
		ids_.clear();
	}
	bool empty() const {
		return hoisted_.empty();
	}
	size_t size() const {
		return hoisted_.size();
	}
	/// What block `b` computes ahead of the loop that it enters, in order: pairs of `b` and an instruction.
	std::span<const std::pair<uint32_t, uint32_t>> at(uint32_t b) const {
		const auto first = std::lower_bound(hoisted_.begin(), hoisted_.end(), std::pair {b, 0u});
		return {first, std::lower_bound(first, hoisted_.end(), std::pair {b + 1, 0u})};
	}
	/// Whether another block than its own computes instruction `id`, which its own then has to skip.
	bool contains(uint32_t id) const {
		return isMoved(id);
	}
	/// All of these instructions, in order.
	std::span<const uint32_t> ids() const {
		return ids_;
	}
	/// The same for an instruction whose block is at hand.
	bool contains(uint32_t id, std::span<const nir::BlockRecord> blocks, const std::vector<uint32_t>& blockOf) const {
		if (hoisted_.empty()) {
			return false;
		}
		const auto& block = blocks[blockOf[id]];
		return id >= block.first + block.count; // (only ever to an earlier block)
	}

private:
	enum class Cost : uint8_t {
		Keep,  ///< has an effect, may throw, or is not worth a register
		Cheap, ///< worth it only as a use of a value that is computed ahead
		High
	};
	struct Loop {
		uint32_t innermost = 0; ///< of a block: the header of the innermost loop around it, or 0
		// of a header:
		uint32_t end = 0;           ///< the last block of the loop, or 0 if the block is not a header
		uint32_t parent = 0;        ///< the header of the loop around it, or 0
		uint32_t entry = nir::NONE; ///< the block outside of the loop that jumps to the header
		uint32_t entries = 0;       ///< the edges into the header from outside of the loop
		uint32_t hoisted = 0;       ///< how many values are computed ahead of it
		bool usable = true;         ///< it is entered through its header alone, from a block that does nothing else
	};

	static Cost costOf(const nir::Module& module, const nir::Inst& inst) {
		const auto type = static_cast<nir::TypeId>(inst.type);
		const bool isFloat = type == nir::TypeId::F32 || type == nir::TypeId::F64;
		switch (static_cast<nir::Op>(inst.op)) {
		case nir::Op::Mul:
			if (!isFloat && nir::isConstRef(inst.b)) {
				// a shift or one `lea`, and often the scaled index of an address
				const uint64_t factor = module.consts.record(inst.b).bits;
				if ((factor & (factor - 1)) == 0 || factor == 3 || factor == 5 || factor == 9) {
					return Cost::Cheap;
				}
			}
			return Cost::High;
		case nir::Op::Div:
		case nir::Op::Rem: {
			if (isFloat) {
				return static_cast<nir::Op>(inst.op) == nir::Op::Div ? Cost::High : Cost::Keep;
			}
			// (without a check it may still trap ahead of the loop, which can test the divisor itself)
			return nir::isConstRef(inst.b) && nir::semantics::divisorIsAlwaysSafe(nir::hasUnsignedBit(inst.flags), type,
			                                                                      module.consts.record(inst.b).bits)
			           ? Cost::High
			           : Cost::Keep;
		}
		case nir::Op::Add:
		case nir::Op::Sub:
			return isFloat ? Cost::High : Cost::Cheap;
		case nir::Op::Cast: {
			const auto kind = static_cast<nir::CastKind>(inst.flags & nir::CAST_KIND_MASK);
			return kind >= nir::CastKind::SiToFp && kind <= nir::CastKind::FpTrunc ? Cost::High : Cost::Cheap;
		}
		case nir::Op::Shl:
		case nir::Op::Shr:
		case nir::Op::BAnd:
		case nir::Op::BOr:
		case nir::Op::BXor:
		case nir::Op::BNot:
		case nir::Op::FNeg:
			return Cost::Cheap;
		default:
			return Cost::Keep;
		}
	}

	static bool isUnary(const nir::Inst& inst) {
		const auto op = static_cast<nir::Op>(inst.op);
		return op == nir::Op::Cast || op == nir::Op::BNot || op == nir::Op::FNeg;
	}

	bool isMoved(uint32_t id) const {
		return !ids_.empty() && id >= ids_.front() && id <= ids_.back() && std::ranges::binary_search(ids_, id);
	}
	/// The instruction at whose place `r` is computed. While `findIn` runs, `hoisted_` is in the order of `ids_`.
	uint32_t placeOf(nir::Ref r, std::span<const nir::BlockRecord> blocks) const {
		const auto& entry = blocks[hoisted_[std::ranges::lower_bound(ids_, r) - ids_.begin()].first];
		return entry.first + entry.count - 1;
	}

	/// How many values are computed ahead of a loop: so few that the registers of its own values are not at stake.
	static constexpr uint32_t MAX_VALUES = 6;
	bool canTakeMore(const Loop& loop) const {
		return loop.usable && loop.hoisted < MAX_VALUES;
	}
	/// Whether a value may still be computed ahead of the loop with this header (0: none) or of one around it.
	bool canTakeMore(uint32_t header) const {
		while (header != 0 && !canTakeMore(loops_[header])) {
			header = loops_[header].parent;
		}
		return header != 0;
	}

	/// Moves the instruction ahead of the outermost loop that it does not vary in. Returns whether there is one.
	bool hoist(uint32_t id, uint32_t b, Cost cost, std::span<const nir::Inst> insts,
	           std::span<const nir::BlockRecord> blocks) {
		const auto& inst = insts[id];
		uint32_t latest = 0; // the last instruction that defines an operand
		bool usesMoved = false;
		for (const nir::Ref r : {inst.a, isUnary(inst) ? nir::NONE : inst.b}) {
			if (!nir::isValueRef(r)) {
				continue;
			}
			const auto op = static_cast<nir::Op>(insts[r].op);
			if (op == nir::Op::PtrConst || op == nir::Op::DataAddr || op == nir::Op::BindAddr) {
				continue; // a constant for the lowerings
			}
			const bool moved = isMoved(r);
			latest = std::max(latest, moved ? placeOf(r, blocks) : r);
			usesMoved = usesMoved || moved;
		}
		if (cost == Cost::Cheap && !usesMoved) {
			return false;
		}
		uint32_t target = 0;
		for (uint32_t h = loops_[b].innermost; h != 0 && latest < blocks[h].first; h = loops_[h].parent) {
			if (canTakeMore(loops_[h])) {
				target = h;
			}
		}
		if (target != 0) {
			++loops_[target].hoisted;
			ids_.push_back(id);
			hoisted_.emplace_back(loops_[target].entry, id);
		}
		return target != 0;
	}

	std::vector<Loop> loops_;
	std::vector<std::pair<uint32_t, uint32_t>> hoisted_;
	std::vector<uint32_t> ids_; ///< the instructions of `hoisted_`, in order
};

} // namespace nautilus::compiler
