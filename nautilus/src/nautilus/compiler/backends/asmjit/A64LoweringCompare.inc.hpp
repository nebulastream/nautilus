// A part of A64NirLowering.cpp, which includes it in the middle of `Lowerer`: compare and select.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- compare and select -----------------------------------------------------------------------------------

static CC integerCondition(unsigned predicate, bool isUnsigned) {
	switch (predicate) {
	case 0:
		return CC::kEQ;
	case 1:
		return CC::kNE;
	case 2:
		return isUnsigned ? CC::kLO : CC::kLT;
	case 3:
		return isUnsigned ? CC::kLS : CC::kLE;
	case 4:
		return isUnsigned ? CC::kHI : CC::kGT;
	case 5:
		return isUnsigned ? CC::kHS : CC::kGE;
	default:
		throw RuntimeException("asmjit: an invalid compare predicate");
	}
}

static unsigned swapPredicate(unsigned p) {
	switch (p) {
	case 2:
		return 4;
	case 3:
		return 5;
	case 4:
		return 2;
	case 5:
		return 3;
	default:
		return p;
	}
}

/// Flags (NZCV) under which `cond` holds, or does not.
static uint32_t flagsFor(CC cond, bool holds) {
	constexpr uint32_t N = 8, Z = 4, C = 2;
	switch (cond) {
	case CC::kEQ:
	case CC::kLE:
		return holds ? Z : 0;
	case CC::kNE:
	case CC::kGT:
		return holds ? 0 : Z;
	case CC::kHS:
	case CC::kHI:
		return holds ? C : 0;
	case CC::kLO:
	case CC::kLS:
		return holds ? 0 : C;
	case CC::kLT:
	case CC::kMI:
		return holds ? N : 0;
	case CC::kGE:
		return holds ? 0 : N;
	default:
		throw RuntimeException("asmjit: a condition that no compare has");
	}
}

