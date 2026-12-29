// A part of X64NirLowering.cpp, which includes it in the middle of `Lowerer`: what the lowering finds out about a
// function before it emits it, and loop counters. Not a header: it is compiled as part of that one file, so that the
// class keeps internal linkage.

// ---- analysis ---------------------------------------------------------------------------------------------

/// A block without arguments that holds nothing but a jump without arguments is skipped: branches go to the block that
/// it jumps to (`if (c) {...}` without else leaves such a block on the false edge).
void resolveJumps(Fn& f) const {
	f.resolved.resize(f.blocks.size());
	f.threaded.assign(f.blocks.size(), 0);
	const auto onlyJumps = [&](uint32_t b) {
		const auto& block = f.blocks[b];
		if (b == 0 || block.argCount != 0 || block.count != 1 || (block.flags & nir::BLOCK_LANDING_PAD) != 0) {
			return false;
		}
		const auto& only = f.insts[block.first];
		return static_cast<N>(only.op) == N::Br && m_.extra[only.c] == 0 && f.invariants.at(b).empty() &&
		       !f.threading.isThreaded(b, 0);
	};
	for (uint32_t b = 0; b < f.blocks.size(); ++b) {
		uint32_t target = b;
		for (int steps = 0; steps < 16 && onlyJumps(target); ++steps) {
			target = f.insts[f.blocks[target].first].a;
			if (steps == 15) {
				target = b; // a cycle of empty blocks: leave it alone
			}
		}
		f.resolved[b] = onlyJumps(target) ? b : target;
		f.threaded[b] = f.resolved[b] != b ? 1 : 0;
	}
}

void prepare(Fn& f, uint32_t function) {
	f.index = function;
	f.insts = m_.functionInsts(function);
	f.blocks = m_.functionBlocks(function);
	const auto n = f.insts.size();
	f.regs.assign(n, BaseReg());
	f.useCount.assign(n, 0);
	f.lastUse.assign(n, 0);
	f.blockOf.assign(n, 0);
	f.addressUses.assign(n, 0);
	f.scaledUses.assign(n, 0);
	f.deferred.assign(n, 0);
	f.constBits.assign(n, 0);
	f.fusedCompare.assign(n, 0);
	f.fusedLoad.assign(n, 0);
	f.extended.assign(n, 0);
	f.preds.assign(f.blocks.size(), 0);
	f.loopEnd.assign(f.blocks.size(), 0);
	f.loopOf.assign(f.blocks.size(), 0);
	f.counters.clear();
	f.conditions.clear();
	f.selects.clear();
	f.ranges.clear();
	f.labels.clear();
	f.cold.clear();
	f.hasAddressConstants = f.hasLoop = f.speculating = f.inlined = false;
	f.pendingChecks = f.block = 0;
	f.nextBlock = nir::NONE;
	f.exceptionFrame.reset();
	f.exitLabel.reset();
	f.inlineResult.reset();
	f.soleUser.assign(n, nir::NONE);
	f.foldRoot.assign(n, nir::NONE);
	const auto& record = m_.functions[function];
	nirbackend::checkStackSlots(m_.functionAllocas(function), "asmjit", maxStackSlotBytes<x86::Compiler>());
	f.allocas.assign(record.allocaCount, std::nullopt);
	for (uint32_t b = 0; b < f.blocks.size(); ++b) {
		for (uint32_t i = 0; i < f.blocks[b].count; ++i) {
			f.blockOf[f.blocks[b].first + i] = b;
		}
	}
	f.invariants.clear();
	if (invariantHoisting_) {
		f.invariants.find(m_, f.insts, f.blocks, f.blockOf);
		hoistedInvariants_ += static_cast<int64_t>(f.invariants.size());
	}
	f.threading.clear();
	resolveJumps(f);
	// per block, from the end: the operands that are not used again later in the block
	std::vector<uint32_t> seenIn(n, nir::NONE);
	for (uint32_t b = 0; b < f.blocks.size(); ++b) {
		const auto visit = [&](uint32_t id) {
			const auto& inst = f.insts[id];
			if (nir::isValueRef(inst.a) && inst.a < n && seenIn[inst.a] != b) {
				f.lastUse[id] |= 1;
			}
			if (nir::isValueRef(inst.b) && inst.b < n && seenIn[inst.b] != b) {
				f.lastUse[id] |= 2;
			}
			nir::forEachRef(inst, m_.extra.data(), nir::Level::SSA, [&](const uint32_t& ref) {
				if (nir::isValueRef(ref) && ref < n) {
					seenIn[ref] = b;
					f.lastUse[ref] |= f.blockOf[ref] != b ? kEscapes : 0;
					f.soleUser[ref] = ++f.useCount[ref] == 1 ? id : nir::NONE;
				}
			});
		};
		// (what is computed ahead of a loop comes right before the jump into it, which may be all of the block)
		const auto& block = f.blocks[b];
		const auto ahead = f.invariants.at(b);
		auto next = ahead.rbegin();
		for (uint32_t k = block.count; k > 0 || next != ahead.rend();) {
			uint32_t id = block.first + k - 1;
			if (k == block.count || next == ahead.rend()) {
				--k;
				if (f.invariants.contains(id, f.blocks, f.blockOf)) {
					continue;
				}
			} else {
				id = next->second;
				++next;
			}
			visit(id);
		}
	}
}

