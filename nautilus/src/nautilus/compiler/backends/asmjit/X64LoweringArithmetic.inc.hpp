// A part of X64NirLowering.cpp, which includes it in the middle of `Lowerer`: arithmetic, shifts and integer division.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- arithmetic -------------------------------------------------------------------------------------------

void lowerFloatBinary(N op, uint32_t id, const nir::Inst& inst) {
	if (F().fusedCompare[id] != 0) {
		return; // a side of a select that is lowered as this operation on a choice
	}
	const auto t = static_cast<TypeId>(inst.type);
	const bool single = t == TypeId::F32;
	Ref a = inst.a, b = inst.b;
	if ((op == N::Add || op == N::Mul) &&
	    (isFoldedLoad(a) || (!isFoldedLoad(b) && prefersOther(id, a, 0, b) && typeOfRef(b) == t))) {
		std::swap(a, b);
	}
	bool reused = false;
	Vec d = destXmm(id, a, t, &reused);
	if (!reused) {
		cc.movaps(d, xmm(a));
	}
	// a constant operand is read straight from the constant pool, a loaded one from its address
	if (const auto mem = fpMemOperand(b)) {
		const Mem& operand = *mem;
		switch (op) {
		case N::Add:
			single ? cc.addss(d, operand) : cc.addsd(d, operand);
			break;
		case N::Sub:
			single ? cc.subss(d, operand) : cc.subsd(d, operand);
			break;
		case N::Mul:
			single ? cc.mulss(d, operand) : cc.mulsd(d, operand);
			break;
		default:
			single ? cc.divss(d, operand) : cc.divsd(d, operand);
			break;
		}
		return;
	}
	const Vec r = xmm(b);
	switch (op) {
	case N::Add:
		single ? cc.addss(d, r) : cc.addsd(d, r);
		break;
	case N::Sub:
		single ? cc.subss(d, r) : cc.subsd(d, r);
		break;
	case N::Mul:
		single ? cc.mulss(d, r) : cc.mulsd(d, r);
		break;
	default:
		single ? cc.divss(d, r) : cc.divsd(d, r);
		break;
	}
}

