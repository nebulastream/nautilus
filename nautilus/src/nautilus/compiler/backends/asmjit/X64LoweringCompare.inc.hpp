// A part of X64NirLowering.cpp, which includes it in the middle of `Lowerer`: compare and select.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- compare and select -----------------------------------------------------------------------------------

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

static CondCode integerCondition(unsigned predicate, bool isUnsigned) {
	switch (predicate) {
	case 0:
		return CondCode::kEqual;
	case 1:
		return CondCode::kNotEqual;
	case 2:
		return isUnsigned ? CondCode::kUnsignedLT : CondCode::kSignedLT;
	case 3:
		return isUnsigned ? CondCode::kUnsignedLE : CondCode::kSignedLE;
	case 4:
		return isUnsigned ? CondCode::kUnsignedGT : CondCode::kSignedGT;
	case 5:
		return isUnsigned ? CondCode::kUnsignedGE : CondCode::kSignedGE;
	default:
		throw RuntimeException("asmjit: an invalid compare predicate");
	}
}

/// Whether a branch or a cmov can take the compare from the flags: one condition decides it. An equality of floats
/// needs the parity flag as well.
bool isOneCondition(const nir::Inst& cmp) const {
	const unsigned predicate = nir::cmpPredicate(cmp.flags);
	return !isFp(typeOfRef(cmp.a)) || (predicate >= nir::CMP_LT && predicate <= nir::CMP_GE);
}

/// The flag-setting half of condition `id`, a compare that satisfies `isOneCondition` or an `and` / `or` of bools;
/// returns the condition under which it holds.
CondCode emitFlags(uint32_t id) {
	const nir::Inst& cmp = F().insts[id];
	if (static_cast<N>(cmp.op) != N::Cmp) {
		return emitLogicalFlags(id, cmp);
	}
	const auto type = typeOfRef(cmp.a);
	if (!isFp(type)) {
		return emitIntegerCompare(cmp);
	}
	// ucomis sets ZF, PF and CF for an unordered result: `lt` and `le` compare with the operands swapped and read
	// "above", which is false when unordered (and its negation, "below or equal", true)
	const unsigned predicate = nir::cmpPredicate(cmp.flags);
	const bool swapped = predicate <= nir::CMP_LE;
	emitUcomis(swapped ? cmp.b : cmp.a, swapped ? cmp.a : cmp.b, type == TypeId::F32);
	return predicate == nir::CMP_LT || predicate == nir::CMP_GT ? CondCode::kUnsignedGT : CondCode::kUnsignedGE;
}

/// The flags of an operand of a split condition: of its compare, or of a test of the bool.
CondCode emitOperandFlags(Ref r) {
	if (nir::isValueRef(r) && F().fusedCompare[r] == kNotEmitted) {
		return emitFlags(r);
	}
	const Gp value = gp(r);
	cc.test(value.r8(), value.r8());
	return CondCode::kNotZero;
}

/// The first jump of the split condition `id`, to `decided` if its left operand decides it, and the flags of the
/// right one.
CondCode emitSplitCondition(uint32_t id, const Label& decided) {
	const auto& inst = F().insts[id];
	const bool isAnd = static_cast<N>(inst.op) == N::And;
	const auto jump = [&](Ref left) {
		const auto cond = emitOperandFlags(left);
		cc.j(isAnd ? negate_cond(cond) : cond, decided);
	};
	if ((F().fusedCompare[id] & kRangeCheck) == 0) {
		jump(inst.a);
		return emitOperandFlags(inst.b);
	}
	const auto& range = rangeCheckOf(id);
	if (range.left != nir::NONE) {
		jump(range.left);
	}
	return emitRangeCheck(range);
}

const RangeCheck& rangeCheckOf(uint32_t id) const {
	return *std::lower_bound(f_->ranges.begin(), f_->ranges.end(), id,
	                         [](const RangeCheck& r, uint32_t i) { return r.id < i; });
}

CondCode emitLogicalFlags(uint32_t id, const nir::Inst& inst) {
	const bool isAnd = static_cast<N>(inst.op) == N::And;
	Ref left = inst.a;
	Gp right;
	if ((F().fusedCompare[id] & kRangeCheck) != 0) {
		const auto& range = rangeCheckOf(id);
		if (range.left == nir::NONE) {
			return emitRangeCheck(range);
		}
		left = range.left;
		right = newInt64(cc);
		cc.xor_(right.r32(), right.r32());
		cc.set(emitRangeCheck(range), right.r8());
	} else {
		right = gp(inst.b);
	}
	if (isAnd) {
		cc.test(gp(left).r8(), right.r8());
		return CondCode::kNotZero;
	}
	Gp either = newInt64(cc);
	cc.mov(either, gp(left));
	cc.or_(either.r8(), right.r8());
	return CondCode::kNotZero;
}