void countEdge(uint32_t from, uint32_t to) {
	auto& f = F();
	++f.preds[to];
	if (to <= f.blockOf[from]) {
		f.hasLoop = true;
		f.loopEnd[to] = std::max(f.loopEnd[to], f.blockOf[from]);
	}
}

/// The innermost loop of each block, from the branches back; headers come in order, so an inner loop overwrites.
void findLoops() {
	auto& f = F();
	if (!f.hasLoop) {
		return;
	}
	for (uint32_t header = 0; header < f.blocks.size(); ++header) {
		for (uint32_t b = header; f.loopEnd[header] != 0 && b <= f.loopEnd[header]; ++b) {
			f.loopOf[b] = header;
		}
	}
}

/// Whether the register of value `r` is (probably) needed after the current instruction, `lastInBlock` saying that
/// nothing else in the block reads it: another block does, or the next iteration if the value is from outside of
/// the loop.
bool livesOn(Ref r, bool lastInBlock) const {
	const auto& f = *f_;
	return !lastInBlock || (f.deferred[r] & kAlias) != 0 || f.speculating ||
	       (f.blockOf[r] == f.block ? (f.lastUse[r] & kEscapes) != 0 : f.blockOf[r] < f.loopOf[f.block]);
}

/// Whether operand `r` (bit `side` of `lastUse`) of `id` should give its place to the other one, `other`: `r` is
/// needed later and `other` dies here, so that its register can take the result of a commutative operation.
bool prefersOther(uint32_t id, Ref r, unsigned side, Ref other) const {
	return nir::isValueRef(r) && !canReuse(r) && canReuse(other) && livesOn(r, ((f_->lastUse[id] >> side) & 1) != 0);
}

/// Whether nothing reads the bits of value `r` above the lowest `bits`: its users compute with it and then truncate
/// the result, as C++ does with every sum of narrow integers.
bool onlyLowBitsUsed(Ref r, unsigned bits) const {
	constexpr int MAX_DEPTH = 8;
	for (int depth = 0; depth < MAX_DEPTH; ++depth) {
		const uint32_t user = f_->soleUser[r];
		if (user == nir::NONE) {
			return false;
		}
		const auto& u = f_->insts[user];
		switch (static_cast<N>(u.op)) {
		case N::Add:
		case N::Sub:
		case N::Mul:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
		case N::BNot:
			break;
		case N::Shl:
			if (u.b == r) {
				return false;
			}
			break;
		case N::Cast:
			return nir::castKind(u.flags) == nir::CastKind::Trunc && bitsOf(static_cast<TypeId>(u.type)) <= bits;
		default:
			return false;
		}
		r = user;
	}
	return false;
}