void lowerArithmetic(N op, uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	if (isFp(t)) {
		return lowerFloatBinary(op, id, inst);
	}
	const bool onlyAddress = F().addressUses[id] != 0 && F().addressUses[id] == F().useCount[id];
	if (op == N::Add && (t == TypeId::Ptr || isScalable(t)) && (onlyAddress || mayScale(inst.a) || mayScale(inst.b))) {
		const auto parts = matchAddress(id);
		if (parts.has_value() && onlyAddress) {
			// every consumer folds it into its own memory operand: nothing to emit
			F().deferred[id] |= kAddressPart;
			return;
		}
		if (parts.has_value() &&
		    ((parts->scaledInput != nir::NONE && isScaledIndexDeferred(parts->offset)) || parts->base == nir::NONE)) {
			// a scaled index or a doubled value: one three-operand lea computes it; the register of an operand
			// that dies here takes the result. (A plain `a + b` or `a + c` takes the general path below: where an
			// operand dies the register allocator coalesces the two-address form, which a lea would not.)
			// (A folded scaled index is read again by every add that folds it, so its input dies here only when
			// this add is the index's sole consumer.)
			const bool foldsIndex = parts->scaledInput != nir::NONE && isScaledIndexDeferred(parts->offset);
			Ref dying = nir::NONE;
			for (const Ref candidate : {parts->base, foldsIndex ? parts->scaledInput : parts->offset}) {
				if (foldsIndex && candidate == parts->scaledInput && F().useCount[parts->offset] != 1) {
					continue;
				}
				if (dying == nir::NONE && canReuse(candidate)) {
					dying = candidate;
				}
			}
			const Mem mem = memFromParts(*parts);
			Gp d = destGp(id, dying);
			cc.lea(d, mem);
			if (parts->offset == nir::NONE) {
				++foldedImmediates_;
			}
			return;
		}
	}
	if (op == N::Mul || op == N::Shl) {
		// a scaled address index every consumer folds into its address
		if (addressFusion_ && F().useCount[id] > 0 && F().scaledUses[id] == F().useCount[id]) {
			F().deferred[id] |= kScaledIndex;
			return;
		}
	}
	// the operation runs on the whole register, whatever the width: the bits above it are never read, and a
	// 64-bit `add` of a loop counter is measurably faster than the 32-bit one (main's lowering never used it);
	// immediates are those of the type's width
	const unsigned ow = 64, iw = opBitsOf(t);
	if ((op == N::Add || op == N::Sub) && iw >= 8 && lowerAddChain(op, id, inst, t, iw)) {
		return;
	}
	Ref a = inst.a, b = inst.b;
	const bool commutative = op != N::Sub;
	if (commutative && !constOf(b).has_value() && (constOf(a).has_value() || isFoldedLoad(a))) {
		std::swap(a, b);
	}
	if (op == N::Mul) {
		if (const auto imm = immFor(b, iw)) {
			return lowerMulImmediate(id, a, *imm, ow);
		}
	}
	if (isFoldedLoad(b)) {
		// `op d, [mem]`, at the width of the load
		bool reused = false;
		Gp d = destGp(id, a, &reused);
		if (!reused) {
			cc.mov(d, gp(a));
		}
		const auto dv = view(d, iw);
		const auto mem = takeLoad(b);
		op == N::Add ? cc.add(dv, mem) : op == N::Sub ? cc.sub(dv, mem) : cc.imul(dv, mem);
		return;
	}
	const bool stays =
	    !canReuse(a) && nir::isValueRef(a) && livesOn(a, ((F().lastUse[id] >> (a == inst.a ? 0 : 1)) & 1) != 0);
	const bool swapped = stays && commutative && canReuse(b);
	if (swapped) {
		std::swap(a, b);
	}
	// an operand that stays alive cannot take the result: `a + b` and `a + c` are one `lea`, which saves the copy
	// that `mov d, a; add d, b` needs (for the sum of two 32-bit values the upper half is garbage anyway)
	// (an operand that dies here stays two-address: the register allocator coalesces `mov d, a; add d, b` into one
	// `add` when a is dead afterwards, as in `s = s + v` of a loop, which a `lea` would not)
	if (stays && !swapped && op != N::Mul && !constOf(a).has_value()) {
		const auto imm = immFor(b, iw);
		const int64_t disp = imm.has_value() ? (op == N::Sub ? -static_cast<int64_t>(*imm) : *imm) : 0;
		if (disp >= INT32_MIN && disp <= INT32_MAX && (imm.has_value() || op == N::Add)) {
			Gp av = gp(a);
			const Mem mem = imm.has_value() ? x86::ptr(av, static_cast<int32_t>(disp)) : x86::ptr(av, gp(b));
			Gp d = defGp(id);
			cc.lea(d, mem);
			if (imm.has_value()) {
				++foldedImmediates_;
			}
			narrowResult(d, t);
			return;
		}
	}
	bool reused = false;
	Gp d = destGp(id, a, &reused);
	if (!reused) {
		cc.mov(d, gp(a));
	}
	const auto dv = view(d, ow);
	if (const auto imm = immFor(b, iw)) {
		op == N::Add ? cc.add(dv, *imm) : op == N::Sub ? cc.sub(dv, *imm) : cc.imul(dv, dv, *imm);
		++foldedImmediates_;
	} else {
		const auto bv = view(gp(b), ow);
		op == N::Add ? cc.add(dv, bv) : op == N::Sub ? cc.sub(dv, bv) : cc.imul(dv, bv);
	}
	narrowResult(d, t);
}

