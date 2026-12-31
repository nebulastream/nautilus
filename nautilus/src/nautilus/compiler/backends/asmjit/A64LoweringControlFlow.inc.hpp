// A part of A64NirLowering.cpp, which includes it in the middle of `Lowerer`: control flow.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- control flow -----------------------------------------------------------------------------------------

/// A block and the arguments that a branch passes to it.
using Edge = std::pair<uint32_t, std::span<const uint32_t>>;

static constexpr uint32_t MAX_SELECTS = 2; ///< of the conditional moves for one `if`

struct Copy {
	Reg dst;
	Ref src;
	Reg reg {}; ///< read instead of the register of `src` when valid
};

void emitEdge(uint32_t target, std::span<const uint32_t> args) {
	std::vector<Copy> copies;
	copies.reserve(args.size());
	for (size_t i = 0; i < args.size(); ++i) {
		copies.push_back({argRegOf(target, static_cast<uint32_t>(i)), args[i]});
	}
	emitParallelCopy(std::move(copies));
}

void emitMoveRegs(const Reg& dst, const Reg& src) {
	if (dst.is_gp()) {
		cc.mov(dst.as<Gp>().x(), src.as<Gp>().x());
	} else if (auto* extension = extensions_.ownerOf(dst)) {
		extension->move(dst, src);
	} else {
		moveVec(dst.as<Vec>(), src.as<Vec>());
	}
}

void emitParallelCopy(std::vector<Copy> copies) {
	struct Move {
		Reg dst;
		Reg src;
	};
	std::vector<Move> moves;
	std::vector<Copy> constants;
	for (auto& copy : copies) {
		if (!copy.reg.is_valid() && constOf(copy.src).has_value()) {
			constants.push_back(copy);
		} else {
			const auto& src = copy.reg.is_valid() ? copy.reg : regOf(copy.src);
			if (src.id() != copy.dst.id()) {
				moves.push_back({copy.dst, src});
			}
		}
	}
	std::vector<char> done(moves.size(), 0);
	size_t remaining = moves.size();
	auto pendingReads = [&](uint32_t regId) {
		int n = 0;
		for (size_t i = 0; i < moves.size(); ++i) {
			if (!done[i] && moves[i].src.id() == regId) {
				++n;
			}
		}
		return n;
	};
	while (remaining > 0) {
		bool progressed = false;
		for (size_t i = 0; i < moves.size(); ++i) {
			if (done[i] || pendingReads(moves[i].dst.id()) != 0) {
				continue;
			}
			emitMoveRegs(moves[i].dst, moves[i].src);
			done[i] = 1;
			--remaining;
			progressed = true;
		}
		if (progressed) {
			continue;
		}
		for (size_t i = 0; i < moves.size(); ++i) {
			if (done[i]) {
				continue;
			}
			const Reg dst = moves[i].dst;
			auto* extension = extensions_.ownerOf(dst);
			Reg temp = dst.is_gp()            ? Reg(newInt64(cc))
			           : extension != nullptr ? extension->newRegisterLike(dst)
			           : dst.size() == 4      ? Reg(cc.new_vec_s())
			                                  : Reg(cc.new_vec_d());
			emitMoveRegs(temp, dst);
			for (size_t j = 0; j < moves.size(); ++j) {
				if (!done[j] && moves[j].src.id() == dst.id()) {
					moves[j].src = temp;
				}
			}
			break;
		}
	}
	for (const auto& copy : constants) {
		const auto bits = *constOf(copy.src);
		if (copy.dst.is_gp()) {
			cc.mov(copy.dst.as<Gp>().x(), Imm(bits));
		} else {
			loadFloatConst(copy.dst.as<Vec>(), bits, typeOfRef(copy.src));
		}
	}
}

void lowerBr(uint32_t id, const nir::Inst& inst) {
	auto& f = F();
	if (f.threading.isThreaded(f.blockOf[id], 0)) {
		lowerThreadedBr(id, inst);
		return;
	}
	const uint32_t* list = m_.extra.data() + inst.c;
	emitEdge(inst.a, std::span<const uint32_t>(list + 1, list[0]));
	emitJump(inst.a);
}