bool isOnlyStored(uint32_t id) const {
	const uint32_t user = f_->soleUser[id];
	return user != nir::NONE && static_cast<N>(f_->insts[user].op) == N::Store;
}

/// Marks `*p = *p op x`, where `id` is the operation: one instruction updates the memory in place. It does if
/// nothing in between writes to memory and nothing else reads the two values.
bool markUpdate(uint32_t id, const nir::Inst& inst, bool commutative) {
	auto& f = F();
	const uint32_t user = f.soleUser[id]; // (a store: isOnlyStored)
	const auto& store = f.insts[user];
	const auto t = static_cast<TypeId>(inst.type);
	if (!loadFolding_ || f.blockOf[user] != f.blockOf[id] || store.b != id || store.a == id || isFp(t) ||
	    t == TypeId::Bool) {
		return false;
	}
	constexpr uint32_t MAX_DISTANCE = 16;
	for (const Ref load : {inst.a, commutative ? inst.b : nir::NONE}) {
		if (!nir::isValueRef(load) || f.soleUser[load] != id || f.blockOf[load] != f.blockOf[id] ||
		    static_cast<N>(f.insts[load].op) != N::Load || f.insts[load].a != store.a || user - load > MAX_DISTANCE ||
		    writesMemoryBetween(load, user)) {
			continue;
		}
		f.deferred[load] |= kUpdate;
		f.deferred[id] |= kUpdate;
		f.deferred[user] |= kUpdate;
		return true;
	}
	return false;
}

/// Whether `r` is computed for `user` alone, in its block, and has not been folded into something else.
bool belongsTo(Ref r, uint32_t user) const {
	return nir::isValueRef(r) && f_->soleUser[r] == user && f_->blockOf[r] == f_->blockOf[user] &&
	       f_->deferred[r] == 0 && f_->fusedCompare[r] == 0;
}

/// Marks `(x << c) | (x >> (width - c))`, or with `^`, where the right shift is logical: hash functions rotate.
void markRotation(uint32_t id, const nir::Inst& inst) {
	auto& f = F();
	const auto t = static_cast<TypeId>(inst.type);
	if (!constFolding_ || (t != TypeId::I32 && t != TypeId::I64) || inst.a == inst.b || !belongsTo(inst.a, id) ||
	    !belongsTo(inst.b, id)) {
		return;
	}
	const auto &a = f.insts[inst.a], &b = f.insts[inst.b];
	const bool aIsLeft = static_cast<N>(a.op) == N::Shl;
	const auto &left = aIsLeft ? a : b, &right = aIsLeft ? b : a;
	if (static_cast<N>(left.op) != N::Shl || static_cast<N>(right.op) != N::Shr || !nir::hasUnsignedBit(right.flags) ||
	    left.a != right.a) {
		return;
	}
	const auto up = constOf(left.b), down = constOf(right.b);
	const unsigned bits = bitsOf(t);
	if (!up.has_value() || !down.has_value() || (*up & (bits - 1)) + (*down & (bits - 1)) != bits) {
		return;
	}
	f.fusedCompare[inst.a] = f.fusedCompare[inst.b] = kNotEmitted;
	f.fusedCompare[id] = kRotate;
}

bool writesMemoryBetween(uint32_t from, uint32_t to) const {
	for (uint32_t i = from + 1; i < to; ++i) {
		const auto op = static_cast<N>(f_->insts[i].op);
		if (op == N::Store || op == N::Call || op == N::CallIndirect || f_->insts[i].op >= nir::FIRST_EXTENSION_OP) {
			return true;
		}
	}
	return false;
}

