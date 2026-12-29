// A part of Conversion.cpp, which includes it in the middle of `FunctionConverter`: Braun's construction of SSA form.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- Braun's construction -------------------------------------------------------------------------------------

uint32_t FunctionConverter::newPhi(uint32_t variable, uint32_t block) {
	auto type = static_cast<TypeId>(insts_[variable].type);
	auto id = newTemp(Kind::Phi, type, block);
	phiOf(id).variable = variable;
	linkPhi(block, id);
	return id;
}

Ref FunctionConverter::operand(Ref r, uint32_t block) {
	if (r == NONE || isConstRef(r)) {
		return r;
	}
	if (r >= insts_.size()) {
		fail(f_, "an operand that is not an instruction");
	}
	if (isVariable_[r]) {
		return readVariable(r, block);
	}
	if (valueOf_[r] == NONE) {
		fail(f_, "%" + std::to_string(r) + " is used before it is defined");
	}
	return resolve(valueOf_[r]);
}

void FunctionConverter::collectDefinitions() {
	definitionsCollected_ = true;
	definitionStart_.assign(variables_ + 1, 0);
	definitionWork_.clear();
	const auto define = [&](uint32_t variable, uint32_t position) {
		const auto v = valueOf_[variable];
		++definitionStart_[v + 1];
		definitionWork_.push_back({v, position});
	};
	for (uint32_t i = 0; i < cfg_.layout.size(); ++i) {
		const auto b = cfg_.layout[i];
		for (auto id : blockIds(b)) {
			if (insts_[id].op == static_cast<uint16_t>(Op::Assign)) {
				define(insts_[id].a, i);
			} else if (isVariable_[id]) {
				define(id, i);
			}
		}
		if (!orphaned_.empty() && succ_[b].size() == 1 && terminator(b).op == static_cast<uint16_t>(Op::CondBr)) {
			define(boolDiamond(terminator(b)).variable, i);
		}
	}
	for (uint32_t v = 0; v < variables_; ++v) {
		definitionStart_[v + 1] += definitionStart_[v];
	}
	definitions_.resize(definitionWork_.size());
	fillPosition_.assign(definitionStart_.begin(), definitionStart_.end() - 1);
	for (const auto& [v, position] : definitionWork_) {
		definitions_[fillPosition_[v]++] = position;
	}
}

/// The highest dominator of `block` at whose end the variable has the value it has at the start of `block`, found
/// without a phi at the joins and loop headers on the way (`block` itself if its own start may merge values). In a
/// function without irreducible regions a path from the immediate dominator d of a block to the block runs through
/// blocks between the two in layout order, and, where the block heads a loop, through that loop: if none of them
/// defines the variable, its value is that at the end of d.
uint32_t FunctionConverter::climb(uint32_t variable, uint32_t block) {
	const auto v = valueOf_[variable];
	const uint32_t position = layoutIndex_[block];
	// The blocks before this one are converted, so if the last definition so far is before it, that is the one above.
	// Else, and where the read reaches a loop header, the list of all definitions says.
	uint32_t above = lastDef_[v].position;
	uint32_t below = NONE; // the first definition at the block or after it
	bool searched = false;
	const auto search = [&] {
		if (!definitionsCollected_) {
			collectDefinitions();
		}
		const auto first = definitions_.begin() + definitionStart_[v],
		           last = definitions_.begin() + definitionStart_[v + 1];
		const auto next = std::lower_bound(first, last, position);
		above = next == first ? NONE : next[-1];
		below = next == last ? NONE : *next;
		searched = true;
	};
	if (above >= position) {
		search();
	}
	while (block != 0) {
		const uint32_t d = cfg_.dominators.idom(block);
		if (above > layoutIndex_[d]) {
			break; // (NONE: there is no definition above, and the read fails where it always did)
		}
		if (cfg_.isHeader(block)) {
			if (!searched) {
				search();
				if (above > layoutIndex_[d]) {
					break; // a definition in a block that turned out dead
				}
			}
			if (below != NONE && below - layoutIndex_[block] < cfg_.loopSize(block)) {
				break;
			}
			++stats().invariantHeaderReads;
		}
		block = d;
		if (above == layoutIndex_[d]) {
			break;
		}
	}
	return block;
}