/// Finds the edges that need not enter the block they lead to; needs `f_` to be the function.
void threadBranches() {
	auto& f = F();
	f.threading.clear();
	if (!branchThreading_ || !branchFusion_) {
		return;
	}
	const auto mayPass = [&](uint32_t b) {
		return (f.blocks[b].flags & nir::BLOCK_LANDING_PAD) == 0 && f.invariants.at(b).empty();
	};
	const auto staysWhole = [&](uint32_t b) {
		const auto& block = f.blocks[b];
		const auto& inst = f.insts[block.first + block.count - 1];
		const uint32_t* list = m_.extra.data() + inst.c;
		f.block = b;
		Arm yes, no;
		return findArms(inst, {inst.b, std::span<const uint32_t>(list + 2, list[1])},
		                {nir::condBrList(list).falseBlock(), nir::condBrList(list).falseArgs()}, yes, no);
	};
	f.threading.find(
	    m_, f.insts, f.blocks, f.useCount, f.preds, mayPass, staysWhole, [&](Ref r) { return constOf(r); },
	    [&](uint32_t b) { f.converted[b] = 1; });
	f.block = 0;
}

/// A `br` past the blocks that only test what it passes to them, see BranchThreading.
void lowerThreadedBr(uint32_t id, const nir::Inst& inst) {
	auto& f = F();
	++threadedBranches_;
	const auto path = f.threading.follow(f.blockOf[id], 0);
	if (path.condition == nir::NONE) {
		emitExit(path.onTrue);
		emitJump(path.onTrue.target);
		return;
	}
	nir::Inst test = inst;
	test.a = path.condition;
	// (a register that is tested itself may be one that is written here; moves leave the flags alone)
	const Test holds = emitBranchCondition(id, test, path.writes.empty());
	emitParallelCopy(writesOf(path.writes));
	emitBranchToExits(holds, path.onTrue, path.onFalse);
}

std::vector<Copy> writesOf(std::span<const BranchThreading::Binding> writes) {
	std::vector<Copy> copies;
	copies.reserve(writes.size());
	for (const auto& [param, value] : writes) {
		const uint32_t block = F().blockOf[param];
		copies.push_back({argRegOf(block, param - F().blocks[block].first), value});
	}
	return copies;
}

/// The copies of an edge that is threaded.
void emitExit(const BranchThreading::Exit& exit) {
	auto copies = writesOf(exit.writes);
	for (size_t i = 0; i < exit.args.size(); ++i) {
		copies.push_back({argRegOf(exit.target, static_cast<uint32_t>(i)), exit.args[i]});
	}
	emitParallelCopy(std::move(copies));
}

void emitBranchToExits(const Test& test, const BranchThreading::Exit& onTrue, const BranchThreading::Exit& onFalse) {
	auto& f = F();
	if (onTrue.writes.empty() && onFalse.writes.empty()) {
		emitBranch(test, {onTrue.target, onTrue.args}, {onFalse.target, onFalse.args});
		return;
	}
	const Label elsePath = cc.new_label();
	emitBranchOn(test, false, elsePath);
	emitExit(onTrue);
	cc.b(f.labels[onTrue.target]);
	cc.bind(elsePath);
	emitExit(onFalse);
	if (onFalse.target != f.nextBlock) {
		cc.b(f.labels[onFalse.target]);
	}
}

void emitJump(uint32_t target) {
	auto& f = F();
	if (tryRotateLoop(target) || tryDuplicateTail(target)) {
		return;
	}
	if (target != f.nextBlock) {
		cc.b(f.labels[target]);
	}
}

/// See X64LoweringControlFlow.inc.hpp: the header's test repeated at the end of the back edge, unless the header was
/// lowered to conditional moves (`tryConvertIf`) and the blocks it branched to do not exist.
bool tryRotateLoop(uint32_t header) {
	auto& f = F();
	if (!branchFusion_ || !loopRotation_ || header >= f.block || f.inlined) {
		return false;
	}
	const auto& block = f.blocks[header];
	if (block.count < block.argCount + 2u) {
		return false;
	}
	const uint32_t cmpId = block.first + block.count - 2, brId = cmpId + 1;
	for (uint32_t i = block.first + block.argCount; i < cmpId; ++i) {
		if (!isComputedAhead(i) && f.fusedCompare[i] != kNotEmitted) { // (the compare emits its bit test)
			return false;
		}
	}
	const auto& cmp = f.insts[cmpId];
	const auto& br = f.insts[brId];
	if (static_cast<N>(cmp.op) != N::Cmp || static_cast<N>(br.op) != N::CondBr || br.a != cmpId ||
	    f.useCount[cmpId] != 1) {
		return false;
	}
	const uint32_t* list = m_.extra.data() + br.c;
	if (list[1] != 0 || list[3] != 0) {
		return false;
	}
	if (f.threading.empty()) {
		if (f.converted[br.b] != 0 || f.converted[list[2]] != 0) {
			return false;
		}
		emitBranchOn(emitCompare(cmp, true), true, f.labels[br.b]);
		cc.b(f.labels[list[2]]);
		++rotatedLoops_;
		return true;
	}
	return rotateThreadedLoop(header, cmpId, br);
}