/// Whether `r` is a sum that starts with a block argument, as `s` and `s + x` in `s = s + x + y * 2`. The next
/// iteration waits for it, and a `lea` with a scaled index takes two cycles where an `add` takes one, so the shift
/// is better off outside of this chain.
bool accumulates(Ref r) const {
	constexpr int MAX_DEPTH = 8;
	for (int depth = 0; nir::isValueRef(r) && depth < MAX_DEPTH; ++depth) {
		const auto& inst = f_->insts[r];
		const auto op = static_cast<N>(inst.op);
		if (op == N::BlockArg) {
			return f_->blockOf[r] != 0;
		}
		if (op != N::Add || f_->soleUser[r] == nir::NONE) {
			return false;
		}
		r = inst.a;
	}
	return false;
}

/// The value of an instruction that is a constant address, known before anything is lowered.
void deferAddressConstant(uint32_t id, const nir::Inst& inst) {
	uint64_t bits = 0;
	switch (static_cast<N>(inst.op)) {
	case N::BindAddr: {
		void* address = host_.bindingAddress ? host_.bindingAddress(m_, inst.a) : nullptr;
		if (address == nullptr) {
			throw RuntimeException("asmjit: the host supplies no address for binding #b" + std::to_string(inst.a));
		}
		bits = reinterpret_cast<uint64_t>(address);
		break;
	}
	case N::DataAddr:
		bits = reinterpret_cast<uint64_t>(m_.dataBytes.data() + m_.data.at(inst.a).byteOffset);
		break;
	default:
		bits =
		    reinterpret_cast<uint64_t>(inst.a == nir::NONE ? nullptr : nirbackend::resolvePointer(m_, inst.a, host_));
		break;
	}
	deferConstant(id, bits);
	F().hasAddressConstants = true;
}

/// Calls `visit(target, args)` for every edge of the function.
template <typename Visitor>
void forEachEdge(Visitor&& visit) const {
	for (const auto& block : f_->blocks) {
		const auto& last = f_->insts[block.first + block.count - 1];
		const uint32_t* list = m_.extra.data() + last.c;
		if (static_cast<N>(last.op) == N::Br) {
			visit(last.a, std::span<const uint32_t>(list + 1, list[0]));
		} else if (static_cast<N>(last.op) == N::CondBr) {
			const uint32_t argc = list[1];
			visit(last.b, std::span<const uint32_t>(list + 2, argc));
			visit(nir::condBrList(list).falseBlock(), nir::condBrList(list).falseArgs());
		}
	}
}

/// A pointer argument that every edge into its block passes the same address is that address. (`while (p !=
/// nullptr)` carries the null pointer around the loop: each `nullptr` of the source is an instruction of its own.)
void foldConstantArguments() {
	auto& f = F();
	if (!f.hasAddressConstants || f.blocks.size() < 2 || !constFolding_) {
		return;
	}
	constexpr uint8_t kSeen = 1, kVaries = 2;
	bool changed = true;
	for (int round = 0; changed && round < 3; ++round) { // an argument may be passed the argument of an outer loop
		changed = false;
		argumentState_.assign(f.insts.size(), 0);
		forEachEdge([&](uint32_t target, std::span<const uint32_t> args) {
			for (uint32_t k = 0; k < args.size(); ++k) {
				const uint32_t arg = f.blocks[target].first + k;
				if (static_cast<TypeId>(f.insts[arg].type) != TypeId::Ptr || args[k] == arg || f.deferred[arg] != 0) {
					continue;
				}
				const auto c = constOf(args[k]);
				if (!c.has_value() || (argumentState_[arg] == kSeen && f.constBits[arg] != *c)) {
					argumentState_[arg] = kVaries;
				} else if (argumentState_[arg] == 0) {
					argumentState_[arg] = kSeen;
					f.constBits[arg] = *c;
				}
			}
		});
		for (uint32_t b = 1; b < f.blocks.size(); ++b) {
			if ((f.blocks[b].flags & nir::BLOCK_LANDING_PAD) != 0) {
				continue; // entered by unwinding as well
			}
			for (uint32_t k = 0; k < f.blocks[b].argCount; ++k) {
				if (argumentState_[f.blocks[b].first + k] == kSeen) {
					deferConstant(f.blocks[b].first + k, f.constBits[f.blocks[b].first + k]);
					changed = true;
				}
			}
		}
	}
}
std::vector<uint8_t> argumentState_;

