// A part of TBCNirLowering.cpp, which includes it in the middle of `Lowering`: control flow and if-conversion.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- control flow -----------------------------------------------------------------------------------------

struct Move {
	uint16_t to, from;
	Extension extension = Extension::None;
};
using Moves = std::vector<Move>;

/// The moves that pass the arguments of an edge to the parameter registers of `target`. A coalesced argument is
/// already there, and a parameter that nobody reads gets none. The start value of a counter is extended.
Moves edgeMoves(uint32_t target, std::span<const uint32_t> args) {
	Moves moves;
	for (size_t i = 0; i < args.size(); ++i) {
		const uint32_t parameter = blocks_[target].first + static_cast<uint32_t>(i);
		if (uses_.useCount(parameter) == 0) {
			continue;
		}
		const uint16_t dst = parameterRegister(target, i);
		const uint16_t src = reg(args[i]);
		const auto extension = extensionOnEdge(parameter, args[i]);
		if (dst != src || extension != Extension::None) {
			moves.push_back({dst, src, extension});
		}
	}
	return moves;
}

void emitMove(const Move& move) {
	if (move.extension == Extension::None) {
		emitMove(move.to, move.from);
	} else {
		emit(move.extension == Extension::Sign ? Op::CAST_i32_i64 : Op::CAST_ui32_i64, move.to, move.from);
	}
}

/// Emits the moves of an edge: a parallel copy, since an argument may be a parameter of the target itself. A move
/// is safe once no other pending move reads its destination.
void emitParallelCopy(Moves pairs) {
	if (pairs.size() > 16) {
		return emitLargeParallelCopy(pairs);
	}
	// most edges have few moves, so they are searched
	size_t remaining = pairs.size();
	while (remaining > 0) {
		bool progressed = false;
		for (size_t i = 0; i < remaining;) {
			bool read = false;
			for (size_t j = 0; j < remaining && !read; ++j) {
				read = j != i && pairs[j].from == pairs[i].to;
			}
			if (read) {
				++i;
				continue;
			}
			emitMove(pairs[i]);
			pairs[i] = pairs[--remaining];
			progressed = true;
		}
		if (!progressed) {
			// only cycles are left: stash one destination in a temporary
			const uint16_t dst = pairs[0].to;
			const uint16_t temp = newRegister();
			emitMove(temp, dst);
			for (size_t j = 0; j < remaining; ++j) {
				if (pairs[j].from == dst) {
					pairs[j].from = temp;
				}
			}
		}
	}
}

/// The same in linear time: a move becomes safe when the last one that reads its destination is emitted.
void emitLargeParallelCopy(Moves& pairs) {
	constexpr uint32_t kEmitted = kUnbound;
	std::unordered_map<uint16_t, uint32_t> writer; // the move that writes a register
	writer.reserve(pairs.size());
	for (uint32_t i = 0; i < pairs.size(); ++i) {
		writer.emplace(pairs[i].to, i);
	}
	std::vector<uint32_t> readers(pairs.size(), 0); // by move: how many pending ones read its destination
	const auto written = [&](const Move& move) {    // the move that writes what this one reads
		const auto found = writer.find(move.from);
		return found == writer.end() || &pairs[found->second] == &move ? kUnbound : found->second;
	};
	for (const auto& move : pairs) {
		if (const auto i = written(move); i != kUnbound) {
			++readers[i];
		}
	}
	// Emits a move and those that only waited for it.
	const auto emitFrom = [&](uint32_t i) {
		while (i != kUnbound && readers[i] == 0) {
			readers[i] = kEmitted;
			emitMove(pairs[i]);
			i = written(pairs[i]);
			if (i != kUnbound) {
				--readers[i];
			}
		}
	};
	for (uint32_t i = 0; i < pairs.size(); ++i) {
		emitFrom(i);
	}
	// Only cycles are left, in which one move reads each destination: stash one destination in a temporary.
	for (uint32_t i = 0; i < pairs.size(); ++i) {
		if (readers[i] == kEmitted) {
			continue;
		}
		const uint16_t temp = newRegister();
		emitMove(temp, pairs[i].to);
		uint32_t last = i; // the move that reads it
		for (uint32_t next = written(pairs[last]); next != i; next = written(pairs[last])) {
			last = next;
		}
		readers[i] = 0;
		// (looked up before the last move changes: it ends the chain that starts here)
		pairs[last].from = temp;
		emitFrom(i);
	}
}