/// The rest of `tryRotateLoop` for a function with threaded edges.
bool rotateThreadedLoop(uint32_t header, uint32_t cmpId, const nir::Inst& br) {
	auto& f = F();
	std::array<BranchThreading::Exit, 2> exits;
	exits[0].target = br.b;
	exits[1].target = nir::condBrList(m_.extra.data() + br.c).falseBlock();
	for (const uint32_t side : {0u, 1u}) {
		if (f.threading.isThreaded(header, side)) {
			exits[side] = f.threading.follow(header, side).onTrue;
		}
	}
	// a threaded edge may have copies: those of one side, mostly the one that leaves the loop, go behind the branch
	const auto copies = [](const auto& exit) {
		return !exit.writes.empty() || !exit.args.empty();
	};
	if ((copies(exits[0]) && copies(exits[1])) || f.converted[exits[0].target] != 0 ||
	    f.converted[exits[1].target] != 0) {
		return false;
	}
	const uint32_t jumps = copies(exits[0]) ? 1 : 0;
	emitBranchOn(emitCompare(f.insts[cmpId], true), jumps == 0, f.labels[exits[jumps].target]);
	emitExit(exits[1 - jumps]);
	cc.b(f.labels[exits[1 - jumps].target]);
	++rotatedLoops_;
	return true;
}

/// A diamond's arms both branch to the merge block, and only one of them can fall into it; the other pays a taken
/// branch, on top of the one that entered it. When the merge block is small and ends in an unconditional branch,
/// that arm lowers a copy of it instead. The copy writes the registers of the block's own lowering (a block that is
/// lowered twice defines its values into the same registers, and reuses none), so everything that follows sees what
/// it expects.
bool tryDuplicateTail(uint32_t target) {
	auto& f = F();
	if (!tailDuplication_ || f.duplicating || f.inlined || target <= f.block || target == f.nextBlock) {
		return false;
	}
	const auto& block = f.blocks[target];
	constexpr uint32_t maxTailOperations = 6;
	if (block.count <= block.argCount || block.count - block.argCount > maxTailOperations + 1 ||
	    !f.invariants.at(target).empty()) {
		return false;
	}
	const auto& last = f.insts[block.first + block.count - 1];
	if (static_cast<N>(last.op) != N::Br) {
		return false;
	}
	for (uint32_t k = block.argCount; k + 1 < block.count; ++k) {
		switch (static_cast<N>(f.insts[block.first + k].op)) {
		case N::Add:
		case N::Sub:
		case N::Mul:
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
		case N::Load:
		case N::Cast:
			break;
		default:
			return false;
		}
	}
	f.shared[target] = 1;
	f.duplicating = true;
	for (uint32_t k = block.argCount; k < block.count; ++k) {
		if (!isComputedAhead(block.first + k)) {
			lowerInstruction(block.first + k);
		}
	}
	f.duplicating = false;
	++duplicatedTails_;
	return true;
}

/// The condition of a branch; as flags only unless `allowZeroTest`.
Test emitBranchCondition(uint32_t id, const nir::Inst& inst, bool allowZeroTest) {
	if (F().fusedCompare[id] != 0) {
		++fusedBranches_;
		return emitCondition(inst.a, allowZeroTest);
	}
	Test test;
	if (allowZeroTest) {
		test.zeroReg = gp(inst.a).w();
		test.equalZero = false;
	} else {
		cc.cmp(gp(inst.a).w(), Imm(0));
		test.cond = CC::kNE;
	}
	return test;
}

