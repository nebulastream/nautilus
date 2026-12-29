// A part of Conversion.cpp, which includes it in the middle of `FunctionConverter`: the control flow of the trace:
// variables, edges, loop headers, the order of the blocks. Not a header: it is compiled as part of that one file, so
// that the class keeps internal linkage.

// ---- analysis -------------------------------------------------------------------------------------------------

void FunctionConverter::analyze() {
	isVariable_.assign(insts_.size(), 0);
	valueOf_.assign(insts_.size(), NONE);
	variables_ = 0;
	definitionsCollected_ = false;
	for (const auto& inst : insts_) {
		if (inst.op == static_cast<uint16_t>(Op::Assign) && inst.a < insts_.size() && !isVariable_[inst.a]) {
			isVariable_[inst.a] = 1;
			valueOf_[inst.a] = variables_++;
		}
	}
	lastDef_.assign(variables_, Definition {});
}

FunctionConverter::BoolDiamond FunctionConverter::boolDiamond(const Inst& branch) const {
	const uint32_t* list = pre().extra.data() + branch.c;
	BoolDiamond d;
	d.onTrue = branch.b;
	d.onFalse = list[1 + list[1] + 1];
	std::array<uint32_t, 2> join {}, variable {};
	std::array<bool, 2> value {};
	for (int k = 0; k < 2; ++k) {
		const uint32_t b = k == 0 ? d.onTrue : d.onFalse;
		if (!maySetBool(b)) {
			return {};
		}
		const auto ids = blockIds(b);
		const auto& set = insts_[ids[ids.size() - 2]];
		const auto& jump = insts_[ids.back()];
		const bool isAssign = set.op == static_cast<uint16_t>(Op::Assign);
		if (jump.op != static_cast<uint16_t>(Op::Br) || (!isAssign && set.op != static_cast<uint16_t>(Op::Var))) {
			return {};
		}
		variable[k] = isAssign ? set.a : ids[ids.size() - 2];
		Ref constant = isAssign ? set.b : set.a;
		if (ids.size() == 3) {
			// the constant is a `var` of its own first
			const auto& first = insts_[ids[0]];
			if (first.op != static_cast<uint16_t>(Op::Var) || !isAssign || constant != ids[0] || isVariable_[ids[0]]) {
				return {};
			}
			constant = first.a;
		}
		if (!isConstRef(constant) || static_cast<TypeId>(insts_[variable[k]].type) != TypeId::Bool) {
			return {};
		}
		value[k] = (out().consts.record(constant).bits & 1) != 0;
		join[k] = jump.a;
	}
	if (join[0] != join[1] || variable[0] != variable[1] || value[0] == value[1]) {
		return {};
	}
	d.join = join[0];
	d.variable = variable[0];
	d.negated = !value[0];
	return d;
}

void FunctionConverter::buildCfg() {
	n_ = rec_->blockCount;
	orphaned_.clear();
	succ_.clear();
	for (uint32_t b = 0; b < n_; ++b) {
		if (blocks_[b].count == 0) {
			fail(f_, "an empty block");
		}
		const auto& term = terminator(b);
		auto addSucc = [&](uint32_t to) {
			if (to >= n_) {
				fail(f_, "a branch to a block that does not exist");
			}
			succ_.items.push_back(to);
		};
		switch (static_cast<Op>(term.op)) {
		case Op::Br:
			addSucc(term.a);
			break;
		case Op::CondBr: {
			const uint32_t* list = pre().extra.data() + term.c;
			const uint32_t onFalse = list[1 + list[1] + 1]; // [prob, trueArgc, trueArgs..., falseBlk, ...]
			if (optimize_ && maySetBool(term.b) && maySetBool(onFalse)) [[unlikely]] {
				if (const auto d = boolDiamond(term); d.join != NONE) {
					// the block sets the bool itself (convertBoolDiamond); one successor says so
					addSucc(d.join);
					orphaned_.resize(n_, 0);
					orphaned_[d.onTrue] = orphaned_[d.onFalse] = 1;
					break;
				}
			}
			addSucc(term.b);
			addSucc(onFalse);
			break;
		}
		case Op::Ret:
			break;
		default:
			fail(f_, "a block does not end in a terminator");
		}
		succ_.endList();
	}
	invertSuccessors();
	if (optimize_ && mergeLoopHeaders()) {
		invertSuccessors();
	}
}

