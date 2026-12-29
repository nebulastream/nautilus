// A part of A64NirLowering.cpp, which includes it in the middle of `Lowerer`: arithmetic, shifts and integer division.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- arithmetic -------------------------------------------------------------------------------------------

void lowerArithmetic(N op, uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	if (isFp(t)) {
		if (F().fusedCompare[id] != 0) {
			return; // a side of a select that is lowered as this operation on a choice
		}
		bool reused = false;
		Vec d = destVec(id, inst.a, t, &reused);
		const Vec a = vec(inst.a), b = vec(inst.b);
		op == N::Add ? cc.fadd(d, a, b) : op == N::Sub ? cc.fsub(d, a, b) : cc.fmul(d, a, b);
		return;
	}
	if (op == N::Add) {
		if (const Ref increment = incrementOf(inst); increment != nir::NONE) {
			return lowerIncrement(id, inst, increment);
		}
	}
	if (op == N::Add && (t == TypeId::Ptr || t == TypeId::I64)) {
		if (const auto parts = matchAddress(id)) {
			if (addressFusion_ && F().useCount[id] > 0 && F().addressUses[id] == F().useCount[id]) {
				F().deferred[id] |= kAddressPart;
				return;
			}
			return emitAddressAdd(id, *parts);
		}
	}
	if (op == N::Mul && addressFusion_ && F().useCount[id] > 0 && F().scaledUses[id] == F().useCount[id]) {
		F().deferred[id] |= kScaledIndex;
		return;
	}
	const unsigned ow = opBitsOf(t);
	Ref a = inst.a, b = inst.b;
	if (op != N::Sub && !constOf(b).has_value() && constOf(a).has_value()) {
		std::swap(a, b);
	}
	Gp d = destGp(id, a);
	const auto dv = view(d, ow);
	if (op == N::Mul) {
		if (const auto c = constOf(b);
		    c.has_value() && constFolding_ && *c > 1 && std::has_single_bit(*c) && (*c & maskOf(ow)) == *c) {
			cc.lsl(dv, view(gp(a), ow), Imm(std::countr_zero(*c)));
			++foldedImmediates_;
			narrowResult(d, t);
			return;
		}
		// by 2^k + 1 or 2^k - 1: an add or a subtraction of the shifted value, which is ready a cycle or two
		// before a product and needs no register for the constant
		if (const auto c = constOf(b); c.has_value() && constFolding_ && (*c & maskOf(ow)) == *c && *c > 2) {
			const Gp av = view(gp(a), ow);
			if (std::has_single_bit(*c - 1)) {
				cc.add(dv, av, av, a64::lsl(static_cast<uint32_t>(std::countr_zero(*c - 1))));
				++foldedImmediates_;
				narrowResult(d, t);
				return;
			}
			// (2^ow - 1 is -1: there is no shift by the width)
			if (std::has_single_bit(*c + 1) && static_cast<unsigned>(std::countr_zero(*c + 1)) < ow) {
				const Gp shifted = view(newInt64(cc), ow);
				cc.lsl(shifted, av, Imm(std::countr_zero(*c + 1)));
				cc.sub(dv, shifted, av);
				++foldedImmediates_;
				narrowResult(d, t);
				return;
			}
		}
		cc.mul(dv, view(gp(a), ow), view(gp(b), ow));
		narrowResult(d, t);
		return;
	}
	if (const auto c = constOf(b); c.has_value() && constFolding_) {
		emitAddConst(dv, view(gp(a), ow), *c, op == N::Sub, ow);
	} else if (op == N::Add) {
		cc.add(dv, view(gp(a), ow), view(gp(b), ow));
	} else {
		cc.sub(dv, view(gp(a), ow), view(gp(b), ow));
	}
	narrowResult(d, t);
}

/// A materialised address: one add with a shifted index, plus a constant.
void emitAddressAdd(uint32_t id, const AddressParts& parts) {
	// the register of an operand that dies here takes the result (a folded scaled index is read again by every
	// add that folds it, so its input dies here only when this add is the index's sole consumer)
	const bool foldsIndex = parts.scaledInput != nir::NONE && isScaledIndexDeferred(parts.offset);
	Ref dying = nir::NONE;
	for (const Ref candidate : {parts.base, foldsIndex ? parts.scaledInput : parts.offset}) {
		if (foldsIndex && candidate == parts.scaledInput && F().useCount[parts.offset] != 1) {
			continue;
		}
		if (dying == nir::NONE && canReuse(candidate)) {
			dying = candidate;
		}
	}
	emitAddressInto(destGp(id, dying), parts, foldsIndex);
}