/// Whether block argument `k` of `target` is a constant, which no edge has to pass.
bool isConstantArgument(uint32_t target, size_t k) const {
	return (f_->deferred[f_->blocks[target].first + k] & kConstValue) != 0;
}

/// Counts the uses that fold into addresses, the edges of the blocks and the calls that may throw; needs `f_` to be
/// `f`, because matching an address reads constants.
void analyzeUses() {
	auto& f = F();
	for (uint32_t id = 0; id < f.insts.size(); ++id) {
		const auto& inst = f.insts[id];
		switch (static_cast<N>(inst.op)) {
		default:
			if (nir::isCoreOp(inst.op)) {
				break;
			}
			f.hasExtensions = true;
			if (!extensions_.operation(inst.op).accessesMemoryAtFirstOperand(inst.op)) {
				break;
			}
			[[fallthrough]];
		case N::Load:
		case N::Store:
			// (an address in another block only if it is a field, `p + 8`: it keeps one register alive, like the
			// sum)
			if (addressFusion_ && nir::isValueRef(inst.a) &&
			    (f.blockOf[inst.a] == f.blockOf[id] ||
			     (static_cast<N>(f.insts[inst.a].op) == N::Add && immFor(f.insts[inst.a].b, 64).has_value()))) {
				++f.addressUses[inst.a];
			}
			break;
		case N::Cast:
			if (nir::isIntegerExtension(nir::castKind(inst.flags)) && nir::isValueRef(inst.a) &&
			    f.blockOf[inst.a] != 0 && static_cast<N>(f.insts[inst.a].op) == N::BlockArg &&
			    bitsOf(typeOfRef(inst.a)) < 64 && typeOfRef(inst.a) != TypeId::Bool) {
				f.counters.push_back(inst.a);
			}
			if (nir::isIntegerExtension(nir::castKind(inst.flags)) && lazyNarrowing_ && nir::isValueRef(inst.a) &&
			    (nir::castKind(inst.flags) == nir::CastKind::Zext || typeOfRef(inst.a) != TypeId::Bool) &&
			    onlyLowBitsUsed(id, bitsOf(typeOfRef(inst.a)))) {
				f.deferred[id] |= kLowBits;
			}
			break;
		case N::Cmp:
		case N::And:
		case N::Or:
			f.conditions.push_back(id);
			break;
		case N::Select:
			if (isFp(static_cast<TypeId>(inst.type))) {
				f.selects.push_back(id);
			}
			break;
		case N::Br:
			countEdge(id, inst.a);
			break;
		case N::CondBr: {
			const uint32_t* list = m_.extra.data() + inst.c;
			countEdge(id, inst.b);
			countEdge(id, nir::condBrList(list).falseBlock());
			break;
		}
		case N::Call:
		case N::CallIndirect: {
			const uint32_t* list = m_.extra.data() + inst.c;
			f.pendingChecks += nir::callList(list).unwind() != nir::NO_UNWIND ? 1 : 0;
			break;
		}
		case N::PtrConst:
		case N::DataAddr:
		case N::BindAddr:
			deferAddressConstant(id, inst);
			break;
		case N::Sub:
			if (isOnlyStored(id)) {
				markUpdate(id, inst, false);
			}
			break;
		case N::BAnd:
		case N::BOr:
		case N::BXor:
			if (!(isOnlyStored(id) && markUpdate(id, inst, true)) && static_cast<N>(inst.op) != N::BAnd) {
				markRotation(id, inst);
			}
			break;
		case N::Add:
			if ((isOnlyStored(id) && markUpdate(id, inst, true)) || (!mayScale(inst.a) && !mayScale(inst.b))) {
				break;
			}
			if (const auto parts = matchAddress(id)) {
				// (in any block: the input of the index holds the same value wherever the index is defined, since
				// a block argument changes only on the way into its block, which leads through the index again)
				if (parts->scaledInput != nir::NONE &&
				    (static_cast<TypeId>(inst.type) == TypeId::Ptr || !accumulates(parts->base))) {
					++f.scaledUses[parts->offset];
				}
			}
			break;
		}
	}
	findLoops();
	foldConstantArguments();
}

