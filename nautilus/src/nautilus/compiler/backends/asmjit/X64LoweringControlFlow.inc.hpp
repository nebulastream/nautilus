// A part of X64NirLowering.cpp, which includes it in the middle of `Lowerer`: control flow.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- control flow -----------------------------------------------------------------------------------------

struct Copy {
	BaseReg dst;
	Ref src;
	BaseReg reg {};                  ///< read instead of the register of `src` when valid
	std::optional<uint64_t> bits {}; ///< the value of a constant `src` when it differs from the constant's bits
};

/// The copy of `src` into argument `k` of block `target`.
Copy edgeCopy(uint32_t target, uint32_t k, Ref src) {
	Copy copy {argRegOf(target, k), src};
	const uint32_t arg = F().blocks[target].first + k;
	if (const auto mode = F().extended[arg]; mode != 0 && src != arg) {
		// the register of a loop counter is kept extended: the start value is extended here
		const auto t = typeOfRef(arg);
		if (const auto c = constOf(src)) {
			copy.bits = extendBits(*c, bitsOf(t), mode == kSignExtended);
		} else if ((F().extended[src] & mode) == 0) {
			Gp wide = cc.newInt64();
			emitExtend(wide, regOf(src).as<Gp>(), t, mode == kSignExtended);
			copy.reg = wide;
		}
	}
	return copy;
}

/// Copies the arguments of an edge into the argument registers of `target`: a parallel copy, since an argument may
/// be an argument of the target itself.
void emitEdge(uint32_t target, std::span<const uint32_t> args) {
	std::vector<Copy> copies;
	copies.reserve(args.size());
	for (size_t i = 0; i < args.size(); ++i) {
		if (!isConstantArgument(target, i)) {
			copies.push_back(edgeCopy(target, static_cast<uint32_t>(i), args[i]));
		}
	}
	emitParallelCopy(std::move(copies));
}

void emitMoveRegs(const BaseReg& dst, const BaseReg& src) {
	if (dst.isGp()) {
		cc.mov(dst.as<Gp>(), src.as<Gp>());
	} else if (auto* extension = extensions_.ownerOf(dst)) {
		extension->move(dst, src);
	} else {
		cc.movaps(dst.as<Xmm>(), src.as<Xmm>());
	}
}

void emitParallelCopy(std::vector<Copy> copies) {
	struct Move {
		BaseReg dst;
		BaseReg src;
	};
	std::vector<Move> moves;
	std::vector<Copy> constants;
	for (auto& copy : copies) {
		if (!copy.reg.isValid() && constOf(copy.src).has_value()) {
			constants.push_back(copy);
		} else {
			const auto& src = copy.reg.isValid() ? copy.reg : regOf(copy.src);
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
		// a cycle: stash one destination in a temporary, the readers of it read the temporary
		for (size_t i = 0; i < moves.size(); ++i) {
			if (done[i]) {
				continue;
			}
			const BaseReg dst = moves[i].dst;
			auto* extension = extensions_.ownerOf(dst);
			BaseReg temp = dst.isGp()             ? BaseReg(cc.newInt64())
			               : extension != nullptr ? extension->newRegisterLike(dst)
			               : F().hasExtensions    ? BaseReg(cc.newXmm())
			                                      : BaseReg(cc.newXmmSd());
			emitMoveRegs(temp, dst);
			for (size_t j = 0; j < moves.size(); ++j) {
				if (!done[j] && moves[j].src.id() == dst.id()) {
					moves[j].src = temp;
				}
			}
			break;
		}
	}
	// constants last: nothing reads a destination any more
	for (const auto& copy : constants) {
		const auto bits = copy.bits.has_value() ? *copy.bits : *constOf(copy.src);
		if (copy.dst.isGp()) {
			cc.mov(copy.dst.as<Gp>(), Imm(static_cast<int64_t>(bits)));
			continue;
		}
		const auto t = typeOfRef(copy.src);
		const Xmm x = copy.dst.as<Xmm>();
		if (bits == 0) {
			cc.xorps(x, x);
		} else if (t == TypeId::F32) {
			cc.movss(x, floatConst(bits, t));
		} else {
			cc.movsd(x, floatConst(bits, t));
		}
	}
}

void lowerBr(const nir::Inst& inst) {
	auto& f = F();
	const uint32_t* list = m_.extra.data() + inst.c;
	const uint32_t target = f.resolved[inst.a];
	emitEdge(target, std::span<const uint32_t>(list + 1, list[0]));
	if (tryRotateLoop(target)) {
		return;
	}
	if (target != f.nextBlock) {
		cc.jmp(f.labels[target]);
	}
}

/// A loop's back edge normally jumps to the header, which tests the exit condition and branches into the body: two
/// jumps per iteration, one of them taken. When the header holds nothing but that test (a compare feeding its
/// `condbr`, no arguments on either edge), the test is repeated at the end of the back edge instead, jumping
/// straight into the body (taken) or out of the loop. The header still handles the first entry. The compare reads
/// the header's argument registers, which the edge's copies have just written.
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
	    f.useCount[cmpId] != 1 || !isOneCondition(cmp)) {
		return false;
	}
	const uint32_t* list = m_.extra.data() + br.c;
	const uint32_t trueBlock = f.resolved[br.b], trueArgc = list[1];
	if (trueArgc != 0) {
		return false;
	}
	const uint32_t falseBlock = f.resolved[list[2]], falseArgc = list[3];
	if (falseArgc != 0) {
		return false;
	}
	const auto cond = emitFlags(cmpId);
	cc.j(cond, f.labels[trueBlock]);
	cc.jmp(f.labels[falseBlock]);
	++rotatedLoops_;
	return true;
}

