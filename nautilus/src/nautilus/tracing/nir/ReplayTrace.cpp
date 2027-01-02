#include "nautilus/tracing/nir/ReplayTrace.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <algorithm>

// A build without ENABLE_IMPLICIT_TRACING does not have this file.

namespace nautilus::tracing::nirtrace {

namespace {
/// Out of line, so that a replay does not save registers for the message.
[[noreturn]] __attribute__((noinline)) void outOfBounds(uint32_t cursor) {
	throw RuntimeException("Current operation index out of bounds: " + std::to_string(cursor));
}
} // namespace

void ReplayTrace::reset(nir::Module& module) {
	FlatTrace::reset(module);
	branches.clear();
	cursor_ = 0;
}

uint32_t ReplayTrace::recordAhead() {
	for (;;) {
		const auto& ops = blocks[currentBlock()].ops;
		if (cursor_ >= ops.size()) {
			return nir::NONE;
		}
		const auto id = ops[cursor_];
		const auto flags = meta[id].flags;
		if ((flags & (RecJump | RecConstant)) == 0) [[likely]] {
			return id;
		}
		if ((flags & RecConstant) != 0) {
			passConstant(id);
			++cursor_;
		} else {
			enterBlock(recs[id].a);
		}
	}
}

void ReplayTrace::passExitDestructors() {
	for (;;) {
		const auto block = currentBlock();
		const auto cursor = cursor_;
		const auto id = recordAhead();
		if (id == nir::NONE || (meta[id].flags & RecGroup) != 0 ||
		    recs[id].op != static_cast<uint16_t>(nir::Op::Call)) {
			// back in front of the jumps, one of which may be the exit
			setCurrentBlock(block);
			cursor_ = cursor;
			return;
		}
		++cursor_;
	}
}

uint32_t ReplayTrace::operationAhead() {
	const auto id = recordAhead();
	if (id == nir::NONE || recs[id].op == static_cast<uint16_t>(nir::Op::CondBr) ||
	    recs[id].op == static_cast<uint16_t>(nir::Op::Ret)) {
		return nir::NONE;
	}
	return id;
}

bool ReplayTrace::atBranch() {
	const auto id = recordAhead();
	return id != nir::NONE && recs[id].op == static_cast<uint16_t>(nir::Op::CondBr) &&
	       conds[recs[id].c].shortCircuit == 0;
}

ReplayTrace::Stop ReplayTrace::walk(uint32_t& block, uint32_t end) const {
	// a cycle without a branch does not stop
	for (auto steps = blocks.size(); steps != 0; --steps) {
		const auto& at = blocks[block];
		if (block == end) {
			return Stop::End;
		}
		if (at.ops.size() == 0) {
			return Stop::None; // the block that is being recorded
		}
		if (at.scopeExit != nir::NONE) {
			block = at.scopeExit; // the branches in between are those of another scope
			continue;
		}
		const auto& last = recs[at.ops.back()];
		if (last.op == static_cast<uint16_t>(nir::Op::Br)) {
			block = last.a;
			continue;
		}
		if (last.op == static_cast<uint16_t>(nir::Op::Ret)) {
			return Stop::End;
		}
		if (last.op != static_cast<uint16_t>(nir::Op::CondBr)) {
			return Stop::None; // the block that is being recorded
		}
		const auto& cond = conds[last.c];
		if (cond.shortCircuit != 0) {
			// C++ evaluates both operands
			block = cond.shortCircuit == SHORT_CIRCUIT_AND ? last.b : cond.falseBlock;
			continue;
		}
		return Stop::Branch;
	}
	return Stop::None;
}

uint32_t ReplayTrace::branchAhead(uint32_t& block, uint32_t end) const {
	return walk(block, end) == Stop::Branch ? recs[blocks[block].ops.back()].c : nir::NONE;
}

bool ReplayTrace::findWay(uint32_t block, uint32_t end, Goal goal) {
	way.clear();
	search_.clear();
	searched_.resize(std::max(searched_.size(), conds.size()), 0);
	if (++searchId_ == 0) {
		std::fill(searched_.begin(), searched_.end(), 0);
		searchId_ = 1;
	}
	// true if the goal is where the decision `link` leads; otherwise the search goes on from there
	const auto reach = [&](uint32_t at, uint32_t parent, uint32_t link) {
		const auto stop = walk(at, end);
		if (stop != Stop::Branch) {
			return stop == Stop::End && goal != Goal::OpenBranch;
		}
		const auto cond = recs[blocks[at].ops.back()].c;
		if (goal == Goal::End ? branches[cond].leadsOut : !branches[cond].falseExplored) {
			return true;
		}
		if (searched_[cond] != searchId_) {
			searched_[cond] = searchId_;
			search_.push_back({at, parent, link});
		}
		return false;
	};
	if (reach(block, nir::NONE, nir::NONE)) {
		return true;
	}
	for (uint32_t i = 0; i < search_.size(); ++i) {
		const auto branch = recs[blocks[search_[i].block].ops.back()];
		const auto cond = branch.c;
		// the false side first: it is the exit of a loop, and skips the body of an `if`
		for (const bool side : {false, true}) {
			if (!side && !branches[cond].falseExplored) {
				continue;
			}
			const auto target = side ? branch.b : conds[cond].falseBlock;
			auto link = cond << 1 | static_cast<uint32_t>(side);
			if (!reach(target, i, link)) {
				continue;
			}
			for (auto node = i;; node = search_[node].parent) {
				way.push_back(link);
				if (goal == Goal::End) {
					branches[link >> 1].leadsOut = true;
					branches[link >> 1].wayOut = (link & 1) != 0;
				}
				link = search_[node].link;
				if (link == nir::NONE) {
					return true;
				}
			}
		}
	}
	return false;
}

const nir::Inst& ReplayTrace::currentRecord() {
	// not by currentRecordId(): this runs several times for every branch that a pass follows
	const auto id = recordAhead();
	if (id == nir::NONE) [[unlikely]] {
		outOfBounds(cursor_);
	}
	return recs[id];
}

uint32_t ReplayTrace::currentRecordId() {
	const auto id = recordAhead();
	if (id == nir::NONE) [[unlikely]] {
		outOfBounds(cursor_);
	}
	return id;
}

TypedValueRef ReplayTrace::consumeOperation() {
	// the replay's hot path: look through the jumps a merge or a region boundary added, take the operation's result,
	// and step over its records
	const FlatBlock* block = &blocks[currentBlock()];
	const uint32_t* ids = block->ops.begin();
	uint32_t cursor = cursor_;
	uint32_t first;
	for (;;) {
		if (cursor >= block->ops.size()) [[unlikely]] {
			outOfBounds(cursor);
		}
		first = ids[cursor];
		const auto flags = meta[first].flags;
		if ((flags & (RecJump | RecConstant)) == 0) [[likely]] {
			break;
		}
		if ((flags & RecConstant) != 0) {
			++cursor;
			continue;
		}
		enterBlock(recs[first].a);
		cursor = cursor_;
		block = &blocks[currentBlock()];
		ids = block->ops.begin();
	}
	const TypedValueRef result(meta[first].result, meta[first].type);
	// the operation is the record and those after it that are not the start of another
	const auto count = static_cast<uint32_t>(block->ops.size());
	uint8_t flags;
	for (;;) {
		if (++cursor >= count) [[unlikely]] {
			outOfBounds(cursor);
		}
		flags = meta[ids[cursor]].flags;
		if ((flags & (RecGroup | RecJump)) != 0) {
			break;
		}
		if ((flags & RecConstant) != 0) [[unlikely]] {
			passConstant(ids[cursor]);
		}
	}
	cursor_ = cursor;
	if ((flags & RecJump) != 0) {
		enterBlock(recs[ids[cursor]].a);
	}
	return result;
}

bool ReplayTrace::checkTag(const Snapshot& snapshot, const OperandConstants& constants) {
	// the operation exists: it is reached again, which is a control-flow merge
	const auto op = tags.find(snapshot);
	if (op != nir::NONE) {
		lastMerge_ = snapshot; // for the diagnostic of a constant loop, which this merge may turn out to be
		mergeAt(op, constants);
		return false;
	}
	return true;
}

void ReplayTrace::mergeAt(uint32_t op, const OperandConstants& constants) {
	const uint32_t referenceIndex = meta[op].block;
	if (referenceIndex == currentBlock()) {
		throw ConstantLoopError();
	}
	const uint32_t merged = createBlock();
	// the tail of the reference block from the operation on moves to the merge block; the ids of a block increase
	auto& reference = blocks[referenceIndex];
	const auto position =
	    static_cast<size_t>(std::lower_bound(reference.ops.begin(), reference.ops.end(), op) - reference.ops.begin());
	auto& mergeBlock = blocks[merged];
	mergeBlock.ops.append(reference.ops.begin() + position, reference.ops.end());
	for (auto id : mergeBlock.ops) {
		meta[id].block = merged;
	}
	reference.ops.truncate(position);

	const auto mergeConstant = [&](nir::Ref nir::Inst::* operand, nir::Ref constant) {
		const nir::Ref recorded = recs[op].*operand;
		if (constant == nir::NONE || recorded == constant) {
			return;
		}
		nir::Ref variable = recorded;
		if (nir::isConstRef(recorded)) {
			// every path that reached the operation so far passes the end of the reference block
			nir::Inst declaration {};
			declaration.op = static_cast<uint16_t>(nir::Op::Var);
			declaration.type = module().consts.record(recorded).type;
			declaration.a = recorded;
			variable = appendTo(referenceIndex, declaration, RecConstant);
			recs[op].*operand = variable;
		} else if ((meta[recorded].flags & RecConstant) == 0) {
			return; // a value: the paths differ in more than a constant (NAUT-T006)
		}
		nir::Inst assignment {};
		assignment.op = static_cast<uint16_t>(nir::Op::Assign);
		assignment.type = static_cast<uint8_t>(nir::TypeId::Void);
		assignment.a = variable;
		assignment.b = constant;
		appendTo(currentBlock(), assignment, RecConstant);
	};
	mergeConstant(&nir::Inst::a, constants.a);
	mergeConstant(&nir::Inst::b, constants.b);

	nir::Inst jump {};
	jump.op = static_cast<uint16_t>(nir::Op::Br);
	jump.a = merged;
	appendTo(referenceIndex, jump, RecJump);
	appendTo(currentBlock(), jump, RecJump);

	mergeBlock.preds.push_back(referenceIndex);
	mergeBlock.preds.push_back(currentBlock());
	const auto previousCurrent = currentBlock();
	enterBlock(merged);

	// the successors of the moved tail now have the merge block as their predecessor
	nir::Inst last = recs[blocks[merged].ops.back()];
	forEachTarget(last, [&](uint32_t& target) {
		auto& preds = blocks[target].preds;
		std::replace(preds.begin(), preds.end(), referenceIndex, merged);
		std::replace(preds.begin(), preds.end(), previousCurrent, merged);
	});
}

void ReplayTrace::enterShortCircuit() {
	const auto& ops = blocks[currentBlock()].ops;
	if (cursor_ >= ops.size()) {
		return;
	}
	const auto& record = recs[ops[cursor_]];
	if (record.op != static_cast<uint16_t>(nir::Op::CondBr)) {
		return;
	}
	const auto& cond = conds[record.c];
	if (cond.shortCircuit != 0) {
		enterBlock(cond.shortCircuit == SHORT_CIRCUIT_AND ? record.b : cond.falseBlock);
	}
}

} // namespace nautilus::tracing::nirtrace