CondCode emitRangeCheck(const RangeCheck& range) {
	++rangeChecks_;
	const unsigned bits = bitsOf(typeOfRef(range.x));
	Gp x = gp(range.x);
	if (range.lo != 0) {
		Gp moved = newInt64(cc);
		cc.lea(moved, x86::ptr(x, static_cast<int32_t>(0 - range.lo)));
		x = moved;
	}
	cc.cmp(view(x, bits), bits == 8 ? static_cast<int8_t>(range.span) : static_cast<int32_t>(range.span));
	return range.negated ? CondCode::kUnsignedGT : CondCode::kUnsignedLE;
}

/// The bound that compare `ref`, of a value and a constant, sets: `value` is at least (`isLower`) or at most
/// `bound`. For an `or` the bound of the negated compare.
struct Bound {
	Ref x;
	bool isLower, isUnsigned;
	int64_t bound;
};
std::optional<Bound> boundOf(uint32_t block, Ref ref, bool negate) const {
	const auto& f = *f_;
	if (!nir::isValueRef(ref) || f.useCount[ref] != 1 || f.blockOf[ref] != block ||
	    static_cast<N>(f.insts[ref].op) != N::Cmp) {
		return std::nullopt;
	}
	const auto& cmp = f.insts[ref];
	const auto type = typeOfRef(cmp.a);
	if (type != TypeId::I8 && type != TypeId::I16 && type != TypeId::I32 && type != TypeId::I64) {
		return std::nullopt;
	}
	unsigned predicate = nir::cmpPredicate(cmp.flags);
	Ref x = cmp.a;
	auto c = constOf(cmp.b);
	if (!c.has_value()) {
		x = cmp.b;
		c = constOf(cmp.a);
		predicate = swapPredicate(predicate);
	}
	if (!c.has_value() || constOf(x).has_value() || predicate < nir::CMP_LT || predicate > nir::CMP_GE) {
		return std::nullopt;
	}
	const bool isUnsigned = nir::cmpIsUnsigned(cmp.flags);
	const unsigned bits = bitsOf(type);
	if (negate) {
		predicate = 7 - predicate; // lt <-> ge, le <-> gt
	}
	// 64-bit unsigned constants above the signed maximum do not fit anyway; `c - 1` and `c + 1` must not wrap
	const auto value = static_cast<int64_t>(extendBits(*c, bits, !isUnsigned));
	if (value == INT64_MIN || value == INT64_MAX || (isUnsigned && value < 0)) {
		return std::nullopt;
	}
	return Bound {x, predicate >= nir::CMP_GT, isUnsigned,
	              value + (predicate == nir::CMP_GT   ? 1
	                       : predicate == nir::CMP_LT ? -1
	                                                  : 0)};
}

/// Whether the compares `a` and `b`, joined by an `and` (`or`), are one range check of the same value.
std::optional<RangeCheck> rangeOf(uint32_t id, Ref a, Ref b, bool isOr) const {
	const uint32_t block = f_->blockOf[id];
	auto lower = boundOf(block, a, isOr);
	if (!lower.has_value()) {
		return std::nullopt;
	}
	auto upper = boundOf(block, b, isOr);
	if (!upper.has_value() || lower->x != upper->x || lower->isLower == upper->isLower ||
	    lower->isUnsigned != upper->isUnsigned) {
		return std::nullopt;
	}
	if (!lower->isLower) {
		std::swap(lower, upper);
	}
	const unsigned bits = bitsOf(typeOfRef(lower->x));
	const int64_t lo = lower->bound, hi = upper->bound;
	// (an empty range, or bounds outside of the type)
	if (lo > hi ||
	    lo < (lower->isUnsigned ? 0
	          : bits == 64      ? INT64_MIN
	                            : -(int64_t {1} << (bits - 1))) ||
	    (bits < 64 && hi >= int64_t {1} << (lower->isUnsigned ? bits : bits - 1))) {
		return std::nullopt;
	}
	const uint64_t span = static_cast<uint64_t>(hi) - static_cast<uint64_t>(lo);
	// immediates: the displacement of a `lea`, `-lo`, and the operand of a compare of the width (a 16-bit one
	// stalls the decoder)
	if (lo < -int64_t {INT32_MAX} || lo > -int64_t {INT32_MIN} ||
	    span > (bits == 16   ? 127
	            : bits == 64 ? INT32_MAX
	                         : UINT32_MAX)) {
		return std::nullopt;
	}
	return RangeCheck {id, lower->x, nir::NONE, static_cast<uint64_t>(lo), span, isOr};
}