/// `x + c1 + c2` of a narrow integer is `x + (c1 + c2)`: the sum wraps at the type's width, and the bits above it
/// are never read. An add of a constant whose only user is another add of a constant in the same block is deferred
/// (kFoldedAdd); the user adds the whole chain's constant to the chain's root in one instruction. An intermediate
/// with other users is emitted as usual and not folded.
bool lowerAddChain(N op, uint32_t id, const nir::Inst& inst, TypeId t, unsigned iw) {
	const auto imm = immFor(inst.b, iw);
	if (!imm.has_value() || !nir::isValueRef(inst.a) || constOf(inst.a).has_value()) {
		return false;
	}
	int64_t total = op == N::Sub ? -static_cast<int64_t>(*imm) : *imm;
	Ref root = inst.a;
	if ((F().deferred[root] & kFoldedAdd) != 0) {
		total += static_cast<int64_t>(F().constBits[root]);
		root = F().foldRoot[root];
	}
	if (iw < 64) {
		total = iw == 32   ? static_cast<int32_t>(total)
		        : iw == 16 ? static_cast<int16_t>(total)
		                   : static_cast<int8_t>(total);
	}
	const uint32_t user = F().soleUser[id];
	if (user != nir::NONE && F().blockOf[user] == F().blockOf[id]) {
		const auto& u = F().insts[user];
		const auto uop = static_cast<N>(u.op);
		const auto userImm = (uop == N::Add || uop == N::Sub) && u.a == id && u.b != id && u.type == inst.type
		                         ? immFor(u.b, iw)
		                         : std::nullopt;
		// at 64 bits the whole chain must stay a 32-bit displacement, and the user must not fold into an address
		const int64_t sum =
		    userImm.has_value() ? total + (uop == N::Sub ? -static_cast<int64_t>(*userImm) : *userImm) : 0;
		const bool fits =
		    iw < 64 || (total >= INT32_MIN && total <= INT32_MAX && sum >= INT32_MIN && sum <= INT32_MAX &&
		                !(addressFusion_ && F().useCount[user] > 0 && F().addressUses[user] == F().useCount[user]));
		if (userImm.has_value() && fits) {
			F().deferred[id] |= kFoldedAdd;
			F().constBits[id] = static_cast<uint64_t>(total);
			F().foldRoot[id] = root;
			return true;
		}
	}
	if (root == inst.a) {
		return false; // no chain: the general path
	}
	Gp d;
	if (canReuse(root)) {
		d = destGp(id, root);
		cc.add(view(d, 64), static_cast<int32_t>(total));
	} else {
		d = defGp(id);
		cc.lea(d, x86::ptr(gp(root), static_cast<int32_t>(total)));
	}
	++foldedImmediates_;
	narrowResult(d, t);
	return true;
}

void lowerMulImmediate(uint32_t id, Ref a, int32_t imm, unsigned ow) {
	const auto t = static_cast<TypeId>(F().insts[id].type);
	Gp src = gp(a);
	Gp d = destGp(id, a);
	// strength-reduce the 3-cycle imul: a power of two is a shift, and 3/5/9 are one lea (the low bits agree)
	if (imm > 1 && (imm & (imm - 1)) == 0) {
		cc.mov(d, src);
		cc.shl(view(d, ow), static_cast<uint32_t>(std::countr_zero(static_cast<uint32_t>(imm))));
	} else if (imm == 3 || imm == 5 || imm == 9) {
		cc.lea(view(d, ow), x86::ptr(view(src, 64), view(src, 64),
		                             static_cast<uint32_t>(std::countr_zero(static_cast<uint32_t>(imm - 1)))));
	} else {
		cc.imul(view(d, ow), view(src, ow), imm);
	}
	++foldedImmediates_;
	narrowResult(d, t);
}

void lowerFNeg(uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	// flip the sign bit with a mask, which is right for zero and NaN too
	bool reused = false;
	Vec d = destXmm(id, inst.a, t, &reused);
	if (!reused) {
		cc.movaps(d, xmm(inst.a));
	}
	Vec mask = newXmm(t);
	if (t == TypeId::F32) {
		cc.movss(mask, floatConst(0x80000000u, t));
		cc.xorps(d, mask);
	} else {
		cc.movsd(mask, floatConst(0x8000000000000000ULL, t));
		cc.xorpd(d, mask);
	}
}