/// One side of an `if`: the block where it joins the other side, the arguments it passes there, and the block that
/// computes them, if there is one.
struct Arm {
	uint32_t join = nir::NONE;
	std::span<const uint32_t> args;
	uint32_t block = nir::NONE;
	bool loads = false; ///< the block reads memory
};

/// The side of an `if` that enters `target`; an arm of its own is a block that only this branch enters and that
/// does nothing but a few cheap integer operations. `budget` is what is left for them.
Arm armOf(uint32_t target, std::span<const uint32_t> args, uint32_t& budget) {
	auto& f = F();
	const Arm direct {target, args, nir::NONE};
	const auto& block = f.blocks[target];
	// (an address takes up to three instructions that become part of one operand)
	constexpr uint32_t maxInstructions = 8;
	if (f.preds[target] != 1 || block.argCount != 0 || block.count - 1u > maxInstructions || target <= f.block ||
	    (block.flags & nir::BLOCK_LANDING_PAD) != 0) {
		return direct;
	}
	const auto& last = f.insts[block.first + block.count - 1];
	if (static_cast<N>(last.op) != N::Br || f.threading.isThreaded(target, 0)) {
		return direct;
	}
	uint32_t operations = 0;
	bool loads = false;
	for (uint32_t i = block.first; i + 1 < block.first + block.count; ++i) {
		const auto& inst = f.insts[i];
		if (isComputedAhead(i)) {
			continue;
		}
		if (isFp(static_cast<TypeId>(inst.type))) {
			return direct;
		}
		const bool inAddress =
		    f.useCount[i] > 0 && (f.addressUses[i] == f.useCount[i] || f.scaledUses[i] == f.useCount[i] ||
		                          (static_cast<N>(inst.op) == N::Cast && foldsIntoAddress(i, inst)));
		operations += inAddress ? 0 : 1;
		switch (static_cast<N>(inst.op)) {
		case N::Load:
			// One load, behind the condition (guardedOperand): free here, since it is what makes the branch
			// worth removing, and the result of a compare that read memory is seldom one that repeats.
			if (loads) {
				return direct;
			}
			loads = true;
			--operations;
			break;
		case N::Mul:
			// (a product takes three cycles, but waits for nothing that the loop carries; behind a load it is
			// `sum += price[i] * discount`, the body of a filtered aggregation)
			if (inAddress || loads || constOf(inst.b).has_value()) {
				break;
			}
			return direct;
		case N::Add:
		case N::Sub:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
		case N::BNot:
			break;
		case N::Cast:
			if (nir::castKind(inst.flags) <= nir::CastKind::Trunc) {
				break;
			}
			return direct;
		case N::Shl:
		case N::Shr:
			if (constOf(inst.b).has_value()) {
				break;
			}
			return direct;
		default:
			return direct;
		}
	}
	if (operations > budget) {
		return direct;
	}
	budget -= operations;
	const uint32_t* list = m_.extra.data() + last.c;
	return {last.a, std::span<const uint32_t>(list + 1, list[0]), target, loads};
}

/// An argument that one side of an `if` computes from the one that the other side passes: `base op amount`
/// against `base`, where 0 as the amount leaves `base` as it is.
struct ConditionalOp {
	uint32_t id = nir::NONE; ///< the operation; NONE if there is none
	Ref base = nir::NONE;
	Ref amount = nir::NONE;
	N op = N::Add;
	bool onTrue = false; ///< the side of the branch that computes it
	bool increment = false;

	bool isIncrement() const {
		return increment;
	}
};

ConditionalOp conditionalOpOf(const Arm& arm, Ref computed, Ref passed, bool onTrue) const {
	const auto& f = *f_;
	if (arm.block == nir::NONE || !nir::isValueRef(computed) || !nir::isValueRef(passed) ||
	    f.blockOf[computed] != arm.block || isComputedAhead(computed) || f.useCount[computed] != 1 ||
	    f.deferred[computed] != 0 || constOf(passed).has_value()) {
		return {};
	}
	const auto& inst = f.insts[computed];
	const auto t = static_cast<TypeId>(inst.type);
	const auto op = static_cast<N>(inst.op);
	if (isFp(t) || bitsOf(t) < 32 || typeOfRef(passed) != t) {
		return {};
	}
	Ref amount = nir::NONE;
	if (op == N::Add || op == N::BOr || op == N::BXor) {
		amount = inst.a == passed ? inst.b : inst.b == passed ? inst.a : nir::NONE;
	} else if (op == N::Sub && inst.a == passed) {
		amount = inst.b;
	}
	if (amount == nir::NONE || amount == passed) {
		return {};
	}
	const auto c = constOf(amount);
	return {computed, passed, amount, op, onTrue, op == N::Add && c.has_value() && *c == 1};
}