void emitAddressInto(const Gp& d, const AddressParts& parts, bool foldsIndex) {
	Gp base = gp(parts.base);
	if (parts.offset == nir::NONE) {
		emitAddConst(d.x(), base.x(), static_cast<uint64_t>(static_cast<int64_t>(parts.disp)), false, 64);
		return;
	}
	if (isExtendedIndexDeferred(parts.offset)) {
		const auto index = extendedIndex(parts.offset);
		cc.add(d.x(), base.x(), index.reg.w(), index.by(0));
	} else if (foldsIndex && isExtendedIndexDeferred(parts.scaledInput)) {
		const auto index = extendedIndex(parts.scaledInput);
		cc.add(d.x(), base.x(), index.reg.w(), index.by(parts.shift));
	} else if (foldsIndex) {
		cc.add(d.x(), base.x(), gp(parts.scaledInput).x(), a64::lsl(parts.shift));
	} else {
		cc.add(d.x(), base.x(), gp(parts.offset).x());
	}
}

static bool isLogicalImm(uint64_t value, unsigned ow) {
	return arm::Utils::is_logical_imm(value & maskOf(ow), ow);
}

void lowerBitwise(N op, uint32_t id, const nir::Inst& inst) {
	if (const auto fused = F().fusedCompare[id]; fused != 0) {
		if (fused == kRotate) {
			lowerRotation(id, inst);
		} else if ((fused & kNotEmitted) == 0) {
			const auto test = emitCondition(id, false);
			cc.cset(defGp(id).w(), Imm(static_cast<uint32_t>(test.cond)));
		}
		return;
	}
	const auto t = static_cast<TypeId>(inst.type);
	const unsigned ow = opBitsOf(t);
	Ref a = inst.a, b = inst.b;
	if (!constOf(b).has_value() && constOf(a).has_value()) {
		std::swap(a, b);
	}
	Gp d = destGp(id, a);
	const auto dv = view(d, ow);
	const auto av = view(gp(a), ow);
	const bool isAnd = op == N::And || op == N::BAnd;
	const bool isOr = op == N::Or || op == N::BOr;
	if (const auto c = constOf(b); c.has_value() && constFolding_ && isLogicalImm(*c, ow)) {
		const Imm imm(*c & maskOf(ow));
		isAnd ? cc.and_(dv, av, imm) : isOr ? cc.orr(dv, av, imm) : cc.eor(dv, av, imm);
		++foldedImmediates_;
	} else {
		const auto bv = view(gp(b), ow);
		isAnd ? cc.and_(dv, av, bv) : isOr ? cc.orr(dv, av, bv) : cc.eor(dv, av, bv);
	}
}

/// The rotation that `id` and its two shifts are (markRotation).
void lowerRotation(uint32_t id, const nir::Inst& inst) {
	const auto& shift = F().insts[inst.a];
	const unsigned bits = bitsOf(static_cast<TypeId>(inst.type));
	const auto amount = static_cast<uint32_t>(*constOf(shift.b) & (bits - 1));
	const uint32_t right = static_cast<N>(shift.op) == N::Shr ? amount : bits - amount;
	const Gp source = gp(shift.a);
	cc.ror(view(defGp(id), bits), view(source, bits), Imm(right));
	++rotations_;
}

void lowerNot(N op, uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	const unsigned ow = opBitsOf(t);
	Gp d = destGp(id, inst.a);
	if (op == N::Not) {
		cc.eor(d.w(), gp(inst.a).w(), Imm(1));
	} else {
		cc.mvn(view(d, ow), view(gp(inst.a), ow));
		narrowResult(d, t);
	}
}

// ---- shifts -----------------------------------------------------------------------------------------------