// ---- loop counters ----------------------------------------------------------------------------------------
// `for (int32_t i = a; i < n; i = i + 1) x[i]` widens i in every iteration. The counter cannot wrap: `i + 1` is
// computed only where `i < n` holds. So the 64-bit register that counts it stays extended if it starts so, and the
// widening cast is the register itself.

/// The compare of `x` with something else that holds whenever `condition` does: the condition itself, or one of
/// those that an `and` joins.
uint32_t boundingCompare(Ref condition, uint32_t x) const {
	constexpr int MAX_DEPTH = 8;
	const auto& insts = f_->insts;
	const auto bounds = [&](Ref r) {
		if (!nir::isValueRef(r) || static_cast<N>(insts[r].op) != N::Cmp || insts[r].a == insts[r].b) {
			return false;
		}
		const unsigned predicate = insts[r].a == x   ? insts[r].flags & 7u
		                           : insts[r].b == x ? swapPredicate(insts[r].flags & 7u)
		                                             : 0u;
		return predicate == 2 || predicate == 3;
	};
	for (int depth = 0; nir::isValueRef(condition) && depth < MAX_DEPTH; ++depth) {
		if (bounds(condition)) {
			return condition;
		}
		if (static_cast<N>(insts[condition].op) != N::And) {
			return nir::NONE;
		}
		if (bounds(insts[condition].b)) {
			return insts[condition].b;
		}
		condition = insts[condition].a;
	}
	return nir::NONE;
}

/// Finds the counters among the block arguments that a widening cast reads and marks them, and their next values,
/// as extended; the edges that enter the loop extend the start value (emitEdge).
void analyzeCounters() {
	auto& f = F();
	// (an operation on a narrow value re-extends its register from 32 bits when lazy narrowing is off)
	if (f.counters.empty() || !counterWidening_ || !lazyNarrowing_) {
		return;
	}
	std::vector<ControlFlowEdge> edges;
	for (const uint32_t x : f.counters) {
		if (f.extended[x] != 0) {
			continue;
		}
		const uint32_t header = f.blockOf[x];
		const auto& block = f.blocks[header];
		const auto& branch = f.insts[block.first + block.count - 1];
		if (static_cast<N>(branch.op) != N::CondBr || !nir::isValueRef(branch.a)) {
			continue;
		}
		const uint32_t bounding = boundingCompare(branch.a, x);
		if (bounding == nir::NONE) {
			continue;
		}
		const auto& cmp = f.insts[bounding];
		const unsigned predicate = cmp.a == x ? cmp.flags & 7u : swapPredicate(cmp.flags & 7u);
		if (predicate != 2 && predicate != 3) {
			continue; // only `x < bound` and `x <= bound` keep `x + step` from wrapping
		}
		const bool isUnsigned = nir::cmpIsUnsigned(cmp.flags);
		const unsigned bits = bitsOf(typeOfRef(x));
		// the largest x inside the loop is the bound (minus one): unless the bound is constant, only `x < bound`
		// with a step of one stays in range
		const int64_t typeMax = static_cast<int64_t>((uint64_t {1} << (isUnsigned ? bits : bits - 1)) - 1);
		int64_t maxInLoop = predicate == 2 ? typeMax - 1 : typeMax;
		if (const auto bound = constOf(cmp.a == x ? cmp.b : cmp.a)) {
			maxInLoop = static_cast<int64_t>(extendBits(*bound, bits, !isUnsigned)) - (predicate == 2 ? 1 : 0);
		}
		const uint32_t trueBlock = branch.b;
		const uint32_t* list = m_.extra.data() + branch.c;
		if (nir::condBrList(list).falseBlock() == trueBlock) {
			continue;
		}
		if (edges.empty()) {
			edges = collectEdges(m_, f.insts, f.blocks);
		}
		const auto mode = isUnsigned ? kZeroExtended : kSignExtended;
		const uint32_t k = x - block.first;
		bool counts = false;
		for (auto e = firstEdgeTo(edges, header); e != edges.end() && e->to == header; ++e) {
			const Ref arg = e->args[k];
			if (!nir::isValueRef(arg) || arg == x) {
				continue;
			}
			const auto& inst = f.insts[arg];
			const auto step = static_cast<N>(inst.op) == N::Add && inst.a == x ? constOf(inst.b) : std::nullopt;
			if (!step.has_value()) {
				continue; // a start value: extended on its edge, whatever it is
			}
			const auto s = static_cast<int64_t>(extendBits(*step, bits, !isUnsigned));
			// (the add takes the step as an immediate that is sign-extended from the width)
			if (s <= 0 || s > static_cast<int64_t>((uint64_t {1} << (bits - 1)) - 1) || maxInLoop > typeMax - s ||
			    !onlyThrough(edges, header, trueBlock, f.blockOf[arg])) {
				continue; // extended on its edge as well
			}
			counts = true;
			f.extended[arg] = mode;
		}
		if (counts) {
			f.extended[x] = mode;
			++wideCounters_;
		}
	}
}