/// `if (c) x = x + 1;` and the like without a branch: the arms are computed ahead of the condition, and conditional
/// moves choose the values that they pass to the block where they join. A few cycles at most, where a branch on
/// data that does not repeat costs a misprediction every other time.
bool tryConvertIf(uint32_t id, const nir::Inst& inst, Edge onTrue, Edge onFalse) {
	auto& f = F();
	Arm yes, no;
	if (!findArms(inst, onTrue, onFalse, yes, no)) {
		return false;
	}
	// `if (c) s = s + x;`: one side passes `s op x` where the other passes `s`. Choosing between the two puts the
	// operation and the `csel` between one `s` and the next; choosing between `x` and 0 leaves the operation
	// alone there (and `x` = 1 is a `cinc`).
	std::array<ConditionalOp, MAX_SELECTS> conditional;
	uint32_t selects = 0;
	for (size_t i = 0; i < yes.args.size(); ++i) {
		if (yes.args[i] != no.args[i]) {
			conditional[selects] = conditionalOpOf(yes, yes.args[i], no.args[i], true);
			if (conditional[selects].id == nir::NONE) {
				conditional[selects] = conditionalOpOf(no, no.args[i], yes.args[i], false);
			}
			++selects;
		}
	}
	// A side that loads needs the condition before it. Nothing that a side may consist of changes the flags, so
	// they are still there for the choices after it.
	std::optional<CC> early;
	if (yes.loads || no.loads) {
		early = emitBranchCondition(id, inst, false).cond;
	}
	const uint32_t here = f.block;
	for (const bool onTrueSide : {true, false}) {
		const Arm& arm = onTrueSide ? yes : no;
		if (arm.block == nir::NONE) {
			continue;
		}
		f.converted[arm.block] = 1; // lowered here, and never entered
		f.block = arm.block;
		if (arm.loads) {
			guardedLoads_ = onTrueSide ? *early : arm::negate_cond(*early);
		}
		const auto& block = f.blocks[arm.block];
		for (uint32_t k = 0; k + 1 < block.count; ++k) {
			const uint32_t value = block.first + k;
			const bool isConditional = std::any_of(conditional.begin(), conditional.end(),
			                                       [&](const ConditionalOp& op) { return op.id == value; });
			if (!isComputedAhead(value) && !isConditional) {
				lowerInstruction(value);
			}
		}
		for (auto& op : conditional) {
			// an amount that has no register after all (it is part of an address, say): as before
			if (op.id != nir::NONE && f.blockOf[op.id] == arm.block && !constOf(op.amount).has_value() &&
			    !isExtendedIndexDeferred(op.amount) &&
			    !(nir::isValueRef(op.amount) && f.deferred[op.amount] == 0 && f.regs[op.amount].is_valid())) {
				lowerInstruction(op.id);
				op.id = nir::NONE;
			}
		}
		guardedLoads_.reset();
		f.block = here;
	}
	std::vector<Copy> copies;
	copies.reserve(yes.args.size());
	std::array<Gp, MAX_SELECTS> onTrueReg, onFalseReg, chosen;
	std::array<unsigned, MAX_SELECTS> widths {};
	selects = 0;
	for (size_t i = 0; i < yes.args.size(); ++i) {
		Copy copy {argRegOf(yes.join, static_cast<uint32_t>(i)), yes.args[i]};
		if (yes.args[i] != no.args[i]) {
			const auto& op = conditional[selects];
			if (op.id != nir::NONE) {
				onTrueReg[selects] = gp(op.base);
				if (!op.isIncrement()) {
					onFalseReg[selects] = gp(op.amount);
				}
			} else {
				onTrueReg[selects] = gpOrZero(yes.args[i]);
				onFalseReg[selects] = gpOrZero(no.args[i]);
			}
			chosen[selects] = newInt64(cc);
			widths[selects] = opBitsOf(typeOfRef(yes.args[i]));
			copy.reg = chosen[selects];
			++selects;
		}
		copies.push_back(copy);
	}
	if (selects != 0) {
		const CC holdsIf = early.has_value() ? *early : emitBranchCondition(id, inst, false).cond;
		const Imm holds(static_cast<uint32_t>(holdsIf));
		for (uint32_t k = 0; k < selects; ++k) {
			const auto& op = conditional[k];
			const Gp d = view(chosen[k], widths[k]);
			if (op.id == nir::NONE) {
				cc.csel(d, view(onTrueReg[k], widths[k]), view(onFalseReg[k], widths[k]), holds);
				continue;
			}
			const Gp base = view(onTrueReg[k], widths[k]);
			const CC applies = op.onTrue ? holdsIf : arm::negate_cond(holdsIf);
			if (op.isIncrement()) {
				cc.csinc(d, base, base, Imm(static_cast<uint32_t>(arm::negate_cond(applies))));
				continue;
			}
			// (none of these changes the flags)
			const Gp amount = view(newInt64(cc), widths[k]);
			cc.csel(amount, view(onFalseReg[k], widths[k]), view(Gp(xzr), widths[k]),
			        Imm(static_cast<uint32_t>(applies)));
			switch (op.op) {
			case N::Add:
				cc.add(d, base, amount);
				break;
			case N::Sub:
				cc.sub(d, base, amount);
				break;
			case N::BOr:
				cc.orr(d, base, amount);
				break;
			default:
				cc.eor(d, base, amount);
				break;
			}
		}
	}
	emitParallelCopy(std::move(copies));
	++convertedIfs_;
	f.nextBlock = blockAfter(here);
	if (tryRotateLoop(yes.join)) {
		return true;
	}
	if (yes.join != f.nextBlock) {
		cc.b(f.labels[yes.join]);
	}
	return true;
}