/// The last two operands of a conditional compare whose own condition is `cond`. It compares where the compares
/// before it leave the result open; where they decide it, it sets flags under which `cond` says so.
static std::pair<Imm, Imm> chainOperands(const Chained& chained, CC cond) {
	const CC compareIf = chained.isAnd ? chained.holdsIf : arm::negate_cond(chained.holdsIf);
	return {Imm(flagsFor(cond, !chained.isAnd)), Imm(static_cast<uint32_t>(compareIf))};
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

/// The `and` of the bit test that the compare `cmp` emits (markBitTest), or NONE.
Ref bitTestOf(const nir::Inst& cmp) const {
	for (const Ref r : {cmp.a, cmp.b}) {
		if (nir::isValueRef(r) && f_->fusedCompare[r] == kNotEmitted && static_cast<N>(f_->insts[r].op) == N::BAnd) {
			return r;
		}
	}
	return nir::NONE;
}

/// Marks `(x & m) != 0`, `== 0` and, for a single bit, `== m`: the compare emits the `and` as a `tst`, which writes
/// no register, or a branch reads the bit itself (`tbz`). A shift that only moves the bits to the mask goes too.
void markBitTest(uint32_t id) {
	auto& f = F();
	const auto& cmp = f.insts[id];
	const auto t = typeOfRef(cmp.a);
	if (!branchFusion_ || !constFolding_ || nir::cmpPredicate(cmp.flags) > nir::CMP_NE || t == TypeId::Bool ||
	    t == TypeId::Ptr || isFp(t) || nir::isExtension(t)) {
		return;
	}
	const unsigned bits = bitsOf(t);
	const Ref tested = constOf(cmp.b).has_value() ? cmp.a : cmp.b;
	const auto expected = constOf(tested == cmp.a ? cmp.b : cmp.a);
	if (!expected.has_value() || !belongsTo(tested, id) || static_cast<N>(f.insts[tested].op) != N::BAnd) {
		return;
	}
	const auto& both = f.insts[tested];
	const auto mask = constOf(both.a).has_value() ? constOf(both.a) : constOf(both.b);
	if (!mask.has_value() && bits < 32) {
		return; // the bits above the width are garbage in both
	}
	if ((*expected & maskOf(bits)) != 0 && (!mask.has_value() || !std::has_single_bit(*mask & maskOf(bits)) ||
	                                        ((*expected ^ *mask) & maskOf(bits)) != 0)) {
		return;
	}
	f.fusedCompare[tested] = kNotEmitted;
	for (const Ref shift : {both.a, both.b}) {
		if (belongsTo(shift, tested) && isTestedShift(f.insts[shift], shift == both.a ? both.b : both.a, bits)) {
			f.fusedCompare[shift] = kNotEmitted;
			return;
		}
	}
}

/// Whether the test of `shift & other` replaces the shift: `(x >> c) & m` if `m << c` is an immediate and loses no
/// bit, and `(1 << n) & x`, which is bit 0 of `x >> n`.
bool isTestedShift(const nir::Inst& shift, Ref other, unsigned bits) const {
	const auto amount = constOf(shift.b);
	if (static_cast<N>(shift.op) == N::Shl) {
		return !amount.has_value() && bits >= 32 && constOf(shift.a) == uint64_t {1};
	}
	const auto mask = constOf(other);
	if (static_cast<N>(shift.op) != N::Shr || !mask.has_value() || !amount.has_value()) {
		return false;
	}
	const uint64_t m = *mask & maskOf(bits);
	const auto count = static_cast<unsigned>(*amount & (bits - 1));
	const uint64_t moved = (m << count) & maskOf(bits);
	return moved >> count == m && isLogicalImm(moved, bits == 64 ? 64 : 32);
}

/// Lets the `and` of the bit test `cmp`, and its shift, be computed on their own after all.
void unmarkBitTest(const nir::Inst& cmp) {
	auto& f = F();
	const Ref both = bitTestOf(cmp);
	if (both == nir::NONE) {
		return;
	}
	f.fusedCompare[both] = 0;
	for (const Ref r : {f.insts[both].a, f.insts[both].b}) {
		if (nir::isValueRef(r)) {
			f.fusedCompare[r] &= static_cast<uint8_t>(~kNotEmitted);
		}
	}
}

/// The bit test that `both`, an `and`, is (markBitTest); it holds if one of the bits is set, or if none is.
Test emitBitTest(const nir::Inst& both, bool ifSet, bool allowBitBranch) {
	++bitTests_;
	const unsigned bits = bitsOf(static_cast<TypeId>(both.type));
	const unsigned ow = bits == 64 ? 64 : 32;
	Ref x = both.a, m = both.b;
	if (constOf(x).has_value()) {
		std::swap(x, m);
	}
	Gp value;
	std::optional<uint64_t> mask = constOf(m);
	for (const Ref r : {both.a, both.b}) {
		if (!nir::isValueRef(r) || F().fusedCompare[r] != kNotEmitted) {
			continue;
		}
		const auto& shift = F().insts[r];
		if (const auto amount = constOf(shift.b)) {
			x = shift.a;
			*mask <<= *amount & (bits - 1);
		} else {
			// (the register form takes the amount modulo the width)
			const Gp source = gp(r == both.a ? both.b : both.a), count = gp(shift.b);
			value = newInt64(cc);
			cc.lsr(view(value, ow), view(source, ow), view(count, ow));
			mask = 1;
		}
		break;
	}
	if (!value.is_valid()) {
		value = gp(x);
	}
	Test test;
	test.cond = ifSet ? CC::kNE : CC::kEQ;
	if (!mask.has_value()) {
		cc.tst(view(value, ow), view(gp(m), ow));
		return test;
	}
	*mask &= maskOf(bits);
	if (allowBitBranch && std::has_single_bit(*mask)) {
		test.bit = static_cast<unsigned>(std::countr_zero(*mask));
		test.zeroReg = view(value, ow);
		test.equalZero = !ifSet;
		++foldedImmediates_;
	} else if (isLogicalImm(*mask, ow)) {
		cc.tst(view(value, ow), Imm(*mask));
		++foldedImmediates_;
	} else {
		cc.tst(view(value, ow), view(gpConst(*mask), ow));
	}
	return test;
}

/// The compare of `cmp`: flags under a condition, or a register tested against zero for an `eq`/`ne` with zero.
Test emitIntegerCompare(const nir::Inst& cmp, bool allowZeroTest, const Chained* chained = nullptr) {
	unsigned predicate = nir::cmpPredicate(cmp.flags);
	if (const Ref both = bitTestOf(cmp); both != nir::NONE) { // (the first of a chain: findChain)
		const auto expected = constOf(both == cmp.a ? cmp.b : cmp.a);
		const bool isZero = (*expected & maskOf(bitsOf(typeOfRef(both)))) == 0;
		return emitBitTest(F().insts[both], (predicate == nir::CMP_EQ) != isZero, allowZeroTest);
	}
	const auto type = typeOfRef(cmp.a);
	const bool isUnsigned = nir::cmpIsUnsigned(cmp.flags) || type == TypeId::Ptr;
	const unsigned bits = bitsOf(type);
	const unsigned ow = opBitsOf(type);
	Ref l = cmp.a, r = cmp.b;
	if (constOf(l).has_value() && !constOf(r).has_value()) {
		std::swap(l, r);
		predicate = swapPredicate(predicate);
	}
	// an operand of 8 or 16 bits is extended to 32 first; the extension follows the order of the compare
	const bool signedOrder = (predicate >= nir::CMP_LT) && !isUnsigned;
	Gp left = gp(l);
	if (bits < 32 && type != TypeId::Bool && !isLoadedExtended(l, signedOrder)) {
		Gp e = newInt64(cc);
		extendNarrow(e, left, bits, signedOrder);
		left = e;
	} else if (type == TypeId::Bool) {
		// bools are kept clean
	}
	const auto c = constOf(r);
	if (allowZeroTest && c.has_value() && constFolding_ && (*c & maskOf(bits)) == 0 &&
	    (predicate == 0 || predicate == 1)) {
		Test t;
		t.zeroReg = view(left, ow);
		t.equalZero = predicate == 0;
		++foldedImmediates_;
		return t;
	}
	Test t;
	t.cond = integerCondition(predicate, isUnsigned);
	if (c.has_value() && constFolding_) {
		// the constant as the extended compare sees it
		uint64_t k = *c & maskOf(bits);
		if (signedOrder && bits < 32 && (k >> (bits - 1)) != 0) {
			k |= maskOf(32) & ~maskOf(bits);
		}
		k &= maskOf(ow);
		const uint64_t negated = (uint64_t {0} - k) & maskOf(ow);
		constexpr uint64_t MAX_CHAINED = 31;
		if (chained != nullptr) {
			const auto [flags, compareIf] = chainOperands(*chained, t.cond);
			if (k <= MAX_CHAINED) {
				cc.ccmp(view(left, ow), Imm(k), flags, compareIf);
				++foldedImmediates_;
				return t;
			}
			if (negated <= MAX_CHAINED && (predicate == 0 || predicate == 1)) {
				cc.ccmn(view(left, ow), Imm(negated), flags, compareIf);
				++foldedImmediates_;
				return t;
			}
		} else if (isAddSubImm(k)) {
			cc.cmp(view(left, ow), Imm(k));
			++foldedImmediates_;
			return t;
		} else if (k != 0 && isAddSubImm(negated) && (predicate == 0 || predicate == 1)) {
			// `cmn x, #-k` sets the flags that decide equality like `cmp x, #k`
			cc.cmn(view(left, ow), Imm(negated));
			++foldedImmediates_;
			return t;
		}
	}
	Gp right = gp(r);
	if (bits < 32 && type != TypeId::Bool && !isLoadedExtended(r, signedOrder)) {
		Gp e = newInt64(cc);
		extendNarrow(e, right, bits, signedOrder);
		right = e;
	}
	if (chained != nullptr) {
		const auto [flags, compareIf] = chainOperands(*chained, t.cond);
		cc.ccmp(view(left, ow), view(right, ow), flags, compareIf);
	} else {
		cc.cmp(view(left, ow), view(right, ow));
	}
	return t;
}

/// `fcmp` sets NZCV so that these conditions, and their negations, have C++'s semantics for unordered operands.
static CC floatCondition(unsigned predicate) {
	switch (predicate) {
	case 0:
		return CC::kEQ;
	case 1:
		return CC::kNE;
	case 2:
		return CC::kMI;
	case 3:
		return CC::kLS;
	case 4:
		return CC::kGT;
	case 5:
		return CC::kGE;
	default:
		throw RuntimeException("asmjit: an invalid compare predicate");
	}
}

/// The compare of `cmp`, of integers or floats.
Test emitCompare(const nir::Inst& cmp, bool allowZeroTest, const Chained* chained = nullptr) {
	if (!isFp(typeOfRef(cmp.a))) {
		return emitIntegerCompare(cmp, allowZeroTest, chained);
	}
	Test test;
	test.cond = floatCondition(nir::cmpPredicate(cmp.flags));
	const Vec left = vec(cmp.a), right = vec(cmp.b);
	if (chained != nullptr) {
		const auto [flags, compareIf] = chainOperands(*chained, test.cond);
		cc.fccmp(left, right, flags, compareIf);
	} else {
		cc.fcmp(left, right);
	}
	return test;
}

/// Condition `id`: a compare, or a chain of them (kChain), `cmp` and a `ccmp` for each one after the first.
Test emitCondition(uint32_t id, bool allowZeroTest) {
	const auto& f = F();
	if (static_cast<N>(f.insts[id].op) == N::Cmp) {
		return emitCompare(f.insts[id], allowZeroTest);
	}
	std::vector<uint32_t> links; // from the last one to the first
	uint32_t first = id;
	while (static_cast<N>(f.insts[first].op) != N::Cmp) {
		links.push_back(first);
		first = chainSides(f.insts[first]).first;
	}
	Test test = emitCompare(f.insts[first], false);
	for (size_t k = links.size(); k-- > 0;) {
		const auto& link = f.insts[links[k]];
		const Chained chained {test.cond, static_cast<N>(link.op) == N::And};
		const Ref second = chainSides(link).second;
		if (isLinked(second)) {
			test = emitCompare(f.insts[second], false, &chained);
		} else {
			test.cond = CC::kNE;
			const auto [flags, compareIf] = chainOperands(chained, test.cond);
			cc.ccmp(gp(second).w(), Imm(0), flags, compareIf);
		}
		++chainedCompares_;
	}
	return test;
}

/// Whether the operand `r` of a chain is a compare or a chain that is emitted with it. Any other is a bool in a
/// register.
bool isLinked(Ref r) const {
	return (f_->fusedCompare[r] & kNotEmitted) != 0;
}

/// The operands of an `and` / `or` in a chain: what comes first, and the compare that is added to it.
/// Of two compares a bit test comes first, since there is no conditional one. A bool in a register comes last.
std::pair<Ref, Ref> chainSides(const nir::Inst& link) const {
	if (!isLinked(link.a) || !isLinked(link.b)) {
		return isLinked(link.a) ? std::make_pair(link.a, link.b) : std::make_pair(link.b, link.a);
	}
	const auto &a = f_->insts[link.a], &b = f_->insts[link.b];
	const bool isCompare = static_cast<N>(b.op) == N::Cmp;
	const bool testsFirst =
	    isCompare && static_cast<N>(a.op) == N::Cmp && bitTestOf(b) != nir::NONE && bitTestOf(a) == nir::NONE;
	return isCompare && !testsFirst ? std::make_pair(link.a, link.b) : std::make_pair(link.b, link.a);
}

/// Marks the `and` / `or` `id` as conditional compares if its operands are compares, one of them possibly such a
/// chain itself, that nothing else reads. One of the operands may be any other bool, or a second chain, which is then
/// a bool in a register: true if so, see `undoChains`.
bool findChain(uint32_t id) {
	auto& f = F();
	const auto& inst = f.insts[id];
	if (inst.a == inst.b || !nir::isValueRef(inst.a) || !nir::isValueRef(inst.b) || constOf(inst.a).has_value() ||
	    constOf(inst.b).has_value()) {
		return false;
	}
	const auto isCompare = [&](Ref r) {
		return static_cast<N>(f.insts[r].op) == N::Cmp;
	};
	const auto canLink = [&](Ref r) {
		return f.useCount[r] == 1 && f.blockOf[r] == f.blockOf[id] && (isCompare(r) || f.fusedCompare[r] == kChain);
	};
	const bool linksA = canLink(inst.a);
	const bool linksB = canLink(inst.b) && (!linksA || isCompare(inst.a) || isCompare(inst.b));
	if (!linksA && !linksB) {
		return false;
	}
	for (const auto& [r, links] : {std::make_pair(inst.a, linksA), std::make_pair(inst.b, linksB)}) {
		if (links) {
			f.fusedCompare[r] |= kNotEmitted;
		}
	}
	f.fusedCompare[id] = kChain;
	if (linksA && linksB) {
		unmarkBitTest(f.insts[chainSides(inst).second]);
	}
	return !linksA || !linksB;
}

/// Makes the chains with a bool in a register that nothing takes the flags of an `and` / `or` of registers again. That
/// is one instruction either way, but such a bool may be what a loop carries (`found |= x == k`), and the way through
/// the flags takes longer.
void undoChains() {
	auto& f = F();
	for (uint32_t id = static_cast<uint32_t>(f.insts.size()); id-- > 0;) {
		if (f.fusedCompare[id] != kChain) {
			continue;
		}
		const auto& inst = f.insts[id];
		if (!isLinked(inst.a) || !isLinked(inst.b)) {
			f.fusedCompare[id] = 0;
			f.fusedCompare[inst.a] &= static_cast<uint8_t>(~kNotEmitted);
			f.fusedCompare[inst.b] &= static_cast<uint8_t>(~kNotEmitted);
		}
	}
}

/// Whether `id` is a condition as a number, 0 or 1, whose only use is an addition to something else: a `cinc` of that.
bool isIncrement(uint32_t id) const {
	const auto& f = *f_;
	const auto& inst = f.insts[id];
	const bool isNumber = static_cast<N>(inst.op) == N::Select ? zeroOrOne(inst.b, inst.c).has_value()
	                                                           : nir::castKind(inst.flags) == nir::CastKind::Zext;
	const uint32_t user = f.soleUser[id];
	if (!isNumber || user == nir::NONE || f.blockOf[user] != f.blockOf[id] ||
	    static_cast<N>(f.insts[user].op) != N::Add || f.addressUses[user] != 0) {
		return false;
	}
	const auto t = static_cast<TypeId>(f.insts[user].type);
	const Ref other = f.insts[user].a == id ? f.insts[user].b : f.insts[user].a;
	return (t == TypeId::I32 || t == TypeId::I64) && nir::isValueRef(other) && !constOf(other).has_value() &&
	       f.scaledUses[other] == 0 &&
	       (f.fusedCompare[other] & kIncrement) == 0; // (one of two conditions that are added)
}

/// The operand of the `add` `inst` that is a condition (kIncrement), or NONE.
Ref incrementOf(const nir::Inst& inst) const {
	for (const Ref r : {inst.a, inst.b}) {
		if (nir::isValueRef(r) && (f_->fusedCompare[r] & kIncrement) != 0) {
			return r;
		}
	}
	return nir::NONE;
}

void lowerIncrement(uint32_t id, const nir::Inst& add, Ref increment) {
	const auto& number = F().insts[increment];
	const bool ifTrue = static_cast<N>(number.op) != N::Select || *zeroOrOne(number.b, number.c);
	const Ref counter = add.a == increment ? add.b : add.a;
	const unsigned ow = opBitsOf(static_cast<TypeId>(add.type));
	const Gp source = gp(counter);
	const CC cond = emitCondition(number.a, false).cond;
	const Gp d = destGp(id, counter);
	cc.cinc(view(d, ow), view(source, ow), Imm(static_cast<uint32_t>(ifTrue ? cond : arm::negate_cond(cond))));
	++fusedIncrements_;
}

void emitBranchOn(const Test& test, bool jumpIfTrue, const Label& target) {
	if (test.zeroReg.has_value()) {
		const bool branchIfZero = test.equalZero == jumpIfTrue;
		if (test.bit.has_value()) {
			const Imm bit(*test.bit);
			branchIfZero ? cc.tbz(*test.zeroReg, bit, target) : cc.tbnz(*test.zeroReg, bit, target);
			branchesOnBit_ = true;
			return;
		}
		branchIfZero ? cc.cbz(*test.zeroReg, target) : cc.cbnz(*test.zeroReg, target);
		return;
	}
	cc.b(jumpIfTrue ? test.cond : arm::negate_cond(test.cond), target);
}

/// The `condbr` that the compare `id` hands its flags to, or NONE when the compare is materialised. That is the
/// `condbr` right after the compare, or the one that is alone in the block which the jump after the compare enters:
/// an explicit `If` records its condition in the block before the one that branches. The compare is then emitted
/// in that block, where its operands are still defined, because the compare dominates it.
uint32_t fusedCondBrOf(uint32_t id) const {
	const auto& f = *f_;
	if (!branchFusion_ || id + 1 >= f.insts.size() || f.blockOf[id + 1] != f.blockOf[id] || f.useCount[id] != 1) {
		return nir::NONE;
	}
	const auto& next = f.insts[id + 1];
	if (static_cast<N>(next.op) == N::CondBr) {
		return next.a == id ? id + 1 : nir::NONE;
	}
	if (f.threading.endsInTest(f.blockOf[id], 0)) {
		const auto path = f.threading.follow(f.blockOf[id], 0);
		return path.condition == id && !path.passesCondition() ? id + 1 : nir::NONE;
	}
	if (static_cast<N>(next.op) != N::Br || m_.extra[next.c] != 0) {
		return nir::NONE;
	}
	const auto& target = f.blocks[next.a];
	if (target.argCount != 0 || target.count != 1 || (target.flags & nir::BLOCK_LANDING_PAD) != 0) {
		return nir::NONE;
	}
	const auto& only = f.insts[target.first];
	return static_cast<N>(only.op) == N::CondBr && only.a == id ? target.first : nir::NONE;
}

/// Marks the branches that emit their compare themselves, and what else several instructions are emitted as; needs
/// `f_` to be the function.
void markFusedCompares() {
	auto& f = F();
	bool chainsBools = false;
	for (uint32_t id = 0; id < f.insts.size(); ++id) {
		const auto op = static_cast<N>(f.insts[id].op);
		if ((op == N::And || op == N::Or) && branchFusion_) {
			chainsBools |= findChain(id);
		} else if (op == N::BOr || op == N::BXor) {
			markRotation(id, f.insts[id]);
		} else if (op == N::Cmp) {
			markBitTest(id);
		}
		if (op != N::Cmp && f.fusedCompare[id] != kChain) {
			continue;
		}
		if (const auto branch = fusedCondBrOf(id); branch != nir::NONE) {
			f.fusedCompare[branch] = kEmitsCompare;
			f.fusedCompare[id] |= kNotEmitted;
		} else if (const uint32_t user = f.soleUser[id];
		           branchFusion_ && selectCmov_ && user != nir::NONE && f.blockOf[user] == f.blockOf[id]) {
			const auto& inst = f.insts[user];
			const bool isSelect = static_cast<N>(inst.op) == N::Select && inst.a == id;
			if ((isSelect || static_cast<N>(inst.op) == N::Cast) && isIncrement(user)) {
				f.fusedCompare[user] = kIncrement;
				f.fusedCompare[id] |= kNotEmitted;
			} else if (isSelect) {
				f.fusedCompare[user] = kEmitsCompare;
				f.fusedCompare[id] |= kNotEmitted;
			}
		}
	}
	if (chainsBools) {
		undoChains();
	}
}

/// Whether a choice between `yes` and `no` is the condition itself (true) or its negation (false) as a number.
std::optional<bool> zeroOrOne(Ref yes, Ref no) const {
	const auto a = constOf(yes), b = constOf(no);
	if (!a.has_value() || !b.has_value() || !constFolding_ || isFp(typeOfRef(yes)) || *a + *b != 1 || *a > 1) {
		return std::nullopt;
	}
	return *a == 1;
}

void lowerCompare(uint32_t id, const nir::Inst& inst) {
	if ((F().fusedCompare[id] & kNotEmitted) != 0) {
		return; // its user emits it (a branch may be lowered before the compare)
	}
	const auto test = emitCompare(inst, false);
	Gp d = isFp(typeOfRef(inst.a)) ? defGp(id) : destGp(id, inst.a);
	cc.cset(d.w(), Imm(static_cast<uint32_t>(test.cond)));
}

void lowerSelect(uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	if (F().fusedCompare[id] == kIncrement) {
		return; // the `add` emits it
	}
	if (selectCmov_) {
		CC holdsIf = CC::kNE;
		if ((F().fusedCompare[id] & kEmitsCompare) != 0) {
			holdsIf = emitCondition(inst.a, false).cond;
			++fusedSelects_;
		} else if (const auto flag = zeroOrOne(inst.b, inst.c); flag.has_value() && nir::isValueRef(inst.a)) {
			// a bool is 0 or 1 already
			bool reused = false;
			const Gp d = destGp(id, inst.a, &reused);
			if (!*flag) {
				cc.eor(d.w(), gp(inst.a).w(), Imm(1));
			} else if (!reused) {
				cc.mov(d.x(), gp(inst.a).x());
			}
			return;
		} else {
			cc.cmp(gp(inst.a).w(), Imm(0));
		}
		if (const auto flag = zeroOrOne(inst.b, inst.c)) {
			cc.cset(defGp(id).w(), Imm(static_cast<uint32_t>(*flag ? holdsIf : arm::negate_cond(holdsIf))));
			return;
		}
		// (loading a constant leaves the flags alone)
		const Imm holds(static_cast<uint32_t>(holdsIf));
		if ((F().fusedCompare[id] & kFactor) != 0) {
			lowerFactoredSelect(id, inst, holds, t);
		} else if (isFp(t)) {
			Vec d = defVec(id, t);
			cc.fcsel(d, vec(inst.b), vec(inst.c), holds);
		} else {
			const unsigned ow = opBitsOf(t);
			Gp d = defGp(id);
			cc.csel(view(d, ow), view(gpOrZero(inst.b), ow), view(gpOrZero(inst.c), ow), holds);
		}
		return;
	}
	Gp cond = gp(inst.a);
	Label falsePath = cc.new_label(), done = cc.new_label();
	AsmReg d = isFp(t) ? AsmReg(defVec(id, t)) : AsmReg(defGp(id));
	cc.cbz(cond.w(), falsePath);
	emitMove(d, inst.b);
	cc.b(done);
	cc.bind(falsePath);
	emitMove(d, inst.c);
	cc.bind(done);
}

std::optional<FactoredSelect> factorsOf(const nir::Inst& select) const {
	return FactoredSelect::of(f_->insts, select, [this](Ref r) { return constOf(r).has_value(); });
}

/// Takes what the sides of a select of floats have in common out of the choice where a loop carries it: an
/// iteration then does not wait for the `fcsel` of the previous one. Elsewhere the operation and the compare can
/// run at the same time as they are, and if the choice depends on the previous iteration anyway, too. (A branch
/// would save no more than the `fcsel`, and cost a misprediction where the condition does not repeat.)
void markFloatSelects() {
	auto& f = F();
	if (!selectCmov_ || !f.hasLoop) {
		return;
	}
	CarriedSelects carried(m_, f.insts, f.blocks, f.blockOf);
	for (uint32_t id = 0; id < f.insts.size(); ++id) {
		const auto& select = f.insts[id];
		if (static_cast<N>(select.op) != N::Select || !isFp(static_cast<TypeId>(select.type))) {
			continue;
		}
		const auto factored = factorsOf(select);
		if (!factored.has_value()) {
			continue;
		}
		const auto isOnlyChosen = [&](Ref r) {
			return r == factored->common || belongsTo(r, id);
		};
		if (isOnlyChosen(select.b) && isOnlyChosen(select.c) && carried.isCarried(id, {factored->common}, false) &&
		    !carried.isCarried(id, {select.a, factored->x, factored->y}, false)) {
			for (const Ref r : {select.b, select.c}) {
				if (r != factored->common) {
					f.fusedCompare[r] = kNotEmitted;
				}
			}
			f.fusedCompare[id] |= kFactor;
		}
	}
}

/// The operation that a select is (kFactor) on the choice under the flags `holds`.
void lowerFactoredSelect(uint32_t id, const nir::Inst& select, const Imm& holds, TypeId t) {
	const auto [op, common, x, y] = *factorsOf(select);
	++factoredSelects_;
	// what leaves `common` as it is, also a negative zero; none of these changes the flags
	const auto neutral = [&, op = op]() {
		const Vec v = newVec(t);
		if (op == N::Mul) {
			cc.fmov(v, 1.0);
		} else if (op == N::Sub) {
			cc.movi(v.d(), 0);
		} else {
			loadFloatConst(v, t == TypeId::F32 ? 0x80000000u : 0x8000000000000000ULL, t);
		}
		return v;
	};
	const Vec onTrue = x != nir::NONE ? vec(x) : neutral();
	const Vec onFalse = y != nir::NONE ? vec(y) : neutral();
	const Vec chosen = newVec(t);
	cc.fcsel(chosen, onTrue, onFalse, holds);
	const Vec s = vec(common), d = defVec(id, t);
	op == N::Add ? cc.fadd(d, s, chosen) : op == N::Sub ? cc.fsub(d, s, chosen) : cc.fmul(d, s, chosen);
}

/// Copies the whole register: unlike an `fmov`, which clears the upper half, this does nothing if the register
/// allocator gives both values the same register, and the peephole pass removes it. An `fmov d0, d0` would cost
/// every iteration of a loop that carries the value two cycles.
void moveVec(const Vec& dst, const Vec& src) {
	cc.mov(dst.b16(), src.b16());
}

void emitMove(const AsmReg& dst, Ref src) {
	if (std::holds_alternative<Vec>(dst)) {
		const auto d = std::get<Vec>(dst);
		if (const auto c = constOf(src)) {
			loadFloatConst(d, *c, typeOfRef(src));
		} else {
			moveVec(d, regOf(src).as<Vec>());
		}
	} else {
		const auto d = std::get<Gp>(dst);
		if (const auto c = constOf(src)) {
			cc.mov(d, Imm(*c));
		} else {
			cc.mov(d, regOf(src).as<Gp>());
		}
	}
}