/// Finds the range check in an `and` or `or` of bools: its two operands, or the right one and the end of the chain
/// on the left, as `a && x >= 1 && x < 5` groups them.
void findRangeCheck(uint32_t id) {
	auto& f = F();
	const auto& inst = f.insts[id];
	const bool isOr = static_cast<N>(inst.op) == N::Or;
	if (auto range = rangeOf(id, inst.a, inst.b, isOr)) {
		f.fusedCompare[inst.a] = f.fusedCompare[inst.b] = kNotEmitted;
		f.fusedCompare[id] = kRangeCheck;
		f.ranges.push_back(*range);
		return;
	}
	if (!nir::isValueRef(inst.a) || f.insts[inst.a].op != inst.op || f.useCount[inst.a] != 1 ||
	    f.blockOf[inst.a] != f.blockOf[id] || f.fusedCompare[inst.a] != 0) {
		return;
	}
	const auto& rest = f.insts[inst.a];
	if (auto range = rangeOf(id, rest.b, inst.b, isOr)) {
		f.fusedCompare[rest.b] = f.fusedCompare[inst.b] = f.fusedCompare[inst.a] = kNotEmitted;
		f.fusedCompare[id] = kRangeCheck;
		range->left = rest.a;
		f.ranges.push_back(*range);
	}
}

/// The bool of condition `id` in a register.
void materialiseCondition(uint32_t id) {
	// `setcc` writes the low byte only: on a register that is not zeroed first it depends on the old value,
	// which the register allocator then keeps alive (around a loop, with a spill and a reload)
	Gp d = newInt64(cc);
	cc.xor_(d.r32(), d.r32());
	cc.set(emitFlags(id), d.r8());
	F().regs[id] = d;
}

void emitUcomis(Ref left, Ref right, bool single) {
	const Vec l = xmm(left);
	if (const auto mem = fpMemOperand(right)) {
		single ? cc.ucomiss(l, *mem) : cc.ucomisd(l, *mem);
	} else {
		ucomis(single, l, xmm(right));
	}
}