/// The sides of a branch that `tryConvertIf` can replace with conditional moves: false if there are none.
bool findArms(const nir::Inst& inst, Edge onTrue, Edge onFalse, Arm& yes, Arm& no) {
	constexpr uint32_t MAX_OPERATIONS = 2;
	if (!ifConversion_) {
		return false;
	}
	// a branch that is known to go one way almost always is predicted
	const uint32_t probability = m_.extra[inst.c];
	if (probability != nir::NONE && (probability < (1u << 28) || probability > ~(1u << 28))) {
		return false;
	}
	uint32_t budget = MAX_OPERATIONS;
	yes = armOf(onTrue.first, onTrue.second, budget);
	no = armOf(onFalse.first, onFalse.second, budget);
	if (yes.join != no.join) {
		return false;
	}
	uint32_t selects = 0;
	for (size_t i = 0; i < yes.args.size(); ++i) {
		if (yes.args[i] != no.args[i]) {
			const auto type = typeOfRef(yes.args[i]);
			if (++selects > MAX_SELECTS || isFp(type) || nir::isExtension(type)) {
				return false;
			}
		}
	}
	return true;
}

void lowerCondBr(uint32_t id, const nir::Inst& inst) {
	auto& f = F();
	const uint32_t* list = m_.extra.data() + inst.c;
	const uint32_t trueBlock = inst.b;
	const uint32_t trueArgc = list[1];
	const std::span<const uint32_t> trueArgs(list + 2, trueArgc);
	const uint32_t falseBlock = nir::condBrList(list).falseBlock();
	const uint32_t falseArgc = nir::condBrList(list).falseArgc();
	const std::span<const uint32_t> falseArgs(list + 4 + trueArgc, falseArgc);

	if (const auto c = constOf(inst.a)) {
		const bool value = (*c & 1) != 0;
		if (const uint32_t side = value ? 0 : 1; f.threading.isThreaded(f.blockOf[id], side)) {
			const auto exit = f.threading.follow(f.blockOf[id], side).onTrue;
			emitExit(exit);
			emitJump(exit.target);
			return;
		}
		emitEdge(value ? trueBlock : falseBlock, value ? trueArgs : falseArgs);
		const auto target = value ? trueBlock : falseBlock;
		if (target != f.nextBlock) {
			cc.b(f.labels[target]);
		}
		return;
	}
	if (f.threading.isThreaded(f.blockOf[id], 0) || f.threading.isThreaded(f.blockOf[id], 1)) {
		++threadedBranches_;
		const Test test = emitBranchCondition(id, inst, true);
		emitBranchToExits(test, f.threading.follow(f.blockOf[id], 0).onTrue,
		                  f.threading.follow(f.blockOf[id], 1).onTrue);
		return;
	}
	if (tryConvertIf(id, inst, {inst.b, trueArgs}, {falseBlock, falseArgs})) {
		return;
	}
	emitBranch(emitBranchCondition(id, inst, true), {trueBlock, trueArgs}, {falseBlock, falseArgs});
}