Ref FunctionConverter::startRead(uint32_t variable, uint32_t block) {
	const auto base = static_cast<uint32_t>(chainWords_.size());
	Ref value = NONE;
	for (;;) {
		if (auto d = getDef(variable, block); d != NONE) {
			value = d;
			break;
		}
		if (irreducibleHere_ == 0 && (!states_[block].sealed || states_[block].incomingCount > 1)) {
			// a variable that nothing defines between here and a dominator has the value it had there: no phi at the
			// joins between, nor in a loop header whose loop does not assign it
			if (const uint32_t to = climb(variable, block); to != block) {
				chainWords_.push_back(block);
				block = to;
				continue;
			}
		}
		if (!states_[block].sealed) {
			auto phi = newPhi(variable, block);
			auto& state = states_[block];
			if (state.incompleteTail == NONE) {
				state.incompleteHead = phi;
			} else {
				phiOf(state.incompleteTail).nextIncomplete = phi;
			}
			state.incompleteTail = phi;
			setDef(variable, block, phi);
			value = phi;
			break;
		}
		const auto count = states_[block].incomingCount;
		if (count == 1) {
			chainWords_.push_back(block);
			block = dynEdges_[incomingEdge(block, 0)].from;
			continue;
		}
		if (count == 0) {
			fail(f_, "%" + std::to_string(variable) + " is read before it is defined");
		}
		auto phi = newPhi(variable, block);
		reserveOps(phi, count);
		setDef(variable, block, phi);
		frames_.push_back(Frame {phi, block, 0, base});
		return NONE;
	}
	for (auto i = base; i < chainWords_.size(); ++i) {
		setDef(variable, chainWords_[i], value);
	}
	chainWords_.resize(base);
	return value;
}

Ref FunctionConverter::readVariable(uint32_t variable, uint32_t block) {
	const auto frameBase = frames_.size();
	if (Ref v = startRead(variable, block); v != NONE) {
		return v;
	}
	Ref delivered = NONE;
	while (frames_.size() > frameBase) {
		if (delivered != NONE) {
			auto& parent = frames_.back();
			pushOp(parent.phi, delivered);
			addPhiUser(delivered, parent.phi);
			++parent.next;
			delivered = NONE;
		}
		auto& f = frames_.back();
		const auto count = states_[f.block].incomingCount;
		if (f.next < count) {
			const auto from = dynEdges_[incomingEdge(f.block, f.next)].from;
			const auto var = phiOf(f.phi).variable;
			if (Ref v = startRead(var, from); v != NONE) {
				delivered = v;
			}
			continue;
		}
		const Frame done = f;
		frames_.pop_back();
		const auto var = phiOf(done.phi).variable;
		Ref value = tryRemoveTrivialPhi(done.phi);
		setDef(var, done.block, value);
		for (auto i = done.chain; i < chainWords_.size(); ++i) {
			setDef(var, chainWords_[i], value);
		}
		chainWords_.resize(done.chain);
		if (frames_.size() == frameBase) {
			return resolve(value);
		}
		delivered = value;
	}
	fail(f_, "unreachable");
}

Ref FunctionConverter::tryRemoveTrivialPhi(uint32_t phi) {
	phiWork_.clear();
	phiWork_.push_back(phi);
	Ref result = phi;
	bool first = true;
	while (!phiWork_.empty()) {
		auto p = phiWork_.back();
		phiWork_.pop_back();
		if (fwd_[p] != NONE || temps_[p].kind != Kind::Phi) {
			continue;
		}
		Ref same = NONE;
		bool trivial = true;
		for (auto op : opsOf(p)) {
			op = resolve(op);
			if (op == same || op == p) {
				continue;
			}
			if (same != NONE) {
				trivial = false;
				break;
			}
			same = op;
		}
		if (!trivial || same == NONE) {
			continue; // merges two values, or only ever sees itself
		}
		fwd_[p] = same;
		++phisForwarded_;
		++stats().removedPhis;
		if (first) {
			result = same;
		}
		const auto& from = phiOf(p);
		for (auto u = from.usersHead; u != NONE; u = phiUsers_[u].next) {
			if (phiUsers_[u].phi != p) {
				phiWork_.push_back(phiUsers_[u].phi);
			}
		}
		if (from.usersHead != NONE && isTemp(same) && temps_[same].kind == Kind::Phi) {
			// the users of `p` are users of `same` now; nobody asks for those of `p` again
			auto& to = phiOf(same);
			(to.usersHead == NONE ? to.usersHead : phiUsers_[to.usersTail].next) = from.usersHead;
			to.usersTail = from.usersTail;
		}
		first = false;
	}
	return resolve(result);
}

void FunctionConverter::addPhiOperands(uint32_t phi) {
	// the operands, one per incoming edge, in the order the edges were registered
	const auto block = temps_[phi].block;
	const auto variable = phiOf(phi).variable;
	const auto count = states_[block].incomingCount;
	reserveOps(phi, count);
	for (uint32_t i = 0; i < count; ++i) {
		auto from = dynEdges_[incomingEdge(block, i)].from;
		Ref v = readVariable(variable, from);
		pushOp(phi, v);
		addPhiUser(v, phi);
	}
	tryRemoveTrivialPhi(phi);
}

void FunctionConverter::seal(uint32_t block) {
	states_[block].sealed = true;
	auto phi = states_[block].incompleteHead;
	states_[block].incompleteHead = states_[block].incompleteTail = NONE;
	while (phi != NONE) {
		const auto next = phiOf(phi).nextIncomplete;
		addPhiOperands(phi);
		phi = next;
	}
}