/// The low `bits` bits of `value`, sign- or zero-extended.
static uint64_t extendBits(uint64_t value, unsigned bits, bool sign) {
	if (bits >= 64) {
		return value;
	}
	value <<= 64 - bits;
	return sign ? static_cast<uint64_t>(static_cast<int64_t>(value) >> (64 - bits)) : value >> (64 - bits);
}

/// Extends the narrow value in `src` of type `t` to the 64-bit register `dst`.
void emitExtend(const Gp& dst, const Gp& src, TypeId t, bool sign) {
	switch (bitsOf(t)) {
	case 8:
		sign ? cc.movsx(dst.r64(), src.r8()) : cc.movzx(dst.r32(), src.r8());
		break;
	case 16:
		sign ? cc.movsx(dst.r64(), src.r16()) : cc.movzx(dst.r32(), src.r16());
		break;
	default:
		sign ? cc.movsxd(dst.r64(), src.r32()) : cc.mov(dst.r32(), src.r32());
		break;
	}
}

/// The types of the adds and multiplications that an address computes: 64-bit ones, and 32-bit ones as far as they
/// are values and not addresses (the upper half of the sum is garbage, as it is allowed to be).
static bool isScalable(TypeId t) {
	return t == TypeId::I64 || t == TypeId::I32;
}

/// Whether `scaledOf` can match, for a cheap way out.
bool mayScale(Ref r) const {
	if (!nir::isValueRef(r)) {
		return false;
	}
	const auto& inst = f_->insts[r];
	if (!isScalable(static_cast<TypeId>(inst.type))) {
		return false;
	}
	const auto isScale = [&](Ref k) {
		return nir::isConstRef(k) && addressScaleShift(m_.consts.record(k).bits).has_value();
	};
	const auto op = static_cast<N>(inst.op);
	return op == N::Shl || (op == N::Mul && (isScale(inst.b) || isScale(inst.a)));
}