/// Finds the blocks that only branch on to another one without a move (empty arms, critical edges whose arguments
/// are coalesced). Jumps to such a block go to where it leads, so nothing is emitted for it.
void threadBlocks() {
	const auto count = static_cast<uint32_t>(blocks_.size());
	auto forwardsTo = [&](uint32_t b) {
		const auto& block = blocks_[b];
		const nir::Inst& inst = insts_[block.first + block.argCount];
		if (b == 0 || static_cast<N>(inst.op) != N::Br || !invariants_.at(b).empty()) {
			return b;
		}
		const uint32_t* list = m_.extra.data() + inst.c;
		for (uint32_t i = 0; i < list[0]; ++i) {
			const uint32_t parameter = blocks_[inst.a].first + i;
			const nir::Ref value = aliased(list[1 + i]);
			if (uses_.useCount(parameter) != 0 && (!nir::isValueRef(value) || values_[value].folded ||
			                                       values_[value].classRoot != values_[parameter].classRoot ||
			                                       extensionOnEdge(parameter, list[1 + i]) != Extension::None)) {
				return b;
			}
		}
		return inst.a;
	};
	threaded_.resize(count);
	elided_.assign(count, 1);
	for (uint32_t b = 0; b < count; ++b) {
		uint32_t target = b;
		for (int hops = 0; hops < 8; ++hops) { // bounded: an endless loop may consist of such blocks only
			const uint32_t next = forwardsTo(target);
			if (next == target) {
				break;
			}
			target = next;
		}
		threaded_[b] = target;
	}
	elided_[0] = 0;
	for (const auto target : threaded_) {
		elided_[target] = 0;
	}
	for (uint32_t b = 0; b < count; ++b) {
		elided_[b] |= ifRole_[b] == IfRole::Arm;
	}
}

/// The label of the code that runs when `block` is entered.
uint32_t labelOf(uint32_t block) const {
	return blockLabel_[threaded_.at(block)];
}

/// Continues at `target` after the moves of the edge: falls through, or jumps. A block that does nothing but branch
/// on a condition, such as the header of a counted loop, is repeated here instead of jumped to, which
/// saves the jump in every iteration.
void continueAt(uint32_t target) {
	target = threaded_[target];
	if (target == nextBlock_) {
		return;
	}
	const auto& block = blocks_[target];
	const uint32_t last = block.first + block.count - 1;
	const nir::Inst& terminator = insts_[last];
	constexpr uint32_t kMaxOperations = 6;
	const uint32_t body = block.first + block.argCount;
	const auto emitsNothing = [&](uint32_t id) {
		return values_[id].folded || isHoisted(id);
	};
	if (static_cast<N>(terminator.op) == N::CondBr && ifRole_[target] == IfRole::None &&
	    last - body <= kMaxOperations && m_.extra[terminator.c + 1] == 0 && m_.extra[terminator.c + 3] == 0 &&
	    std::ranges::all_of(std::views::iota(body, last), emitsNothing)) {
		lowerCondBr(terminator);
		return;
	}
	jump(blockLabel_[target]);
}

// ---- if-conversion ----------------------------------------------------------------------------------------

/// One side of an `if`: the block where it joins the other side, the arguments it passes there, and the block that
/// computes them, if there is one.
struct Arm {
	uint32_t join;
	std::span<const uint32_t> args;
	uint32_t block = nir::NONE;
};

/// The side of the `if` at the end of `from` that enters `target`. An arm of its own is a block that only this
/// branch enters and that does nothing but a few cheap operations without a side effect; `budget` is what is left
/// for them.
Arm armOf(uint32_t from, uint32_t target, std::span<const uint32_t> args, uint32_t& budget) const {
	const Arm direct {target, args};
	const auto& block = blocks_[target];
	if (predecessors_[target] != 1 || block.argCount != 0 || block.count - 1u > budget || target <= from ||
	    (block.flags & nir::BLOCK_LANDING_PAD) != 0) {
		return direct;
	}
	const nir::Inst& last = insts_[block.first + block.count - 1];
	if (static_cast<N>(last.op) != N::Br) {
		return direct;
	}
	for (uint32_t i = block.first; i + 1 < block.first + block.count; ++i) {
		switch (static_cast<N>(insts_[i].op)) {
		case N::Add:
		case N::Sub:
		case N::Mul:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
		case N::BNot:
		case N::Shl:
		case N::Shr:
		case N::Cast:
			break;
		default:
			return direct;
		}
	}
	budget -= block.count - 1u;
	const uint32_t* list = m_.extra.data() + last.c;
	return {last.a, std::span<const uint32_t>(list + 1, list[0]), target};
}