void lowerBitwise(N op, uint32_t id, const nir::Inst& inst) {
	if (const auto fused = F().fusedCompare[id]; fused != 0) {
		if (fused == kRotate) {
			lowerRotation(id, inst);
		} else if ((fused & kNotEmitted) == 0) {
			materialiseCondition(id);
		}
		return;
	}
	const auto t = static_cast<TypeId>(inst.type);
	const unsigned ow = 64, iw = opBitsOf(t);
	Ref a = inst.a, b = inst.b;
	if (!constOf(b).has_value() &&
	    (constOf(a).has_value() || isFoldedLoad(a) || (!isFoldedLoad(b) && prefersOther(id, a, 0, b)))) {
		std::swap(a, b);
	}
	bool reused = false;
	Gp d = destGp(id, a, &reused);
	if (!reused) {
		cc.mov(d, gp(a));
	}
	const auto dv = view(d, ow);
	const bool isAnd = op == N::And || op == N::BAnd;
	const bool isOr = op == N::Or || op == N::BOr;
	if (const auto imm = immFor(b, iw)) {
		isAnd ? cc.and_(dv, *imm) : isOr ? cc.or_(dv, *imm) : cc.xor_(dv, *imm);
		++foldedImmediates_;
		if (const unsigned bits = bitsOf(t); isAnd && bits < 64 && *imm >= 0 && (*imm >> (bits - 1)) == 0) {
			// the bits above the mask are gone, the sign bit among them
			F().extended[id] = kSignExtended | kZeroExtended;
		}
	} else if (isFoldedLoad(b)) {
		const auto dl = view(d, iw);
		const auto mem = takeLoad(b);
		isAnd ? cc.and_(dl, mem) : isOr ? cc.or_(dl, mem) : cc.xor_(dl, mem);
	} else {
		const auto bv = view(gp(b), ow);
		isAnd ? cc.and_(dv, bv) : isOr ? cc.or_(dv, bv) : cc.xor_(dv, bv);
	}
}

/// The rotation that `id` and its two shifts are (markRotation).
void lowerRotation(uint32_t id, const nir::Inst& inst) {
	auto& f = F();
	const auto& shift = f.insts[inst.a];
	const Ref x = shift.a;
	const unsigned bits = bitsOf(static_cast<TypeId>(inst.type));
	const auto amount = static_cast<uint32_t>(*constOf(shift.b) & (bits - 1));
	const uint32_t left = static_cast<N>(shift.op) == N::Shl ? amount : bits - amount;
	++rotations_;
	// the two shifts are the only users of x: its register takes the result, as in `canReuse`
	const bool dies = nir::isValueRef(x) && f.useCount[x] == 2 && f.deferred[x] == 0 && f.blockOf[x] == f.block &&
	                  f.regs[x].is_valid() && !(f.inlined && f.insts[x].op == static_cast<uint16_t>(N::BlockArg));
	if (dies) {
		f.regs[id] = f.regs[x];
		cc.rol(view(f.regs[id].as<Gp>(), bits), left);
		return;
	}
	const Gp source = gp(x);
	const Gp d = defGp(id);
	if (bmi2_) {
		cc.rorx(view(d, bits), view(source, bits), bits - left);
	} else {
		cc.mov(d, source);
		cc.rol(view(d, bits), left);
	}
}

void lowerNot(N op, uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	const unsigned ow = 64;
	bool reused = false;
	Gp d = destGp(id, inst.a, &reused);
	if (!reused) {
		cc.mov(d, gp(inst.a));
	}
	if (op == N::Not) {
		// logical not of a bool: flips the low bit
		cc.xor_(view(d, 32), 1);
	} else {
		cc.not_(view(d, ow));
		narrowResult(d, t);
	}
}

// ---- shifts -----------------------------------------------------------------------------------------------