std::optional<std::pair<Ref, uint32_t>> scaledOf(Ref candidate) {
	if (!nir::isValueRef(candidate)) {
		return std::nullopt;
	}
	const auto& c = F().insts[candidate];
	if (!isScalable(static_cast<TypeId>(c.type)) ||
	    (static_cast<N>(c.op) != N::Mul && static_cast<N>(c.op) != N::Shl)) {
		return std::nullopt;
	}
	if (static_cast<N>(c.op) == N::Mul) {
		for (int side = 0; side < 2; ++side) {
			const Ref x = side == 0 ? c.a : c.b, k = side == 0 ? c.b : c.a;
			const auto value = constOf(k);
			if (!value.has_value() || constOf(x).has_value()) {
				continue;
			}
			if (const auto shift = addressScaleShift(*value)) {
				return std::make_pair(x, *shift);
			}
		}
	} else if (static_cast<N>(c.op) == N::Shl) {
		const auto count = constOf(c.b);
		if (count.has_value() && *count <= 3 && !constOf(c.a).has_value()) {
			return std::make_pair(c.a, static_cast<uint32_t>(*count));
		}
	}
	return std::nullopt;
}

/// Structural match of the add `id` as an x86 address; nullopt when it is not a pointer or 64-bit add that fits.
std::optional<AddressParts> matchAddress(uint32_t id) {
	if (!addressFusion_) {
		return std::nullopt;
	}
	const auto& add = F().insts[id];
	const auto type = static_cast<TypeId>(add.type);
	if (type != TypeId::Ptr && !isScalable(type)) {
		return std::nullopt;
	}
	Ref base = add.a, offset = add.b;
	if (constOf(base).has_value() && constOf(offset).has_value()) {
		return std::nullopt;
	}
	AddressParts parts;
	if (const auto disp = immFor(offset, opBitsOf(type))) {
		parts.base = base;
		parts.disp = *disp;
		// an integer add of a doubled value and a constant is one `lea [x + x + disp]`
		if (type != TypeId::Ptr) {
			if (const auto scaled = scaledOf(base); scaled.has_value() && scaled->second == 1) {
				parts.base = nir::NONE;
				parts.offset = base;
				parts.scaledInput = scaled->first;
				parts.shift = 1;
			}
		}
		return parts;
	}
	// for an integer add either side may be the scaled one
	auto scaled = scaledOf(offset);
	if (type != TypeId::Ptr && !scaled.has_value()) {
		if (const auto baseScaled = scaledOf(base)) {
			std::swap(base, offset);
			scaled = baseScaled;
		}
	}
	parts.base = base;
	parts.offset = offset;
	if (scaled.has_value()) {
		parts.scaledInput = scaled->first;
		parts.shift = scaled->second;
	}
	return parts;
}

bool isAddressPartDeferred(Ref r) const {
	return nir::isValueRef(r) && (f_->deferred[r] & kAddressPart) != 0;
}
bool isScaledIndexDeferred(Ref r) const {
	return nir::isValueRef(r) && (f_->deferred[r] & kScaledIndex) != 0;
}

Mem memFromParts(const AddressParts& parts) {
	if (parts.base == nir::NONE) {
		// `x * 2 + disp`: the doubling as base and index when folded, otherwise the doubled value plus the
		// displacement
		if (isScaledIndexDeferred(parts.offset)) {
			auto x = gp(parts.scaledInput);
			return x86::ptr(x, x, 0, parts.disp);
		}
		return x86::ptr(gp(parts.offset), parts.disp);
	}
	auto base = gp(parts.base);
	if (parts.offset == nir::NONE) {
		return x86::ptr(base, parts.disp);
	}
	if (parts.scaledInput != nir::NONE && isScaledIndexDeferred(parts.offset)) {
		return x86::ptr(base, gp(parts.scaledInput), parts.shift, parts.disp);
	}
	return x86::ptr(base, gp(parts.offset), 0, parts.disp);
}

/// The memory operand for the address of a load or a store.
Mem memOperand(Ref address, uint32_t size) {
	Mem mem;
	if (isAddressPartDeferred(address)) {
		mem = memFromParts(*matchAddress(address));
		++fusedAddresses_;
	} else {
		mem = x86::ptr(gp(address));
	}
	mem.setSize(size);
	return mem;
}