void lowerShift(N op, uint32_t id, const nir::Inst& inst) {
	if (F().fusedCompare[id] != 0) {
		return; // part of a rotation or a bit test
	}
	const auto t = static_cast<TypeId>(inst.type);
	const unsigned bits = bitsOf(t);
	const unsigned ow = opBitsOf(t);
	const bool isLeft = op == N::Shl;
	if (isLeft && addressFusion_ && F().useCount[id] > 0 && F().scaledUses[id] == F().useCount[id]) {
		F().deferred[id] |= kScaledIndex;
		return;
	}
	const bool isUnsigned = !isLeft && nir::hasUnsignedBit(inst.flags);
	Gp d = destGp(id, inst.a);
	const auto dv = view(d, ow);
	Gp src = gp(inst.a);
	if (!isLeft && bits < 32) {
		// a right shift pulls the bits above the width down: extend first
		extendNarrow(d, src, bits, !isUnsigned);
		src = d;
	}
	if (const auto c = constOf(inst.b)) {
		const auto count = static_cast<uint32_t>(*c & (bits - 1));
		if (count == 0) {
			if (isLeft || bits >= 32) {
				cc.mov(dv, view(src, ow));
			}
		} else {
			isLeft       ? cc.lsl(dv, view(src, ow), Imm(count))
			: isUnsigned ? cc.lsr(dv, view(src, ow), Imm(count))
			             : cc.asr(dv, view(src, ow), Imm(count));
			++foldedImmediates_;
		}
	} else {
		Gp amount = gp(inst.b);
		if (bits < 32) {
			// the register forms take the count modulo 32, not modulo the width
			Gp masked = newInt64(cc);
			cc.and_(masked.w(), amount.w(), Imm(bits - 1));
			amount = masked;
		}
		// the register forms take the count modulo the register width, which is the width of 32- and 64-bit values
		isLeft       ? cc.lsl(dv, view(src, ow), view(amount, ow))
		: isUnsigned ? cc.lsr(dv, view(src, ow), view(amount, ow))
		             : cc.asr(dv, view(src, ow), view(amount, ow));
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
			bool reused = false;
			Vec d = destVec(id, inst.a, t, &reused);
			cc.fdiv(d, vec(inst.a), vec(inst.b));
			return;
		}
		Vec d = defVec(id, t);
		FuncSignature sig;
		sig.set_ret(asmjitType(nir::makeTypeWord(t)));
		sig.add_arg(asmjitType(nir::makeTypeWord(t)));
		sig.add_arg(asmjitType(nir::makeTypeWord(t)));
		Vec a = vec(inst.a), b = vec(inst.b);
		void* helper = t == TypeId::F32 ? reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f32)
		                                : reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f64);
		Gp target = newIntPtr(cc);
		cc.mov(target, reinterpret_cast<uint64_t>(helper));
		InvokeNode* node = nullptr;
		cc.invoke(Out(node), target, sig);
		node->set_arg(0, a);
		node->set_arg(1, b);
		node->set_ret(0, d);
		return;
	}
	const bool isUnsigned = nir::hasUnsignedBit(inst.flags);
	const bool checked = nir::isChecked(inst.flags);
	const unsigned bits = bitsOf(t);
	const unsigned ow = opBitsOf(t);
	if (constantDivision_) {
		if (const auto c = constOf(inst.b); c.has_value() && !constOf(inst.a).has_value()) {
			const uint64_t divisor = extendBits(*c, bits, !isUnsigned);
			// 0 and -1 may throw, or are not reached
			if (divisor != 0 && (isUnsigned || divisor != ~uint64_t {0})) {
				++constantDivisions_;
				return lowerConstantDivision(op == N::Div, id, inst, t, isUnsigned, divisor);
			}
		}
	}
	// the operands of the division, narrow ones extended
	Gp left = gp(inst.a), right = gp(inst.b);
	if (bits < 32) {
		Gp l = newInt64(cc), r = newInt64(cc);
		extendNarrow(l, left, bits, !isUnsigned);
		extendNarrow(r, right, bits, !isUnsigned);
		left = l;
		right = r;
	}
	if (checked) {
		// the divisor is zero, or the signed minimum is divided by -1: compare and branch to a cold block that
		// throws (13 §5.10)
		Label cold = cc.new_label();
		cc.cbz(view(right, ow), cold);
		if (!isUnsigned) {
			Label ok = cc.new_label();
			cc.cmn(view(right, ow), Imm(1));
			cc.b(CC::kNE, ok);
			if (bits >= 32) {
				// a - 1 overflows exactly for the minimum of the type
				cc.cmp(view(left, ow), Imm(1));
				cc.b(CC::kVS, cold);
			} else {
				cc.cmn(view(left, ow), Imm(uint64_t {1} << (bits - 1)));
				cc.b(CC::kEQ, cold);
			}
			cc.bind(ok);
		}
		const auto target = unwindLabel(inst.c);
		F().cold.push_back([this, cold, target]() {
			cc.bind(cold);
			emitThrowArith();
			cc.b(target);
		});
	}
	Gp d = defGp(id);
	if (op == N::Div) {
		isUnsigned ? cc.udiv(view(d, ow), view(left, ow), view(right, ow))
		           : cc.sdiv(view(d, ow), view(left, ow), view(right, ow));
	} else {
		// there is no remainder instruction: dividend - quotient * divisor
		Gp q = newInt64(cc);
		isUnsigned ? cc.udiv(view(q, ow), view(left, ow), view(right, ow))
		           : cc.sdiv(view(q, ow), view(left, ow), view(right, ow));
		cc.msub(view(d, ow), view(q, ow), view(right, ow), view(left, ow));
	}
	narrowResult(d, t);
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
	case 16:
		extendNarrow(dst, src, bitsOf(t), sign);
		break;
	default:
		sign ? cc.sxtw(dst.x(), src.w()) : cc.mov(dst.w(), src.w());
		break;
	}
}