void lowerShift(N op, uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	if (F().fusedCompare[id] != 0) {
		return; // part of a rotation or a bit test
	}
	const unsigned bits = bitsOf(t);
	const unsigned ow = opBitsOf(t);
	if (op == N::Shl && addressFusion_ && F().useCount[id] > 0 && F().scaledUses[id] == F().useCount[id]) {
		F().deferred[id] |= kScaledIndex;
		return;
	}
	const bool isLeft = op == N::Shl;
	const bool isUnsigned = !isLeft && nir::hasUnsignedBit(inst.flags);
	// a right shift pulls the bits above the width down, so the value is extended to the width of the shift first
	const auto count = constOf(inst.b);
	const bool threeOperands = bmi2_ && !count.has_value();
	bool reused = false;
	Gp d = destGp(id, inst.a, &reused);
	Gp source = d;
	if (!isLeft && bits < 32) {
		const auto src = gp(inst.a);
		if (isUnsigned) {
			bits == 8 ? cc.movzx(d.r32(), src.r8()) : cc.movzx(d.r32(), src.r16());
		} else {
			bits == 8 ? cc.movsx(d.r32(), src.r8()) : cc.movsx(d.r32(), src.r16());
		}
	} else if (threeOperands) {
		source = gp(inst.a);
	} else if (!reused) {
		cc.mov(d, gp(inst.a));
	}
	const auto dv = view(d, ow);
	if (count.has_value()) {
		// the amount is taken modulo the width (D10)
		const auto amount = static_cast<uint32_t>(*count & (bits - 1));
		if (amount != 0) {
			isLeft ? cc.shl(dv, amount) : isUnsigned ? cc.shr(dv, amount) : cc.sar(dv, amount);
			++foldedImmediates_;
			if (isUnsigned && bits < 64) {
				F().extended[id] = kSignExtended | kZeroExtended; // (a zero came in at the top)
			}
		}
	} else {
		Gp amount = gp(inst.b);
		if (bits < 32) {
			// the hardware masks the count modulo 32 for these registers, not modulo the width
			Gp masked = newInt32(cc);
			cc.mov(masked, view(amount, 32));
			cc.and_(masked, bits - 1);
			amount = masked.r64();
		}
		// x86 masks the count of 32- and 64-bit shifts by itself (mod 32, mod 64), as the width of the value
		if (threeOperands) {
			// any register holds the amount: a shift by cl moves whatever is in rcx away, and takes two cycles
			const auto sv = view(source, ow), av = view(amount, ow);
			isLeft ? cc.shlx(dv, sv, av) : isUnsigned ? cc.shrx(dv, sv, av) : cc.sarx(dv, sv, av);
			if (isLeft) {
				narrowResult(d, t);
			}
			return;
		}
		isLeft ? cc.shl(dv, amount.r8()) : isUnsigned ? cc.shr(dv, amount.r8()) : cc.sar(dv, amount.r8());
	}
	if (isLeft) {
		narrowResult(d, t);
	}
}

// ---- integer division -------------------------------------------------------------------------------------