/// Branches to one of two blocks, with the copies of the edge.
void emitBranch(const Test& test, Edge onTrue, Edge onFalse) {
	auto& f = F();
	const auto [trueBlock, trueArgs] = onTrue;
	const auto [falseBlock, falseArgs] = onFalse;
	const size_t trueArgc = trueArgs.size(), falseArgc = falseArgs.size();
	if (trueArgc == 0 && falseArgc == 0) {
		if (trueBlock == f.nextBlock) {
			emitBranchOn(test, false, f.labels[falseBlock]);
		} else {
			emitBranchOn(test, true, f.labels[trueBlock]);
			if (falseBlock != f.nextBlock) {
				cc.b(f.labels[falseBlock]);
			}
		}
		return;
	}
	// edges with arguments: the copies follow the branch, and moves leave the flags alone
	Label elsePath = cc.new_label();
	emitBranchOn(test, false, elsePath);
	emitEdge(trueBlock, trueArgs);
	cc.b(f.labels[trueBlock]);
	cc.bind(elsePath);
	emitEdge(falseBlock, falseArgs);
	if (falseBlock != f.nextBlock) {
		cc.b(f.labels[falseBlock]);
	}
}

void lowerRet(const nir::Inst& inst) {
	auto& f = F();
	if (f.inlined) {
		if (inst.a != nir::NONE) {
			const auto t = typeOfRef(inst.a);
			if (isFp(t)) {
				Vec r = newVec(t);
				emitMove(AsmReg(r), inst.a);
				f.inlineResult = AsmReg(r);
			} else {
				Gp r = newInt64(cc);
				emitMove(AsmReg(r), inst.a);
				f.inlineResult = AsmReg(r);
			}
		}
		return;
	}
	if (inst.a == nir::NONE) {
		cc.ret();
		return;
	}
	const auto result = m_.signatures[m_.functions[f.index].signature].result;
	if (isFp(nir::typeOf(result))) {
		cc.ret(vec(inst.a));
		return;
	}
	cc.ret(extendedForAbi(inst.a, result));
}

/// The bit pattern of constant `bits` of the type `word` as it crosses a native boundary.
static uint64_t abiBits(uint64_t bits, nir::TypeWord word) {
	const auto t = nir::typeOf(word);
	if (nir::extKindOf(word) == nir::ExtKind::Sext && bitsOf(t) < 64) {
		const unsigned w = bitsOf(t);
		bits = static_cast<uint64_t>(static_cast<int64_t>(bits << (64 - w)) >> (64 - w));
	}
	return bits;
}

/// The register of integer value `ref` extended to the full register as the extension kind of `word` says, for a
/// value that crosses a native boundary (13 §4.5.1).
Gp extendedForAbi(Ref ref, nir::TypeWord word) {
	const auto t = nir::typeOf(word);
	const auto kind = nir::extKindOf(word);
	if (const auto c = constOf(ref)) {
		return gpConst(abiBits(*c, word));
	}
	Gp g = gp(ref);
	if (bitsOf(t) == 64 || (t == TypeId::I32 && kind == nir::ExtKind::None) || nir::isFloat(t)) {
		return g;
	}
	Gp e = newInt64(cc);
	const bool sign = kind == nir::ExtKind::Sext;
	switch (bitsOf(t)) {
	case 8:
		sign ? cc.sxtb(e.x(), g.w()) : cc.uxtb(e.w(), g.w());
		break;
	case 16:
		sign ? cc.sxth(e.x(), g.w()) : cc.uxth(e.w(), g.w());
		break;
	default:
		sign ? cc.sxtw(e.x(), g.w()) : cc.mov(e.w(), g.w());
		break;
	}
	return e;
}