/// Division by a constant that is neither 0 nor -1: shifts for a power of two, else the upper bits of a product
/// (ConstantDivision.hpp). All of it runs on X registers with the dividend extended.
void lowerConstantDivision(bool isDiv, uint32_t id, const nir::Inst& inst, TypeId t, bool isUnsigned,
                           uint64_t divisor) {
	const unsigned bits = bitsOf(t);
	const bool negative = !isUnsigned && static_cast<int64_t>(divisor) < 0;
	const uint64_t magnitude = negative ? 0 - divisor : divisor;
	const auto log = static_cast<unsigned>(std::countr_zero(magnitude));
	Gp x = gp(inst.a);
	if (bits < 64) {
		const Gp wide = newInt64(cc);
		emitExtend(wide, x, t, !isUnsigned);
		x = wide;
	}
	const Gp d = defGp(id);
	if (magnitude == 1) {
		isDiv ? cc.mov(d.x(), x.x()) : cc.mov(d.x(), Imm(0));
		return;
	}
	if (std::has_single_bit(magnitude)) {
		if (isUnsigned) {
			isDiv ? cc.lsr(d.x(), x.x(), Imm(log)) : cc.and_(d.x(), x.x(), Imm(magnitude - 1));
			return;
		}
		// round toward zero: a negative dividend is moved up by |divisor| - 1 first
		Gp sum = newInt64(cc);
		if (log == 1) {
			cc.add(sum.x(), x.x(), x.x(), a64::lsr(63));
		} else {
			Gp sign = newInt64(cc);
			cc.asr(sign.x(), x.x(), Imm(63));
			cc.add(sum.x(), x.x(), sign.x(), a64::lsr(64 - log));
		}
		if (isDiv) {
			cc.asr(d.x(), sum.x(), Imm(log));
			if (negative) {
				cc.neg(d.x(), d.x());
			}
		} else {
			cc.and_(sum.x(), sum.x(), Imm(~(magnitude - 1)));
			cc.sub(d.x(), x.x(), sum.x());
		}
		return;
	}
	Gp quotient = newInt64(cc);
	const auto narrow = bits < 64 ? narrowMagic(magnitude, isUnsigned ? bits : bits - 1, !isUnsigned) : NarrowMagic {};
	const auto wide = narrow.fits  ? WideMagic {narrow.multiplier, narrow.shift, false}
	                  : bits < 64  ? WideMagic {~uint64_t {0} / magnitude + 1, 0, false}
	                  : isUnsigned ? unsignedMagic(magnitude)
	                               : signedMagic(magnitude);
	const Gp multiplier = gpConst(wide.multiplier);
	if (narrow.fits) {
		cc.mul(quotient.x(), x.x(), multiplier.x());
	} else if (isUnsigned) {
		cc.umulh(quotient.x(), x.x(), multiplier.x());
	} else {
		cc.smulh(quotient.x(), x.x(), multiplier.x());
	}
	unsigned shift = wide.shift;
	if (wide.add && isUnsigned) {
		Gp rest = newInt64(cc);
		cc.sub(rest.x(), x.x(), quotient.x());
		cc.add(quotient.x(), quotient.x(), rest.x(), a64::lsr(1));
		--shift;
	} else if (wide.add) {
		cc.add(quotient.x(), quotient.x(), x.x());
	}
	if (shift != 0) {
		isUnsigned ? cc.lsr(quotient.x(), quotient.x(), Imm(shift)) : cc.asr(quotient.x(), quotient.x(), Imm(shift));
	}
	if (!isUnsigned) {
		cc.add(quotient.x(), quotient.x(), x.x(), a64::lsr(63));
	}
	if (!isDiv) {
		cc.msub(d.x(), quotient.x(), gpConst(magnitude).x(), x.x());
	} else if (negative) {
		cc.neg(d.x(), quotient.x());
	} else {
		cc.mov(d.x(), quotient.x());
	}
}

void emitThrowArith() {
	FuncSignature sig;
	sig.set_ret(::asmjit::TypeId::kVoid);
	sig.add_arg(::asmjit::TypeId::kUIntPtr);
	Gp target = newIntPtr(cc);
	cc.mov(target, reinterpret_cast<uint64_t>(nirbackend::throwArithTarget()));
	Gp thunk = newIntPtr(cc);
	cc.mov(thunk, reinterpret_cast<uint64_t>(nirbackend::throwArithThunk()));
	InvokeNode* node = nullptr;
	cc.invoke(Out(node), thunk, sig);
	node->set_arg(0, target);
}