/// Gives a loop one header and one back edge if empty blocks in front of its header are all that keeps it from that.
///
/// The tracers split a block for each path that merges in it. The third path to one operation splits the merge block at
/// its start, and leaves an empty block that only the earlier paths take. In front of a loop, these can be an entry and
/// the back edge: with a later entry around the empty block, the loop has two entries, which no loop pass takes and
/// which turns off the folding of branches in the function. If the later path is a second back edge, there are two
/// loops with one body. The order in which the paths were traced means nothing, so the entries go to the header itself,
/// and back edges, if there are several, share an empty block. Returns whether an edge moved.
bool FunctionConverter::mergeLoopHeaders() {
	emptyMerges_.clear();
	for (uint32_t b = 1; b < n_; ++b) {
		if (blocks_[b].count == 1 && preds_[b].size() > 1 && terminator(b).op == static_cast<uint16_t>(Op::Br)) {
			emptyMerges_.push_back(b);
		}
	}
	if (emptyMerges_.empty()) {
		return false;
	}
	mergeBlocks_.assign(n_, MergeBlock {});
	for (auto b : emptyMerges_) {
		mergeBlocks_[b].leadsTo = succ_[b][0];
	}
	for (auto b : emptyMerges_) {
		auto to = mergeBlocks_[b].leadsTo;
		for (size_t steps = 0; mergeBlocks_[to].leadsTo != NONE; to = mergeBlocks_[to].leadsTo) {
			if (++steps > emptyMerges_.size()) {
				return false; // an endless loop of empty blocks
			}
		}
		mergeBlocks_[b].leadsTo = to;
	}
	// a depth-first search that sees the empty blocks and the block they lead to as one
	constexpr uint8_t OPEN = 1, DONE = 2;
	mergeEdges_.clear();
	searchState_.assign(n_, 0);
	searchStack_.clear();
	searchStack_.emplace_back(0, succ_.start[0]);
	searchState_[0] = OPEN;
	while (!searchStack_.empty()) {
		auto& [block, place] = searchStack_.back();
		if (place == succ_.start[block + 1]) {
			searchState_[block] = DONE;
			searchStack_.pop_back();
			continue;
		}
		const auto target = succ_.items[place];
		const auto header = mergeBlocks_[target].leadsTo == NONE ? target : mergeBlocks_[target].leadsTo;
		const bool back = searchState_[header] == OPEN;
		mergeEdges_.push_back({place, header, back});
		++(back ? mergeBlocks_[target].backEdges : mergeBlocks_[target].entries);
		++place;
		if (searchState_[header] == 0) {
			searchState_[header] = OPEN;
			searchStack_.emplace_back(header, succ_.start[header]);
		}
	}
	bool any = false;
	for (auto b : emptyMerges_) {
		const auto& empty = mergeBlocks_[b];
		auto& header = mergeBlocks_[empty.leadsTo];
		if (empty.backEdges == 0) {
			continue; // in front of the loop, or of no loop: it stays
		}
		if (empty.entries > 0 || header.backEdges > 0 || header.shared != NONE) {
			any = header.malformed = true;
		}
		if (header.shared == NONE) {
			header.shared = b;
		}
	}
	for (auto b : emptyMerges_) {
		auto& header = mergeBlocks_[mergeBlocks_[b].leadsTo];
		if (succ_[b][0] != mergeBlocks_[b].leadsTo && header.shared != NONE) {
			any = header.malformed = true; // an empty block in front of another
		}
	}
	if (!any) {
		return false;
	}
	for (auto b : emptyMerges_) {
		auto& header = mergeBlocks_[mergeBlocks_[b].leadsTo];
		if (header.malformed) {
			succ_.items[succ_.start[b]] = mergeBlocks_[b].leadsTo;
			header.backEdges += mergeBlocks_[b].backEdges; // now all of the loop
		}
	}
	for (const auto& edge : mergeEdges_) {
		const auto& header = mergeBlocks_[edge.header];
		if (!header.malformed) {
			continue;
		}
		auto& target = succ_.items[edge.place];
		if (edge.back) {
			target = header.backEdges > 1 ? header.shared : edge.header;
		} else if (mergeBlocks_[target].backEdges > 0) {
			target = edge.header;
		}
	}
	// the empty blocks that nothing enters any more
	orphaned_.resize(n_, 0);
	for (auto b : emptyMerges_) {
		const auto header = mergeBlocks_[b].leadsTo;
		stats().mergedLoopHeaders += mergeBlocks_[header].malformed && mergeBlocks_[header].shared == b;
		orphaned_[b] = mergeBlocks_[header].malformed;
	}
	return true;
}

void FunctionConverter::invertSuccessors() {
	if (orphaned_.empty()) {
		preds_.invert(n_, succ_);
		return;
	}
	// the predecessors without the blocks that only the branches of bool diamonds, or no jump any more, entered
	preds_.start.assign(n_ + 1, 0);
	for (auto to : succ_.items) {
		++preds_.start[to + 1];
	}
	for (uint32_t b = 1; b < orphaned_.size(); ++b) {
		// (a side of the diamond that another branch enters stays)
		orphaned_[b] = orphaned_[b] != 0 && preds_.start[b + 1] == 0;
	}
	for (uint32_t b = 1; b < orphaned_.size(); ++b) {
		if (orphaned_[b] != 0) {
			--preds_.start[succ_[b][0] + 1];
		}
	}
	for (uint32_t b = 0; b < n_; ++b) {
		preds_.start[b + 1] += preds_.start[b];
	}
	preds_.items.assign(preds_.start[n_], 0);
	fillPosition_.assign(preds_.start.begin(), preds_.start.end() - 1);
	for (uint32_t b = 0; b < n_; ++b) {
		if (orphaned_[b] == 0) {
			for (auto to : succ_[b]) {
				preds_.items[fillPosition_[to]++] = b;
			}
		}
	}
}

void FunctionConverter::orderBlocks() {
	cfg_.compute(n_, succ_, preds_);
	if (!preds_[0].empty()) {
		for (auto p : preds_[0]) {
			if (cfg_.rpo.index[p] != NONE) {
				fail(f_, "the entry block has a predecessor");
			}
		}
	}
	stats().irreducibleRegions += cfg_.irreducible;
	irreducibleHere_ += cfg_.irreducible;

	stats().loops += static_cast<uint32_t>(cfg_.headers.size());
	layoutIndex_.assign(n_, NONE);
	for (uint32_t i = 0; i < cfg_.layout.size(); ++i) {
		layoutIndex_[cfg_.layout[i]] = i;
	}
}