/// The arms of the `if` that ends block `b` if it is worth converting: `if (c) x = x + 1;` and the like, whose arms
/// are computed ahead of the condition, which then selects the values that they pass to the block where they join.
/// That takes about as long as a predicted branch, while one on data that does not repeat is mispredicted every
/// other time.
std::optional<std::array<Arm, 2>> convertibleArms(uint32_t b) const {
	constexpr uint32_t kMaxOperations = 2, kMaxSelects = 2;
	const nir::Inst& inst = insts_[blocks_[b].first + blocks_[b].count - 1];
	if (static_cast<N>(inst.op) != N::CondBr || nir::isConstRef(inst.a)) {
		return std::nullopt;
	}
	const uint32_t* list = m_.extra.data() + inst.c;
	// a branch that is known to go one way almost always is predicted
	if (const uint32_t probability = list[0];
	    probability != nir::NONE && (probability < (1u << 28) || probability > ~(1u << 28))) {
		return std::nullopt;
	}
	const uint32_t trueArgc = list[1];
	uint32_t budget = kMaxOperations;
	const Arm yes = armOf(b, inst.b, std::span<const uint32_t>(list + 2, trueArgc), budget);
	const Arm no = armOf(b, nir::condBrList(list).falseBlock(), nir::condBrList(list).falseArgs(), budget);
	if (yes.join != no.join) {
		return std::nullopt;
	}
	uint32_t selects = 0;
	for (uint32_t i = 0; i < yes.args.size(); ++i) {
		if (yes.args[i] != no.args[i] && uses_.useCount(blocks_[yes.join].first + i) != 0 &&
		    (++selects > kMaxSelects || nir::isFloat(typeOfRef(yes.args[i])))) {
			return std::nullopt;
		}
	}
	return std::array {yes, no};
}

void findIfs() {
	const auto count = static_cast<uint32_t>(blocks_.size());
	ifRole_.assign(count, IfRole::None);
	if (count < 3) {
		return;
	}
	predecessors_.assign(count, 0);
	const auto enter = [&](uint32_t target) {
		predecessors_[target] = static_cast<uint8_t>(std::min(predecessors_[target] + 1, 2));
	};
	for (const auto& block : blocks_) {
		const nir::Inst& last = insts_[block.first + block.count - 1];
		if (static_cast<N>(last.op) == N::Br) {
			enter(last.a);
		} else if (static_cast<N>(last.op) == N::CondBr) {
			const uint32_t* list = m_.extra.data() + last.c;
			enter(last.b);
			enter(nir::condBrList(list).falseBlock());
		}
	}
	for (uint32_t b = 0; b < count; ++b) {
		if (const auto arms = convertibleArms(b)) {
			ifRole_[b] = IfRole::Branches;
			for (const Arm& arm : *arms) {
				if (arm.block != nir::NONE) {
					ifRole_[arm.block] = IfRole::Arm;
				}
			}
		}
	}
}

/// A value that a converted `if` passes to its join block: one that it selects, or the same one either way.
struct Assignment {
	uint16_t dst, ifTrue, ifFalse;
	bool selects;
};