void lowerDivision(N op, uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	if (isFp(t)) {
		if (op == N::Div) {
			return lowerFloatBinary(N::Div, id, inst);
		}
		// float rem is fmod, a call of a runtime helper
		Vec d = defXmm(id, t);
		FuncSignature sig;
		sig.set_ret(asmjitType(nir::makeTypeWord(t)));
		sig.add_arg(asmjitType(nir::makeTypeWord(t)));
		sig.add_arg(asmjitType(nir::makeTypeWord(t)));
		Vec a = xmm(inst.a), b = xmm(inst.b);
		InvokeNode* node = nullptr;
		void* helper = t == TypeId::F32 ? reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f32)
		                                : reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f64);
		cc.invoke(Out(node), reinterpret_cast<uint64_t>(helper), sig);
		node->set_arg(0, a);
		node->set_arg(1, b);
		node->set_ret(0, d);
		return;
	}
	const bool isUnsigned = nir::hasUnsignedBit(inst.flags);
	const bool checked = nir::isChecked(inst.flags);
	const unsigned bits = bitsOf(t);
	const unsigned ow = opBitsOf(t);
	const bool isDiv = op == N::Div;
	if (constantDivision_) {
		if (const auto c = constOf(inst.b); c.has_value() && !constOf(inst.a).has_value()) {
			const uint64_t divisor = extendBits(*c, bits, !isUnsigned);
			// 0 and -1 may throw, or are not reached
			if (divisor != 0 && (isUnsigned || divisor != ~uint64_t {0})) {
				++constantDivisions_;
				return lowerConstantDivision(isDiv, id, inst, t, isUnsigned, divisor);
			}
		}
	}
	Gp left = gp(inst.a), right = gp(inst.b);
	if (checked) {
		// the divisor is zero, or the signed minimum is divided by -1: a compare and a branch to a cold block that
		// throws (13 §5.10)
		Label cold = cc.new_label();
		cc.test(view(right, bits), view(right, bits));
		cc.jz(cold);
		if (!isUnsigned) {
			Label ok = cc.new_label();
			cc.cmp(view(right, bits), -1);
			cc.jne(ok);
			// a - 1 overflows exactly for the minimum of the type
			cc.cmp(view(left, bits), 1);
			cc.jo(cold);
			cc.bind(ok);
		}
		const auto target = unwindLabel(inst.c);
		F().cold.push_back([this, cold, target]() {
			cc.bind(cold);
			emitThrowArith();
			cc.jmp(target);
		});
	}
	// the division works on 32 or 64 bits: narrower operands are extended first
	Gp quot = newInt64(cc), rem = newInt64(cc);
	Gp divisor = right;
	if (bits < 32) {
		Gp extended = newInt64(cc);
		if (isUnsigned) {
			bits == 8 ? cc.movzx(quot.r32(), left.r8()) : cc.movzx(quot.r32(), left.r16());
			bits == 8 ? cc.movzx(extended.r32(), right.r8()) : cc.movzx(extended.r32(), right.r16());
		} else {
			bits == 8 ? cc.movsx(quot.r32(), left.r8()) : cc.movsx(quot.r32(), left.r16());
			bits == 8 ? cc.movsx(extended.r32(), right.r8()) : cc.movsx(extended.r32(), right.r16());
		}
		divisor = extended;
	} else {
		cc.mov(quot, left);
	}
	if (isUnsigned) {
		cc.xor_(rem.r32(), rem.r32());
		cc.div(view(rem, ow), view(quot, ow), view(divisor, ow));
	} else if (ow == 32) {
		cc.cdq(rem.r32(), quot.r32());
		cc.idiv(rem.r32(), quot.r32(), divisor.r32());
	} else {
		cc.cqo(rem.r64(), quot.r64());
		cc.idiv(rem.r64(), quot.r64(), divisor.r64());
	}
	F().regs[id] = isDiv ? quot : rem;
	narrowResult(F().regs[id].as<Gp>(), t);
}

/// `d op= bits` for a 64-bit `add`, `and`, ... of any constant.
template <class F64>
void withImmediate(uint64_t bits, F64&& emit) {
	const auto value = static_cast<int64_t>(bits);
	if (value >= INT32_MIN && value <= INT32_MAX) {
		emit(Imm(value));
	} else {
		emit(gpConst(bits));
	}
}