CondCode emitBranchCondition(uint32_t id, const nir::Inst& inst) {
	if (F().fusedCompare[id] != 0) {
		++fusedBranches_;
		return emitFlags(inst.a);
	}
	if (isFoldedLoad(inst.a)) {
		cc.cmp(takeLoad(inst.a), 0);
		return CondCode::kNotZero;
	}
	Gp c = gp(inst.a);
	cc.test(c.r8(), c.r8());
	return CondCode::kNotZero;
}

/// One side of an `if`: the block where it joins the other side, the arguments it passes there, and the block that
/// computes them, if there is one.
struct Arm {
	uint32_t join = nir::NONE;
	std::span<const uint32_t> args;
	uint32_t block = nir::NONE;
};

/// The side of an `if` that enters `target`; an arm of its own is a block that only this branch enters and that
/// does nothing but a few cheap integer operations. `budget` is what is left for them.
Arm armOf(uint32_t target, std::span<const uint32_t> args, uint32_t& budget) {
	auto& f = F();
	const Arm direct {f.resolved[target], args, nir::NONE};
	const auto& block = f.blocks[target];
	if (f.preds[target] != 1 || block.argCount != 0 || block.count - 1u > budget || target <= f.block ||
	    (block.flags & nir::BLOCK_LANDING_PAD) != 0) {
		return direct;
	}
	const auto& last = f.insts[block.first + block.count - 1];
	if (static_cast<N>(last.op) != N::Br) {
		return direct;
	}
	for (uint32_t i = block.first; i + 1 < block.first + block.count; ++i) {
		const auto& inst = f.insts[i];
		if (isComputedAhead(i)) {
			continue;
		}
		if (isFp(static_cast<TypeId>(inst.type))) {
			return direct;
		}
		switch (static_cast<N>(inst.op)) {
		case N::Add:
		case N::Sub:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
		case N::BNot:
		case N::PtrConst:
		case N::DataAddr:
		case N::BindAddr:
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
	budget -= block.count - 1u;
	const uint32_t* list = m_.extra.data() + last.c;
	return {f.resolved[last.a], std::span<const uint32_t>(list + 1, list[0]), target};
}

/// `if (c) x = x + 1;` and the like without a branch: the arms are computed ahead of the condition, and conditional
/// moves choose the values that they pass to the block where they join. A few cycles at most, where a branch on
/// data that does not repeat costs a misprediction every other time.
bool tryConvertIf(uint32_t id, const nir::Inst& inst, std::pair<uint32_t, std::span<const uint32_t>> onTrue,
                  std::pair<uint32_t, std::span<const uint32_t>> onFalse) {
	constexpr uint32_t MAX_OPERATIONS = 2, MAX_SELECTS = 2;
	auto& f = F();
	if (!ifConversion_) {
		return false;
	}
	// a branch that is known to go one way almost always is predicted
	const uint32_t probability = m_.extra[inst.c];
	if (probability != nir::NONE && (probability < (1u << 28) || probability > ~(1u << 28))) {
		return false;
	}
	uint32_t budget = MAX_OPERATIONS;
	const Arm yes = armOf(onTrue.first, onTrue.second, budget);
	const Arm no = armOf(onFalse.first, onFalse.second, budget);
	if (yes.join != no.join) {
		return false;
	}
	uint32_t selects = 0;
	for (size_t i = 0; i < yes.args.size(); ++i) {
		if (yes.args[i] != no.args[i] && !isConstantArgument(yes.join, i)) {
			const uint32_t arg = f.blocks[yes.join].first + static_cast<uint32_t>(i);
			const auto type = typeOfRef(yes.args[i]);
			if (++selects > MAX_SELECTS || isFp(type) || nir::isExtension(type) || f.extended[arg] != 0) {
				return false;
			}
		}
	}
	const uint32_t here = f.block;
	for (const Arm& arm : {yes, no}) {
		if (arm.block == nir::NONE) {
			continue;
		}
		f.threaded[arm.block] = 1; // lowered here, and never entered
		f.block = arm.block;
		f.speculating = true;
		const auto& block = f.blocks[arm.block];
		for (uint32_t k = 0; k + 1 < block.count; ++k) {
			if (!isComputedAhead(block.first + k)) {
				lowerInstruction(block.first + k);
			}
		}
		f.speculating = false;
		f.block = here;
	}
	std::array<Gp, MAX_SELECTS> chosen, other;
	std::array<std::optional<bool>, MAX_SELECTS> flags {}; ///< the choice is the condition or its negation
	std::array<unsigned, MAX_SELECTS> widths {};
	std::vector<Copy> copies;
	copies.reserve(yes.args.size());
	selects = 0;
	for (size_t i = 0; i < yes.args.size(); ++i) {
		if (isConstantArgument(yes.join, i)) {
			continue;
		}
		Copy copy = edgeCopy(yes.join, static_cast<uint32_t>(i), no.args[i]);
		if (yes.args[i] != no.args[i]) {
			chosen[selects] = cc.newInt64();
			flags[selects] = zeroOrOne(yes.args[i], no.args[i]);
			if (flags[selects].has_value()) {
				cc.xor_(chosen[selects].r32(), chosen[selects].r32());
			} else {
				other[selects] = gp(yes.args[i]);
				emitMove(AsmReg(chosen[selects]), no.args[i]);
			}
			widths[selects] = opBitsOf(typeOfRef(yes.args[i]));
			copy.src = yes.args[i];
			copy.reg = chosen[selects];
			++selects;
		}
		copies.push_back(copy);
	}
	if (selects != 0) {
		const auto cond = emitBranchCondition(id, inst);
		for (uint32_t k = 0; k < selects; ++k) {
			if (flags[k].has_value()) {
				cc.set(*flags[k] ? cond : negateCond(cond), chosen[k].r8());
				continue;
			}
			cc.cmov(cond, view(chosen[k], widths[k]), view(other[k], widths[k]));
		}
	}
	emitParallelCopy(std::move(copies));
	++convertedIfs_;
	f.nextBlock = blockAfter(here);
	if (tryRotateLoop(yes.join)) {
		return true;
	}
	if (yes.join != f.nextBlock) {
		cc.jmp(f.labels[yes.join]);
	}
	return true;
}

void lowerCondBr(uint32_t id, const nir::Inst& inst) {
	auto& f = F();
	const uint32_t* list = m_.extra.data() + inst.c;
	const uint32_t trueBlock = f.resolved[inst.b];
	const uint32_t trueArgc = list[1];
	const std::span<const uint32_t> trueArgs(list + 2, trueArgc);
	const uint32_t falseBlock = f.resolved[nir::condBrList(list).falseBlock()];
	const uint32_t falseArgc = nir::condBrList(list).falseArgc();
	const std::span<const uint32_t> falseArgs(list + 4 + trueArgc, falseArgc);

	if (const auto c = constOf(inst.a)) {
		// a constant condition is an unconditional edge
		const bool value = (*c & 1) != 0;
		emitEdge(value ? trueBlock : falseBlock, value ? trueArgs : falseArgs);
		const auto target = value ? trueBlock : falseBlock;
		if (target != f.nextBlock) {
			cc.jmp(f.labels[target]);
		}
		return;
	}
	if (tryConvertIf(id, inst, {inst.b, trueArgs}, {nir::condBrList(list).falseBlock(), falseArgs})) {
		return;
	}
	// (made only where it is needed: a label costs the register allocator a block)
	Label elsePath;
	if (trueArgc != 0 || falseArgc != 0) {
		elsePath = cc.newLabel();
	}
	CondCode cond;
	if (F().fusedCompare[id] != 0 && (F().fusedCompare[inst.a] & kSplit) != 0) {
		++fusedBranches_;
		const bool isAnd = static_cast<N>(F().insts[inst.a].op) == N::And;
		cond = emitSplitCondition(inst.a, !isAnd               ? f.labels[trueBlock]
		                                  : elsePath.isValid() ? elsePath
		                                                       : f.labels[falseBlock]);
	} else {
		cond = emitBranchCondition(id, inst);
	}

	if (trueArgc == 0 && falseArgc == 0) {
		if (trueBlock == f.nextBlock) {
			cc.j(negateCond(cond), f.labels[falseBlock]);
		} else {
			cc.j(cond, f.labels[trueBlock]);
			if (falseBlock != f.nextBlock) {
				cc.jmp(f.labels[falseBlock]);
			}
		}
		return;
	}
	// edges with arguments: the copies sit after the conditional jump, so they cannot disturb the flags
	cc.j(negateCond(cond), elsePath);
	emitEdge(trueBlock, trueArgs);
	cc.jmp(f.labels[trueBlock]);
	cc.bind(elsePath);
	emitEdge(falseBlock, falseArgs);
	if (falseBlock != f.nextBlock) {
		cc.jmp(f.labels[falseBlock]);
	}
}

void lowerRet(const nir::Inst& inst) {
	auto& f = F();
	if (f.inlined) {
		if (inst.a != nir::NONE) {
			const auto t = typeOfRef(inst.a);
			if (isFp(t)) {
				Xmm r = newXmm(t);
				emitMove(AsmReg(r), inst.a);
				f.inlineResult = AsmReg(r);
			} else {
				Gp r = cc.newInt64();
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
	const auto t = nir::typeOf(result);
	if (isFp(t)) {
		cc.ret(xmm(inst.a));
		return;
	}
	cc.ret(extendedForAbi(inst.a, result));
}

/// The register of integer value `ref` extended to the full register as the extension kind of `word` says, for
/// a value that crosses a native boundary (13 §4.5.1); the other types keep their register.
/// The bit pattern of constant `bits` of the type `word` as it crosses a native boundary.
static uint64_t abiBits(uint64_t bits, nir::TypeWord word) {
	const auto t = nir::typeOf(word);
	if (nir::extKindOf(word) == nir::ExtKind::Sext && bitsOf(t) < 64) {
		const unsigned w = bitsOf(t);
		bits = static_cast<uint64_t>(static_cast<int64_t>(bits << (64 - w)) >> (64 - w));
	}
	return bits;
}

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
	if (canReuse(ref) && (F().extended[ref] & (kind == nir::ExtKind::Sext ? kSignExtended : kZeroExtended)) != 0) {
		return g;
	}
	Gp e = cc.newInt64();
	emitExtend(e, g, t, kind == nir::ExtKind::Sext);
	return e;
}