void lowerConvertedIf(uint32_t b, const nir::Inst& inst) {
	const auto [yes, no] = *convertibleArms(b);
	for (const Arm& arm : {yes, no}) {
		if (arm.block == nir::NONE) {
			continue;
		}
		const auto& block = blocks_[arm.block];
		for (uint32_t id = block.first; id + 1 < block.first + block.count; ++id) {
			if (!values_[id].folded && !isHoisted(id)) {
				lowerInstruction(id);
				releaseAfter(id);
			}
		}
	}
	const bool fused = values_[inst.a].folded;
	const auto comparison = fused ? emitComparison(inst.a) : Comparison {};
	const uint16_t l = fused ? comparison.l : reg(inst.a);
	const uint16_t r = fused ? comparison.r : l;
	const auto emitSelect = [&](uint16_t dst, uint16_t ifTrue, uint16_t ifFalse) {
		if (fused) {
			emit(fusedOp(comparison, false, Op::SELECT_EQ_i32), dst, l, r);
			emit(Op::TRAP, ifTrue, ifFalse);
		} else {
			emit(Op::SELECT, dst, l, ifTrue);
			emit(Op::TRAP, ifFalse);
		}
	};

	std::vector<Assignment> pending;
	for (uint32_t i = 0; i < yes.args.size(); ++i) {
		if (uses_.useCount(blocks_[yes.join].first + i) == 0) {
			continue;
		}
		const Assignment next {parameterRegister(yes.join, i), reg(yes.args[i]), reg(no.args[i]),
		                       yes.args[i] != no.args[i]};
		if (next.selects || next.dst != next.ifTrue) {
			pending.push_back(next);
		}
	}
	// the parameters are written one after the other, each when no other assignment reads it anymore
	Moves last;
	while (!pending.empty()) {
		const auto isRead = [&](const Assignment& a) {
			return std::ranges::any_of(pending, [&](const Assignment& other) {
				return &other != &a && (other.ifTrue == a.dst || other.ifFalse == a.dst ||
				                        (other.selects && (l == a.dst || r == a.dst)));
			});
		};
		auto next = std::ranges::find_if_not(pending, isRead);
		uint16_t dst;
		if (next == pending.end()) {
			next = pending.begin(); // a cycle: through a temporary
			dst = newRegister();
			last.push_back({next->dst, dst});
		} else {
			dst = next->dst;
		}
		next->selects ? emitSelect(dst, next->ifTrue, next->ifFalse) : emitMove(dst, next->ifTrue);
		pending.erase(next);
	}
	for (const auto& move : last) {
		emitMove(move.to, move.from);
	}
	for (const Arm& arm : {yes, no}) {
		if (arm.block != nir::NONE) {
			releaseOperands(blocks_[arm.block].first + blocks_[arm.block].count - 1);
		}
	}
	continueAt(yes.join);
}

void lowerCondBr(const nir::Inst& inst) {
	const uint32_t* list = m_.extra.data() + inst.c;
	const uint32_t trueArgc = list[1];
	const uint32_t falseBlock = nir::condBrList(list).falseBlock();
	const uint32_t falseArgc = nir::condBrList(list).falseArgc();
	Moves trueMoves = edgeMoves(inst.b, std::span<const uint32_t>(list + 2, trueArgc));
	Moves falseMoves = edgeMoves(falseBlock, std::span<const uint32_t>(list + 4 + trueArgc, falseArgc));
	const uint32_t trueTarget = threaded_[inst.b], falseTarget = threaded_[falseBlock];

	// Only the edge that is not jumped to can carry moves in place. The branch can be taken on the opposite
	// condition, so either edge can be that one; prefer the edge with moves, then the one that falls through.
	if (falseMoves.empty() && (!trueMoves.empty() || (trueTarget == nextBlock_ && falseTarget != nextBlock_))) {
		const bool fused =
		    branchOn(inst.a, false, blockLabel_[falseTarget], trueMoves.empty() ? blockLabel_[trueTarget] : kUnbound);
		const auto branchEnd = out_.code.size();
		emitParallelCopy(std::move(trueMoves));
		if (trueTarget != nextBlock_) {
			jumpAfterBranch(blockLabel_[trueTarget], fused, branchEnd);
		}
		return;
	}
	// moves on both edges: those of the true edge go to a stub after the function body
	const auto label = trueMoves.empty() ? blockLabel_[trueTarget] : newLabel();
	const bool fused = branchOn(inst.a, true, label, falseMoves.empty() ? blockLabel_[falseTarget] : kUnbound);
	const auto branchEnd = out_.code.size();
	emitParallelCopy(std::move(falseMoves));
	if (falseTarget != nextBlock_) {
		jumpAfterBranch(blockLabel_[falseTarget], fused, branchEnd);
	}
	if (!trueMoves.empty()) {
		cold_.push_back([this, label, moves = std::move(trueMoves), trueTarget]() mutable {
			bind(label);
			emitParallelCopy(std::move(moves));
			jump(blockLabel_[trueTarget]);
		});
	}
}

void emitColdCode() {
	out_.coldStart = static_cast<uint32_t>(out_.code.size());
	// a cold block may add more cold blocks only through newLabel, never through cold_
	for (size_t i = 0; i < cold_.size(); ++i) {
		cold_[i]();
	}
	if (program_.recordSources) {
		out_.nirInst.resize(out_.code.size(), nir::NONE);
	}
}