/// Division by a constant that is neither 0 nor -1: shifts for a power of two, else the upper bits of a product
/// (ConstantDivision.hpp). All of it runs on 64-bit registers with the dividend extended.
void lowerConstantDivision(bool isDiv, uint32_t id, const nir::Inst& inst, TypeId t, bool isUnsigned,
                           uint64_t divisor) {
	const unsigned bits = bitsOf(t);
	const bool negative = !isUnsigned && static_cast<int64_t>(divisor) < 0;
	const uint64_t magnitude = negative ? 0 - divisor : divisor;
	const bool powerOfTwo = std::has_single_bit(magnitude);
	const auto log = static_cast<unsigned>(std::countr_zero(magnitude));
	if (bits < 64) {
		F().extended[id] = isUnsigned ? kZeroExtended : kSignExtended;
	}
	const Gp left = gp(inst.a);
	Gp result = newInt64(cc);
	if (powerOfTwo && isUnsigned && !isDiv) {
		// the bits above the width are garbage in the dividend, and gone after the mask
		cc.mov(result, left);
		withImmediate(magnitude - 1, [&](const auto& mask) { cc.and_(result, mask); });
		F().regs[id] = result;
		return;
	}
	Gp x = left;
	if (bits < 64) {
		x = newInt64(cc);
		emitExtend(x, left, t, !isUnsigned);
	}
	if (powerOfTwo) {
		if (isUnsigned) {
			cc.mov(result, x);
			if (log != 0) {
				cc.shr(result, log);
			}
		} else if (log == 0) {
			isDiv ? cc.mov(result, x) : cc.xor_(result.r32(), result.r32());
		} else {
			// round toward zero: a negative dividend is moved up by divisor - 1 first
			cc.mov(result, x);
			if (log > 1) {
				cc.sar(result, 63);
			}
			cc.shr(result, 64 - log);
			cc.add(result, x);
			if (isDiv) {
				cc.sar(result, log);
			} else {
				withImmediate(~(magnitude - 1), [&](const auto& mask) { cc.and_(result, mask); });
			}
		}
		if (isDiv && negative) {
			cc.neg(result);
		}
		if (!isDiv && !isUnsigned && log != 0) {
			Gp remainder = newInt64(cc);
			cc.mov(remainder, x);
			cc.sub(remainder, result);
			result = remainder;
		}
		F().regs[id] = result;
		return;
	}
	// the quotient by the magnitude, still rounded down for a negative dividend
	const auto narrow = bits < 64 ? narrowMagic(magnitude, isUnsigned ? bits : bits - 1, !isUnsigned) : NarrowMagic {};
	if (narrow.fits) {
		if (narrow.multiplier <= INT32_MAX) {
			cc.imul(result, x, Imm(static_cast<int64_t>(narrow.multiplier)));
		} else {
			cc.mov(result, Imm(static_cast<int64_t>(narrow.multiplier)));
			cc.imul(result, x);
		}
		isUnsigned ? cc.shr(result, narrow.shift) : cc.sar(result, narrow.shift);
	} else {
		// a 32-bit value is far below the precision of the 64-bit reciprocal: its product needs no correction
		const auto wide = bits < 64    ? WideMagic {~uint64_t {0} / magnitude + 1, 0, false}
		                  : isUnsigned ? unsignedMagic(magnitude)
		                               : signedMagic(magnitude);
		Gp low = newInt64(cc);
		cc.mov(low, Imm(static_cast<int64_t>(wide.multiplier)));
		isUnsigned ? cc.mul(result, low, x) : cc.imul(result, low, x);
		unsigned shift = wide.shift;
		if (wide.add && isUnsigned) {
			Gp half = newInt64(cc);
			cc.mov(half, x);
			cc.sub(half, result);
			cc.shr(half, 1);
			cc.add(result, half);
			--shift;
		} else if (wide.add) {
			cc.add(result, x);
		}
		if (shift != 0) {
			isUnsigned ? cc.shr(result, shift) : cc.sar(result, shift);
		}
	}
	if (!isUnsigned) {
		Gp sign = newInt64(cc);
		cc.mov(sign, x);
		cc.shr(sign, 63);
		cc.add(result, sign);
	}
	if (isDiv) {
		if (negative) {
			cc.neg(result);
		}
	} else {
		// x - quotient * |d|, whatever the sign of the divisor
		withImmediate(magnitude, [&](const auto& factor) {
			if constexpr (std::is_same_v<std::decay_t<decltype(factor)>, Imm>) {
				cc.imul(result, result, factor);
			} else {
				cc.imul(result, factor);
			}
		});
		Gp remainder = newInt64(cc);
		cc.mov(remainder, x);
		cc.sub(remainder, result);
		result = remainder;
	}
	F().regs[id] = result;
}

/// The call of `nautilus_rt_throw_arith` through its capture thunk, which stores the exception for the pad.
void emitThrowArith() {
	FuncSignature sig;
	sig.set_ret(::asmjit::TypeId::kVoid);
	sig.add_arg(::asmjit::TypeId::kUIntPtr);
	Gp target = newIntPtr(cc);
	cc.mov(target, reinterpret_cast<uint64_t>(nirbackend::throwArithTarget()));
	InvokeNode* node = nullptr;
	cc.invoke(Out(node), reinterpret_cast<uint64_t>(nirbackend::throwArithThunk()), sig);
	node->set_arg(0, target);
}