/// Marks `(x & m) != 0`, `== 0` and, for a single bit, `== m`: the compare emits the `and` as a `test`, which
/// writes no register. If the mask picks one bit by a shift, `(x >> n) & 1` or `x & (1 << n)`, the shift goes too.
void markBitTest(uint32_t id) {
	auto& f = F();
	const auto& cmp = f.insts[id];
	const auto t = typeOfRef(cmp.a);
	if (!branchFusion_ || !constFolding_ || nir::cmpPredicate(cmp.flags) > nir::CMP_NE || t == TypeId::Bool ||
	    t == TypeId::Ptr || isFp(t) || nir::isExtension(t)) {
		return;
	}
	const unsigned bits = bitsOf(t);
	const uint64_t all = extendBits(~uint64_t {0}, bits, false);
	const Ref tested = constOf(cmp.b).has_value() ? cmp.a : cmp.b;
	const auto expected = constOf(tested == cmp.a ? cmp.b : cmp.a);
	if (!expected.has_value() || !belongsTo(tested, id) || static_cast<N>(f.insts[tested].op) != N::BAnd) {
		return;
	}
	const auto& both = f.insts[tested];
	const auto mask = constOf(both.a).has_value() ? constOf(both.a) : constOf(both.b);
	if ((*expected & all) != 0 &&
	    (!mask.has_value() || !std::has_single_bit(*mask & all) || ((*expected ^ *mask) & all) != 0)) {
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

/// Whether `shift & other` picks bits of the shifted value that a test finds where they are: `(x >> n) & 1` and
/// `(1 << n) & x`, whose amount the hardware takes modulo 32 or 64, and `(x >> c) & m` if no bit of `m << c` is
/// lost.
bool isTestedShift(const nir::Inst& shift, Ref other, unsigned bits) const {
	const auto amount = constOf(shift.b);
	if (static_cast<N>(shift.op) == N::Shl) {
		return !amount.has_value() && bits >= 32 && constOf(shift.a) == uint64_t {1};
	}
	const auto mask = constOf(other);
	if (static_cast<N>(shift.op) != N::Shr || !mask.has_value()) {
		return false;
	}
	if (!amount.has_value()) {
		return bits >= 32 && *mask == 1;
	}
	const uint64_t m = extendBits(*mask, bits, false);
	const auto count = static_cast<unsigned>(*amount & (bits - 1));
	return extendBits(m << count, bits, false) >> count == m;
}

/// The flags of the bit test that `both`, an `and`, is (markBitTest); returns the condition under which a bit is
/// set.
CondCode emitBitTest(const nir::Inst& both) {
	++bitTests_;
	const unsigned bits = bitsOf(static_cast<TypeId>(both.type));
	Ref x = both.a, m = both.b;
	if (constOf(x).has_value()) {
		std::swap(x, m);
	}
	unsigned moved = 0; // the mask belongs this many bits further up
	for (const Ref r : {both.a, both.b}) {
		if (!nir::isValueRef(r) || F().fusedCompare[r] != kNotEmitted) {
			continue;
		}
		const auto& shift = F().insts[r];
		const bool isLeft = static_cast<N>(shift.op) == N::Shl;
		if (const auto amount = constOf(shift.b)) {
			moved = static_cast<unsigned>(*amount & (bits - 1));
			x = shift.a;
			break;
		}
		const Gp value = gp(isLeft ? (r == both.a ? both.b : both.a) : shift.a);
		cc.bt(view(value, bits), view(gp(shift.b), bits));
		return CondCode::kC;
	}
	const auto c = constOf(m);
	if (!c.has_value()) {
		const Gp other = view(gp(isFoldedLoad(x) ? m : x), bits);
		if (const Ref load = isFoldedLoad(x) ? x : m; isFoldedLoad(load)) {
			cc.test(takeLoad(load), other);
		} else {
			cc.test(other, view(gp(m), bits));
		}
		return CondCode::kNotZero;
	}
	++foldedImmediates_;
	const uint64_t mask = extendBits(*c << moved, bits, false);
	const bool isSigned32 = static_cast<int64_t>(mask) >= INT32_MIN && static_cast<int64_t>(mask) < 0;
	if (isFoldedLoad(x)) { // (of a mask that is an immediate: foldsIntoTest)
		Mem mem = takeLoad(x);
		if (mask <= 0xFF) {
			mem.set_size(1);
			cc.test(mem, static_cast<int8_t>(mask));
		} else {
			cc.test(mem, static_cast<int32_t>(mask));
		}
		return CondCode::kNotZero;
	}
	const Gp value = gp(x);
	if (mask <= 0xFF) {
		cc.test(value.r8(), static_cast<int8_t>(mask));
	} else if (mask <= UINT32_MAX) {
		cc.test(value.r32(), static_cast<int32_t>(mask));
	} else if (isSigned32) {
		cc.test(value.r64(), static_cast<int32_t>(mask));
	} else if (std::has_single_bit(mask)) {
		cc.bt(value.r64(), static_cast<uint32_t>(std::countr_zero(mask)));
		return CondCode::kC;
	} else {
		cc.test(value.r64(), gpConst(mask));
	}
	return CondCode::kNotZero;
}

/// Whether the bit test `both` can read its operand, a load of type `t`, from memory.
bool foldsIntoTest(const nir::Inst& both, uint32_t load, TypeId t) const {
	const auto mask = constOf(both.a == load ? both.b : both.a);
	if (!mask.has_value()) {
		return true;
	}
	const uint64_t m = extendBits(*mask, bitsOf(t), false);
	// (a 16-bit immediate stalls the decoder)
	return m <= 0xFF || (bitsOf(t) == 32) || (bitsOf(t) == 64 && m <= INT32_MAX);
}

/// The flag-setting half of an integer compare at its own width; returns the condition under which it holds.
CondCode emitIntegerCompare(const nir::Inst& cmp) {
	unsigned predicate = nir::cmpPredicate(cmp.flags);
	for (const Ref r : {cmp.a, cmp.b}) {
		if (nir::isValueRef(r) && F().fusedCompare[r] == kNotEmitted && static_cast<N>(F().insts[r].op) == N::BAnd) {
			const auto expected = constOf(r == cmp.a ? cmp.b : cmp.a);
			const bool wantsZero = extendBits(*expected, bitsOf(typeOfRef(r)), false) == 0;
			const auto isSet = emitBitTest(F().insts[r]);
			return (predicate == nir::CMP_EQ) == wantsZero ? negate_cond(isSet) : isSet;
		}
	}
	const auto type = typeOfRef(cmp.a);
	const bool isUnsigned = nir::cmpIsUnsigned(cmp.flags) || type == TypeId::Ptr;
	const unsigned bits = bitsOf(type);
	Ref l = cmp.a, r = cmp.b;
	// a constant on the left goes to the right, with the swapped predicate
	if (constOf(l).has_value() && !constOf(r).has_value()) {
		std::swap(l, r);
		predicate = swapPredicate(predicate);
	}
	if (isFoldedLoad(l) && !isFoldedLoad(r)) {
		const auto imm = immFor(r, bits);
		const auto right = imm.has_value() ? Gp() : view(gp(r), bits);
		const auto mem = takeLoad(l);
		if (imm.has_value()) {
			cc.cmp(mem, *imm);
			++foldedImmediates_;
		} else {
			cc.cmp(mem, right);
		}
		return integerCondition(predicate, isUnsigned);
	}
	const auto left = view(gp(l), bits);
	if (isFoldedLoad(r)) {
		cc.cmp(left, takeLoad(r));
		return integerCondition(predicate, isUnsigned);
	}
	if (const auto c = constOf(r); c.has_value() && constFolding_) {
		const uint64_t mask = bits == 64 ? ~uint64_t {0} : (uint64_t {1} << bits) - 1;
		if ((*c & mask) == 0) {
			// `cmp x, 0` is `test x, x`: the same flags for every condition that is read here
			cc.test(left, left);
			++foldedImmediates_;
			return integerCondition(predicate, isUnsigned);
		}
		if (const auto imm = immFor(r, bits)) {
			cc.cmp(left, *imm);
			++foldedImmediates_;
			return integerCondition(predicate, isUnsigned);
		}
	}
	cc.cmp(left, view(gp(r), bits));
	return integerCondition(predicate, isUnsigned);
}

/// The `condbr` that the compare `id` hands its flags to, or NONE when the compare is materialised. That is the
/// `condbr` right after the compare, or the one that is alone in the block which the jump after the compare enters:
/// an explicit `If` records its condition in the block before the one that branches. The compare is then emitted
/// in that block, where its operands are still defined, because the compare dominates it.
uint32_t fusedCondBrOf(uint32_t id) const {
	const auto& f = *f_;
	const auto& cmp = f.insts[id];
	if (!branchFusion_ || id + 1 >= f.insts.size() || f.blockOf[id + 1] != f.blockOf[id] || f.useCount[id] != 1) {
		return nir::NONE;
	}
	if (!isOneCondition(cmp)) {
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

/// Marks the branches that emit their compare themselves; needs `f_` to be the function.
void markFusedCompares() {
	auto& f = F();
	for (const uint32_t id : f.conditions) {
		if (static_cast<N>(f.insts[id].op) == N::Cmp) {
			markBitTest(id);
		} else if (branchFusion_) {
			findRangeCheck(id);
		}
		if (const auto branch = fusedCondBrOf(id); branch != nir::NONE) {
			f.fusedCompare[branch] = kEmitsCompare;
			f.fusedCompare[id] |= kNotEmitted;
			if (static_cast<N>(f.insts[id].op) != N::Cmp && static_cast<N>(f.insts[branch].op) == N::CondBr &&
			    leavesLoop(id, branch)) {
				splitCondition(id);
			}
		} else if (branchFusion_ && selectCmov_ && isOneCondition(f.insts[id])) {
			fuseSelects(id);
		}
	}
}

/// Whether the loop ends where one operand of the `and` (`or`) `id` alone decides the branch: `while (a && b)`.
/// Such a branch goes the same way until the last iteration, so a jump per operand is predicted, and cheaper than
/// bringing the operands together. (Elsewhere, on data that does not repeat, one branch is.)
bool leavesLoop(uint32_t id, uint32_t branch) const {
	const auto& f = *f_;
	const uint32_t block = f.blockOf[branch], header = f.loopOf[block];
	if (header == 0 && f.loopEnd[0] == 0) {
		return false;
	}
	const auto& inst = f.insts[branch];
	const uint32_t* list = m_.extra.data() + inst.c;
	const auto isInside = [&](uint32_t b) {
		return b >= header && b <= f.loopEnd[header];
	};
	const bool isAnd = static_cast<N>(f.insts[id].op) == N::And;
	const uint32_t decided = isAnd ? nir::condBrList(list).falseBlock() : inst.b,
	               other = isAnd ? inst.b : nir::condBrList(list).falseBlock();
	// (the copies of an edge with arguments follow the last jump, which only the one to the false block can share)
	return isInside(other) && !isInside(decided) && (isAnd || list[1] == 0);
}

/// Leaves the compares that `id` joins to the jumps of its branch.
void splitCondition(uint32_t id) {
	auto& f = F();
	f.fusedCompare[id] |= kSplit;
	if ((f.fusedCompare[id] & kRangeCheck) != 0) {
		return;
	}
	for (const Ref r : {f.insts[id].a, f.insts[id].b}) {
		if (nir::isValueRef(r) && f.useCount[r] == 1 && f.blockOf[r] == f.blockOf[id] &&
		    static_cast<N>(f.insts[r].op) == N::Cmp && f.fusedCompare[r] == 0 && isOneCondition(f.insts[r])) {
			f.fusedCompare[r] = kNotEmitted;
		}
	}
}

/// Marks compare `id` as emitted by its users if they all are selects of the same block on it. Each of them repeats
/// the compare: that costs one instruction, the materialised condition three (`setcc`, the zeroing, `test`).
void fuseSelects(uint32_t id) {
	auto& f = F();
	const auto isUser = [&](uint32_t user) {
		const auto& u = f.insts[user];
		return static_cast<N>(u.op) == N::Select && u.a == id && u.b != id && u.c != id;
	};
	if (f.useCount[id] == 1) {
		const uint32_t user = f.soleUser[id];
		if (f.blockOf[user] == f.blockOf[id] && isUser(user)) {
			f.fusedCompare[user] = kEmitsCompare;
			f.fusedCompare[id] |= kNotEmitted;
		}
		return;
	}
	if (static_cast<N>(f.insts[id].op) != N::Cmp) {
		return; // (more than the one instruction)
	}
	constexpr uint32_t MAX_USERS = 3, MAX_DISTANCE = 16;
	if (f.useCount[id] == 0 || f.useCount[id] > MAX_USERS) {
		return;
	}
	std::array<uint32_t, MAX_USERS> users {};
	uint32_t found = 0;
	const auto& block = f.blocks[f.blockOf[id]];
	const uint32_t end = std::min(block.first + block.count, id + MAX_DISTANCE);
	for (uint32_t user = id + 1; user < end && found < f.useCount[id]; ++user) {
		if (isUser(user)) {
			users[found++] = user;
		}
	}
	if (found != f.useCount[id]) {
		return;
	}
	for (uint32_t k = 0; k < found; ++k) {
		f.fusedCompare[users[k]] = kEmitsCompare;
	}
	f.fusedCompare[id] = kNotEmitted;
}

void lowerCompare(uint32_t id, const nir::Inst& inst) {
	if ((F().fusedCompare[id] & kNotEmitted) != 0) {
		return; // its users emit it (a branch may be lowered before the compare)
	}
	const auto type = typeOfRef(inst.a);
	if (isOneCondition(inst)) {
		if (canReuse(inst.a) && F().regs[inst.a].is_gp()) {
			const auto cond = emitFlags(id);
			Gp d = destGp(id, inst.a);
			cc.set(cond, d.r8());
			cc.movzx(d.r32(), d.r8());
			return;
		}
		return materialiseCondition(id);
	}
	// `eq` and `ne` of floats read the parity flag, set for an unordered result, on top of ZF
	Gp d = newInt64(cc), ordered = newInt64(cc);
	cc.xor_(d.r32(), d.r32());
	cc.xor_(ordered.r32(), ordered.r32());
	emitUcomis(inst.a, inst.b, type == TypeId::F32);
	switch (nir::cmpPredicate(inst.flags)) {
	case nir::CMP_EQ:
		cc.sete(d.r8());
		cc.setnp(ordered.r8());
		cc.and_(d.r32(), ordered.r32());
		break;
	case nir::CMP_NE:
		cc.setne(d.r8());
		cc.setp(ordered.r8());
		cc.or_(d.r32(), ordered.r32());
		break;
	default:
		throw RuntimeException("asmjit: an invalid compare predicate");
	}
	F().regs[id] = d;
}

/// `a < b ? a : b` and its variants are one `minss`/`maxss`, which returns the second operand when the compare is
/// false: for equal values (zeros of either sign) and for NaN.
bool lowerMinMax(uint32_t id, const nir::Inst& inst, const nir::Inst& cmp, TypeId t) {
	const unsigned predicate = nir::cmpPredicate(cmp.flags);
	if (predicate != nir::CMP_LT && predicate != nir::CMP_GT) {
		return false;
	}
	bool isMin = predicate == nir::CMP_LT;
	if (cmp.a == inst.c && cmp.b == inst.b) {
		isMin = !isMin; // a < b ? b : a  is  b > a ? b : a
	} else if (cmp.a != inst.b || cmp.b != inst.c) {
		return false;
	}
	const bool single = t == TypeId::F32;
	Vec d = newXmm(t);
	cc.movaps(d, xmm(inst.b));
	if (const auto mem = constOf(inst.c).has_value() ? fpMemOperand(inst.c) : std::nullopt) {
		isMin ? (single ? cc.minss(d, *mem) : cc.minsd(d, *mem)) : (single ? cc.maxss(d, *mem) : cc.maxsd(d, *mem));
	} else {
		const Vec r = xmm(inst.c);
		isMin ? (single ? cc.minss(d, r) : cc.minsd(d, r)) : (single ? cc.maxss(d, r) : cc.maxsd(d, r));
	}
	F().regs[id] = d;
	return true;
}

void lowerSelect(uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	const bool fused = (F().fusedCompare[id] & kEmitsCompare) != 0;
	const nir::Inst* cmp = fused ? &F().insts[inst.a] : nullptr;
	// the flags of the condition: of its compare, or of a test of the bool
	const auto emitCondition = [&]() {
		if (fused) {
			++fusedSelects_;
			return emitFlags(inst.a);
		}
		Gp cond = gp(inst.a);
		cc.test(cond.r8(), cond.r8());
		return CondCode::kNotZero;
	};
	if (selectCmov_ && !isFp(t)) {
		// both values are computed already: a cmov replaces the two-way branch and its misprediction risk
		const unsigned ow = opBitsOf(t);
		if (const auto flag = zeroOrOne(inst.b, inst.c)) {
			if (!fused && nir::isValueRef(inst.a)) { // the low byte of a bool is 0 or 1 already
				const Gp d = destGp(id, inst.a);
				cc.movzx(d.r32(), gp(inst.a).r8());
				if (!*flag) {
					cc.xor_(d.r32(), 1);
				}
				return;
			}
			Gp d = newInt64(cc);
			cc.xor_(d.r32(), d.r32());
			const auto cond = emitCondition();
			cc.set(*flag ? cond : negate_cond(cond), d.r8());
			F().regs[id] = d;
			return;
		}
		Gp falseValue = gp(inst.c);
		Gp d;
		if (fused && diesInSelect(inst, *cmp)) {
			d = F().regs[inst.b].as<Gp>();
			F().regs[id] = d;
		} else {
			bool reused = false;
			d = destGp(id, inst.b, &reused);
			if (!reused) {
				cc.mov(d, gp(inst.b));
			}
		}
		const auto cond = emitCondition();
		cc.cmov(negate_cond(cond), view(d, ow), view(falseValue, ow));
		return;
	}
	if (fused && isFp(t) && isFp(typeOfRef(cmp->a)) && lowerMinMax(id, inst, *cmp, t)) {
		++fusedSelects_;
		return;
	}
	if ((F().fusedCompare[id] & kBranch) != 0) {
		++branchedSelects_;
	} else if (selectCmov_ && isFp(t)) {
		const Vec mask = emitSelectMask(cmp, t, emitCondition);
		if ((F().fusedCompare[id] & kFactor) != 0) {
			return lowerFactoredSelect(id, inst, mask, t);
		}
		return chooseByMask(id, inst, mask, t);
	}
	Label falsePath = cc.new_label(), done = cc.new_label();
	AsmReg d = isFp(t) ? AsmReg(defXmm(id, t)) : AsmReg(defGp(id));
	cc.j(negate_cond(emitCondition()), falsePath);
	emitMove(d, inst.b);
	cc.jmp(done);
	cc.bind(falsePath);
	emitMove(d, inst.c);
	cc.bind(done);
}

std::optional<FactoredSelect> factorsOf(const nir::Inst& select) const {
	return FactoredSelect::of(f_->insts, select, [this](Ref r) { return constOf(r).has_value(); });
}

/// Decides how the selects of floats are lowered. A mask makes the next iteration of a loop that carries the result
/// wait for the condition and both values, where a predicted branch does not. So what the sides have in common is
/// taken out of the choice, and if the loop still computes something with the result, a branch decides.
void markFloatSelects() {
	auto& f = F();
	if (!selectCmov_ || f.selects.empty()) {
		return;
	}
	CarriedSelects carried(m_, f.insts, f.blocks, f.blockOf);
	for (const uint32_t id : f.selects) {
		const auto& select = f.insts[id];
		if (const auto factored = factorsOf(select)) {
			const auto isOnlyChosen = [&](Ref r) {
				return r == factored->common || belongsTo(r, id);
			};
			if (isOnlyChosen(select.b) && isOnlyChosen(select.c) &&
			    !carried.isCarried(id, {select.a, factored->x, factored->y}, false)) {
				for (const Ref r : {select.b, select.c}) {
					if (r != factored->common) {
						f.fusedCompare[r] = kNotEmitted;
					}
				}
				f.fusedCompare[id] |= kFactor;
				continue;
			}
		}
		if (carried.isCarried(id, {select.a}, false) || carried.isCarried(id, {select.b, select.c}, true)) {
			f.fusedCompare[id] |= kBranch;
		}
	}
}

/// The operation that a select is (kFactor) on the choice by `mask`: `s - (-x & mask)` for `select(c, s + x, s)`,
/// since `s - 0.0` is `s` for a negative zero, too.
void lowerFactoredSelect(uint32_t id, const nir::Inst& select, const Vec& mask, TypeId t) {
	const bool single = t == TypeId::F32;
	const auto [op, common, x, y] = *factorsOf(select);
	++factoredSelects_;
	bool subtracts = op == N::Sub;
	if (x != nir::NONE && y != nir::NONE) {
		const Vec chosen = newXmm(t);
		emitMove(AsmReg(chosen), x);
		cc.andps(chosen, mask);
		cc.andnps(mask, xmm(y));
		cc.orps(mask, chosen);
	} else {
		const uint64_t one = single ? 0x3F800000u : 0x3FF0000000000000ULL;
		const uint64_t sign = single ? 0x80000000u : 0x8000000000000000ULL;
		const uint64_t flipped = op == N::Mul ? one : op == N::Add ? sign : 0;
		const Ref operand = x != nir::NONE ? x : y;
		Vec value = newXmm(t), bits = newXmm(t);
		if (flipped == 0) {
			value = xmm(operand);
		} else {
			emitMove(AsmReg(value), operand);
			single ? cc.movss(bits, floatConst(flipped, t)) : cc.movsd(bits, floatConst(flipped, t));
			cc.xorps(value, bits);
		}
		x != nir::NONE ? cc.andps(mask, value) : cc.andnps(mask, value);
		if (op == N::Mul) {
			cc.xorps(mask, bits);
		}
		subtracts |= op == N::Add;
	}
	const Vec d = defXmm(id, t);
	cc.movaps(d, xmm(common));
	if (op == N::Mul) {
		single ? cc.mulss(d, mask) : cc.mulsd(d, mask);
	} else if (subtracts) {
		single ? cc.subss(d, mask) : cc.subsd(d, mask);
	} else {
		single ? cc.addss(d, mask) : cc.addsd(d, mask);
	}
}

/// The condition of a choice between floats, of the fused compare `cmp` if there is one, as a mask. (There is no
/// conditional move of float registers.)
template <typename EmitCondition>
Vec emitSelectMask(const nir::Inst* cmp, TypeId t, EmitCondition&& emitCondition) {
	const bool single = t == TypeId::F32;
	Vec mask = newXmm(t);
	// (the SIMD plugin has no VEX form for this one in a function with vectors)
	if (cmp != nullptr && static_cast<N>(cmp->op) == N::Cmp && typeOfRef(cmp->a) == t && !F().hasExtensions) {
		++fusedSelects_;
		// `lt` and `le` are false for an unordered result, and `gt` and `ge` are the same with the operands swapped
		const unsigned predicate = nir::cmpPredicate(cmp->flags);
		const bool swapped = predicate >= nir::CMP_GT;
		const Imm code(predicate == nir::CMP_LT || predicate == nir::CMP_GT ? 1 : 2);
		const Ref left = swapped ? cmp->b : cmp->a, right = swapped ? cmp->a : cmp->b;
		emitMove(AsmReg(mask), left);
		if (const auto mem = fpMemOperand(right)) {
			single ? cc.cmpss(mask, *mem, code) : cc.cmpsd(mask, *mem, code);
		} else {
			const Vec r = xmm(right);
			single ? cc.cmpss(mask, r, code) : cc.cmpsd(mask, r, code);
		}
		return mask;
	}
	Gp bits = newInt64(cc);
	cc.xor_(bits.r32(), bits.r32());
	const auto cond = emitCondition();
	cc.set(cond, bits.r8());
	cc.neg(bits.r64());
	single ? cc.movd(mask, bits.r32()) : cc.movq(mask, bits.r64());
	return mask;
}

/// `select` by the mask of its condition: `(b & mask) | (c & ~mask)`, where zero needs no register.
void chooseByMask(uint32_t id, const nir::Inst& select, const Vec& mask, TypeId t) {
	if (constOf(select.c) == uint64_t {0}) {
		cc.andps(mask, xmm(select.b));
		F().regs[id] = mask;
		return;
	}
	if (constOf(select.b) == uint64_t {0}) {
		cc.andnps(mask, xmm(select.c));
		F().regs[id] = mask;
		return;
	}
	const Vec other = xmm(select.c);
	bool reused = false;
	Vec d = destXmm(id, select.b, t, &reused);
	if (!reused) {
		emitMove(AsmReg(d), select.b);
	}
	cc.andps(d, mask);
	cc.andnps(mask, other);
	cc.orps(d, mask);
}

/// Whether a choice between `yes` and `no` is the condition itself (true) or its negation (false) as a number.
std::optional<bool> zeroOrOne(Ref yes, Ref no) const {
	const auto a = constOf(yes), b = constOf(no);
	if (!a.has_value() || !b.has_value() || !constFolding_ || isFp(typeOfRef(yes)) || *a + *b != 1 || *a > 1) {
		return std::nullopt;
	}
	return *a == 1;
}

/// Whether the true value of `select`, which emits its compare `cmp` itself, is used by nothing but the two of
/// them: its register then takes the result, after the compare has read it.
bool diesInSelect(const nir::Inst& select, const nir::Inst& cmp) const {
	const Ref v = select.b;
	if (static_cast<N>(cmp.op) != N::Cmp || !nir::isValueRef(v) || f_->deferred[v] != 0 ||
	    f_->blockOf[v] != f_->block || !f_->regs[v].is_gp() || f_->useCount[select.a] != 1 || select.c == v ||
	    (f_->inlined && f_->insts[v].op == static_cast<uint16_t>(N::BlockArg))) {
		return false;
	}
	return f_->useCount[v] == 1u + (cmp.a == v ? 1u : 0u) + (cmp.b == v ? 1u : 0u);
}

/// `dst = value of src`: a register move, or the constant loaded directly.
void emitMove(const AsmReg& dst, Ref src) {
	if (std::holds_alternative<Vec>(dst)) {
		const auto d = std::get<Vec>(dst);
		const auto c = constOf(src);
		if (c.has_value()) {
			const auto t = typeOfRef(src);
			if (*c == 0) {
				cc.xorps(d, d);
			} else if (t == TypeId::F32) {
				cc.movss(d, floatConst(*c, t));
			} else {
				cc.movsd(d, floatConst(*c, t));
			}
		} else {
			cc.movaps(d, regOf(src).as<Vec>());
		}
	} else {
		const auto d = std::get<Gp>(dst);
		if (const auto c = constOf(src)) {
			cc.mov(d, Imm(static_cast<int64_t>(*c)));
		} else {
			cc.mov(d, regOf(src).as<Gp>());
		}
	}
}
