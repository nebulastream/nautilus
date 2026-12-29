// A part of TBCNirLowering.cpp, which includes it in the middle of `Lowering`: arithmetic, casts and memory.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- arithmetic -------------------------------------------------------------------------------------------

void lowerArithmetic(N op, uint32_t id, const nir::Inst& inst) {
	const Op base = op == N::Add ? Op::ADD_i8 : op == N::Sub ? Op::SUB_i8 : Op::MUL_i8;
	const auto type = static_cast<TypeId>(inst.type);
	if (op == N::Add && (type == TypeId::Ptr || type == TypeId::I64) && lowerIndexedAddress(id, inst)) {
		return;
	}
	const int index = familyIndex(type, false);
	// a small constant operand folds into the 16-bit immediate of the i32/i64 forms (`c` of the instruction)
	if (index == 2 || index == 3) {
		nir::Ref value = inst.a, constant = inst.b;
		if (inlining_) [[unlikely]] {
			value = argumentOf(value);
			constant = argumentOf(constant);
		}
		if (!nir::isConstRef(constant) && nir::isConstRef(value) && op != N::Sub) {
			std::swap(value, constant); // add and mul commute
		}
		int64_t imm;
		if (nir::isConstRef(constant) && !nir::isConstRef(value) && smallImmediate(constant, type, imm)) {
			if (op == N::Add && static_cast<N>(insts_[value].op) == N::Add && addsToPrevious(id, value, imm)) {
				return;
			}
			const auto l = reg(value);
			releaseOperands(id);
			const auto dst = defineResult(id);
			// (the next value of a counter: the whole register counts)
			const bool wide = index == 3 || extensionOf(id) != Extension::None;
			const Op immBase = op == N::Add ? Op::ADD_imm_i32 : op == N::Sub ? Op::SUB_imm_i32 : Op::MUL_imm_i32;
			const Op opcode = static_cast<Op>(opIndex(immBase) + (wide ? 1 : 0));
			emit(opcode, dst, l, static_cast<uint16_t>(imm));
			return;
		}
	}
	const auto l = reg(inst.a), r = reg(inst.b);
	releaseOperands(id);
	const auto dst = defineResult(id);
	if (op == N::Add && dst == l && l != r && accumulate(index, inst.b, r, l)) {
		return;
	}
	emit(family(base, index), dst, l, r);
}

bool addsImmediate(size_t position) const {
	const auto op = out_.code[position].op;
	return op == opIndex(Op::ADD_imm_i32) || op == opIndex(Op::ADD_imm_i64);
}
/// `x + 1 + 2`: adds the constant to the one of the instruction in front of `id`, if that computes `value` and
/// nothing else reads it. (An addition is neither an alias nor a parameter of an inlined function, whose registers
/// have more readers than their use counts tell.)
[[gnu::noinline]] bool addsToPrevious(uint32_t id, nir::Ref value, int64_t imm) {
	if (value + 1 != id || uses_.useCount(value) != 1 || lastBound_ == out_.code.size()) {
		return false;
	}
	const Instr previous = out_.code.back();
	const int64_t sum = imm + static_cast<int16_t>(previous.c);
	if (!addsImmediate(out_.code.size() - 1) || previous.a != values_[value].reg || sum < -32768 || sum > 32767) {
		return false;
	}
	releaseOperands(id);
	out_.code.back().a = defineResult(id);
	out_.code.back().c = static_cast<uint16_t>(sum);
	return true;
}

/// `sum = sum + x`, in the register `sum`: merges the addition into the instruction in front of it if that is the
/// load of an array element or the multiplication that computes `x`, and nothing else reads `x`.
bool accumulate(int type, nir::Ref value, uint16_t valueReg, uint16_t sum) {
	// (the second word of an instruction is a TRAP, which is neither)
	if (out_.code.empty() || out_.code.back().a != valueReg) {
		return false;
	}
	Instr& previous = out_.code.back();
	const bool multiplies = previous.op == opIndex(family(Op::MUL_i8, type));
	const int load = previous.op - opIndex(Op::LOADX_i8_i32);
	if (!multiplies && (load < 0 || load >= 18)) {
		return false;
	}
	static constexpr int kIndices[] = {-1, -1, 0, 1, -1, -1, -1, -1, 2, 3}; // i32 i64 f32 f64
	if (kIndices[type] < 0 || lastBound_ == out_.code.size() || !nir::isValueRef(value) || uses_.useCount(value) != 1 ||
	    values_[value].folded) {
		return false; // (a folded cast names the register of its operand, which may have other users)
	}
	if (program_.forJit && (previous.b == sum || previous.c == sum)) {
		return false; // the stencils keep the sum in a register of its own
	}
	if (multiplies) {
		previous.op = opIndex(family(Op::MULADD_i32, kIndices[type]));
	} else if (load % 6 == kIndices[type] + 2) {
		previous.op = opIndex(family(Op::ADDX_i32_i32, load / 6 * 5 + kIndices[type]));
	} else {
		return false;
	}
	previous.a = sum;
	return true;
}

/// Whether the constant `r` of integer type `type` is representable as the sign-extended 16-bit immediate.
bool smallImmediate(nir::Ref r, TypeId type, int64_t& value) const {
	const uint64_t bits = m_.consts.record(r).bits;
	value = type == TypeId::I32 ? static_cast<int64_t>(static_cast<int32_t>(bits)) : static_cast<int64_t>(bits);
	return value >= -32768 && value <= 32767;
}

/// The family index of a comparison, with the unsigned ordering of pointers and unsigned predicates applied.
int compareIndex(const nir::Inst& inst) const {
	const unsigned predicate = nir::cmpPredicate(inst.flags);
	const bool isUnsigned = nir::cmpIsUnsigned(inst.flags);
	const auto type = typeOfRef(inst.a);
	const bool unsignedOrder = isUnsigned || (type == TypeId::Ptr && predicate >= nir::CMP_LT);
	return familyIndex(type, unsignedOrder);
}

Op fusedBranchOp(const nir::Inst& cmp, bool inverted) const {
	return fusedOp(comparisonOf(cmp), inverted, Op::CJMP_EQ_i32);
}

/// The compare-and-branch or compare-and-select form of a comparison (`first` is the first one of its family), for
/// the opposite predicate if `inverted`, or COUNT. An equality has no signedness, so the unsigned types only have
/// the four orderings. The opposite of an ordering of floats is its negation, which only the branches have.
static Op fusedOp(const Comparison& comparison, bool inverted, Op first) {
	static constexpr unsigned opposite[] = {1, 0, 5, 4, 3, 2}; // eq ne lt le gt ge
	const unsigned given = comparison.predicate;
	const unsigned predicate = inverted ? opposite[given] : given;
	const int index = comparison.index;
	const bool wide = index == 3 || index == 7;
	if (index >= 8) {
		if (inverted && given >= 2) {
			return family(first, opIndex(Op::CJMP_NLT_f32) - opIndex(Op::CJMP_EQ_i32) +
			                         static_cast<int>(given - 2) * 2 + index - 8);
		}
		return family(first, opIndex(Op::CJMP_EQ_f32) - opIndex(Op::CJMP_EQ_i32) + static_cast<int>(predicate) * 2 +
		                         index - 8);
	}
	if (index != 2 && index != 3 && index != 6 && index != 7) {
		return Op::COUNT;
	}
	if (index <= 3 || predicate < 2) {
		return family(first, static_cast<int>(predicate * 2) + (wide ? 1 : 0));
	}
	return family(first, 12 + static_cast<int>(predicate - 2) * 2 + (wide ? 1 : 0));
}

void lowerCompare(uint32_t id, const nir::Inst& inst) {
	const unsigned predicate = nir::cmpPredicate(inst.flags);
	const bool isUnsigned = nir::cmpIsUnsigned(inst.flags);
	const auto type = typeOfRef(inst.a);
	// a pointer orders as unsigned 64-bit; equality does not care
	const bool unsignedOrder = isUnsigned || (type == TypeId::Ptr && predicate >= nir::CMP_LT);
	const auto index = familyIndex(type, unsignedOrder);
	const auto l = reg(inst.a), r = reg(inst.b);
	releaseOperands(id);
	const auto dst = defineResult(id);
	emit(static_cast<Op>(opIndex(Op::EQ_i8) + static_cast<int>(predicate) * 10 + index), dst, l, r);
}

/// A range check whose result is needed as a bool.
void lowerRangeCheck(uint32_t id, N op, const RangeCheck& range) {
	const auto comparison = emitRange(range);
	const Op compare =
	    static_cast<Op>(opIndex(Op::EQ_i8) + static_cast<int>(comparison.predicate) * 10 + comparison.index);
	if (range.rest == nir::NONE) {
		releaseOperands(id);
		emit(compare, defineResult(id), comparison.l, comparison.r);
		return;
	}
	emit(compare, scratch(0), comparison.l, comparison.r);
	const auto rest = reg(range.rest);
	releaseOperands(id);
	emit(op == N::And ? Op::AND_b : Op::OR_b, defineResult(id), rest, scratch(0));
}

void lowerShift(N op, uint32_t id, const nir::Inst& inst) {
	const auto type = static_cast<TypeId>(inst.type);
	const bool isUnsigned = op == N::Shr && nir::hasUnsignedBit(inst.flags);
	const auto index = familyIndex(type, isUnsigned);
	const unsigned bits = bitWidth(type);
	const auto value = reg(inst.a);
	// the amount is taken modulo the bit width (D10), by the instruction
	const uint16_t amount =
	    nir::isConstRef(inst.b) ? constSlot(m_.consts.record(inst.b).bits & (bits - 1)) : reg(inst.b);
	releaseOperands(id);
	const auto dst = defineResult(id);
	emit(family(op == N::Shl ? Op::SHL_i8 : Op::SHR_i8, index), dst, value, amount);
}

/// Where an exception raised at an instruction with unwind entry `unwind` continues: its landing pad, or the exit
/// of the function.
uint32_t unwindLabel(uint32_t unwind) {
	return unwind == nir::NO_CLEANUP ? exitLabel() : labelOf(unwind);
}

void lowerDivision(N op, uint32_t id, const nir::Inst& inst) {
	const auto type = static_cast<TypeId>(inst.type);
	if (nir::isFloat(type)) {
		const auto l = reg(inst.a), r = reg(inst.b);
		const auto dst = defineResult(id);
		if (op == N::Div) {
			emit(family(Op::DIV_i8, familyIndex(type, false)), dst, l, r);
		} else {
			emitHelperCall(type == TypeId::F32 ? reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f32)
			                                   : reinterpret_cast<void*>(&nirbackend::nautilus_rt_fmod_f64),
			               {type == TypeId::F32 ? Type::f32 : Type::f64, type == TypeId::F32 ? Type::f32 : Type::f64},
			               {l, r}, type == TypeId::F32 ? Type::f32 : Type::f64, dst);
		}
		return;
	}
	const bool isUnsigned = nir::hasUnsignedBit(inst.flags);
	bool checked = nir::isChecked(inst.flags);
	if (nir::isConstRef(inst.b)) {
		const auto divisor = extended(m_.consts.record(inst.b).bits, bitWidth(type), !isUnsigned);
		// 0 and -1 may throw, or are not reached
		if (divisor != 0 && (isUnsigned || divisor != ~uint64_t {0})) {
			if (nir::isValueRef(inst.a) && lowerConstantDivision(op == N::Div, id, inst, isUnsigned, divisor)) {
				return;
			}
			checked = false;
		}
	}
	const auto index = familyIndex(type, isUnsigned);
	const auto l = reg(inst.a), r = reg(inst.b);
	if (checked) {
		// a zero divisor, or the signed minimum divided by -1, takes the cold path that throws (13 §5.10)
		const auto cold = newLabel();
		const auto target = unwindLabel(inst.c);
		cold_.push_back([this, cold, target]() {
			bind(cold);
			emitThrowArith();
			jump(target);
		});
		const auto dst = defineResult(id);
		fixups_.push_back({static_cast<uint32_t>(out_.code.size()), cold, Fixup::Field::SecondWord});
		emit(family(op == N::Div ? Op::DIVC_i8 : Op::MODC_i8, index), dst, l, r);
		emit(Op::TRAP);
		return;
	}
	const auto dst = defineResult(id);
	emit(family(op == N::Div ? Op::DIV_i8 : Op::MOD_i8, index), dst, l, r);
}

static uint64_t extended(uint64_t value, unsigned bits, bool isSigned) {
	const unsigned unused = 64 - bits;
	return isSigned ? static_cast<uint64_t>(static_cast<int64_t>(value << unused) >> unused)
	                : value << unused >> unused;
}

/// Division by a constant that is neither 0 nor -1: shifts for a power of two, else the upper bits of a product
/// (ConstantDivision.hpp). That takes several instructions, which pay off in stitched code only; the interpreter
/// just gets the forms that are one, and otherwise divides (false).
bool lowerConstantDivision(bool isDiv, uint32_t id, const nir::Inst& inst, bool isUnsigned, uint64_t divisor) {
	const auto type = static_cast<TypeId>(inst.type);
	const unsigned bits = bitWidth(type);
	const bool negative = !isUnsigned && static_cast<int64_t>(divisor) < 0;
	const uint64_t magnitude = negative ? 0 - divisor : divisor;
	const bool powerOfTwo = std::has_single_bit(magnitude);
	const auto log = static_cast<unsigned>(std::countr_zero(magnitude));
	const auto value = reg(inst.a);
	if (powerOfTwo && isUnsigned) {
		const auto constant = constSlot(isDiv ? log : magnitude - 1);
		releaseOperands(id);
		const auto dst = defineResult(id);
		emit(family(isDiv ? Op::SHR_i8 : Op::BAND_i8, familyIndex(type, isDiv)), dst, value, constant);
		return true;
	}
	if (!program_.forJit) {
		return false;
	}

	// 64-bit operations on three temporaries, most of them in place; the last one writes the result, which may
	// share a register with the dividend
	const auto apply = [&](uint16_t to, Op op, uint16_t l, uint16_t r) {
		emit(op, to, l, r);
	};
	const uint16_t quotient = scratch(0), other = scratch(1);
	uint16_t x = value;
	if (bits < 64) {
		x = scratch(2);
		apply(x, static_cast<Op>(opIndex(Op::CAST_i8_i8) + familyIndex(type, isUnsigned) * 10 + (isUnsigned ? 7 : 3)),
		      value, 0);
	}
	const Op shiftRight = isUnsigned ? Op::SHR_ui64 : Op::SHR_i64;
	if (powerOfTwo && log == 0) { // the smallest divisor of a signed type with a positive magnitude
		const auto dst = defineResult(id);
		emit(isDiv ? Op::MOV : Op::BXOR_i64, dst, value, isDiv ? uint16_t {0} : value);
		return true;
	} else if (powerOfTwo) {
		// round toward zero: a negative dividend is moved up by divisor - 1 first
		apply(quotient, Op::SHR_i64, x, constSlot(63));
		apply(quotient, Op::SHR_ui64, quotient, constSlot(64 - log));
		apply(quotient, Op::ADD_i64, quotient, x);
		if (!isDiv) {
			apply(quotient, Op::BAND_i64, quotient, constSlot(~(magnitude - 1)));
			apply(quotient, Op::SUB_i64, x, quotient);
			out_.code.back().a = defineResult(id);
			return true;
		}
		apply(quotient, Op::SHR_i64, quotient, constSlot(log));
	} else {
		// the quotient by the magnitude, still rounded down for a negative dividend
		const auto narrow =
		    bits < 64 ? narrowMagic(magnitude, isUnsigned ? bits : bits - 1, !isUnsigned) : NarrowMagic {};
		if (narrow.fits) {
			apply(quotient, Op::MUL_i64, x, constSlot(narrow.multiplier));
			apply(quotient, shiftRight, quotient, constSlot(narrow.shift));
		} else {
			// a 32-bit value is far below the precision of the 64-bit reciprocal: its product needs no correction
			const auto wide = bits < 64    ? WideMagic {~uint64_t {0} / magnitude + 1, 0, false}
			                  : isUnsigned ? unsignedMagic(magnitude)
			                               : signedMagic(magnitude);
			apply(quotient, isUnsigned ? Op::MULHI_ui64 : Op::MULHI_i64, x, constSlot(wide.multiplier));
			unsigned shift = wide.shift;
			if (wide.add && isUnsigned) {
				apply(other, Op::SUB_i64, x, quotient);
				apply(other, Op::SHR_ui64, other, constSlot(1));
				apply(quotient, Op::ADD_i64, quotient, other);
				--shift;
			} else if (wide.add) {
				apply(quotient, Op::ADD_i64, quotient, x);
			}
			if (shift != 0) {
				apply(quotient, shiftRight, quotient, constSlot(shift));
			}
		}
		if (!isUnsigned) {
			apply(other, Op::SHR_ui64, x, constSlot(63));
			apply(quotient, Op::ADD_i64, quotient, other);
		}
	}
	if (!isDiv) {
		// x - quotient * |d|, whatever the sign of the divisor
		if (magnitude <= 32767) {
			apply(quotient, Op::MUL_imm_i64, quotient, static_cast<uint16_t>(magnitude));
		} else {
			apply(quotient, Op::MUL_i64, quotient, constSlot(magnitude));
		}
		apply(quotient, Op::SUB_i64, x, quotient);
	} else if (negative) {
		apply(quotient, Op::SUB_i64, constSlot(0), quotient);
	}
	// (an unsigned 64-bit quotient may need no more than the product)
	out_.code.back().a = defineResult(id);
	return true;
}

/// The call of `nautilus_rt_throw_arith` through its capture thunk, which stores the exception for the pad.
void emitThrowArith() {
	CallSite site;
	site.target = nirbackend::throwArithThunk();
	site.returnType = Type::v;
	site.argTypes = {Type::ptr};
	site.argRegs = {constSlot(reinterpret_cast<uint64_t>(nirbackend::throwArithTarget()))};
	emitExternalCall(kNoReg, std::move(site));
}

// ---- casts ------------------------------------------------------------------------------------------------

void lowerCast(uint32_t id, const nir::Inst& inst) {
	const auto kind = nir::castKind(inst.flags);
	const auto from = typeOfRef(inst.a);
	const auto to = static_cast<TypeId>(inst.type);
	const auto src = reg(inst.a);
	releaseOperands(id);
	const auto dst = defineResult(id);
	if (widensI32(inst) && isExtendedAlready(inst)) {
		return emitMove(dst, src);
	}
	auto castOp = [&](int srcIndex, int dstIndex) {
		emit(static_cast<Op>(opIndex(Op::CAST_i8_i8) + srcIndex * 10 + dstIndex), dst, src);
	};
	switch (kind) {
	case nir::CastKind::Sext:
		if (from == TypeId::Bool) {
			// 0 or -1: zero-extend, then negate
			const auto widened = scratch(0);
			emit(static_cast<Op>(opIndex(Op::CAST_ui8_i8) + familyIndex(to, false)), widened, src);
			emit(family(Op::SUB_i8, familyIndex(to, false)), dst, constSlot(0), widened);
			return;
		}
		castOp(familyIndex(from, false), familyIndex(to, false));
		return;
	case nir::CastKind::Zext:
		castOp(familyIndex(from, true), familyIndex(to, true));
		return;
	case nir::CastKind::Trunc:
		castOp(familyIndex(from, false), familyIndex(to, false));
		return;
	case nir::CastKind::SiToFp:
		castOp(familyIndex(from, false), familyIndex(to, false));
		return;
	case nir::CastKind::UiToFp:
		castOp(familyIndex(from, true), familyIndex(to, false));
		return;
	case nir::CastKind::FpToSi:   // fptosi
	case nir::CastKind::FpToUi: { // fptoui: saturating (D11)
		const int width = familyIndex(to, kind == nir::CastKind::FpToUi);
		if (width >= 8) {
			throw NotImplementedException("tbc: unsupported float to integer cast");
		}
		emit(family(from == TypeId::F32 ? Op::FTOI_f32_i8 : Op::FTOI_f64_i8, width), dst, src);
		return;
	}
	case nir::CastKind::FpExt:
	case nir::CastKind::FpTrunc:
		castOp(familyIndex(from, false), familyIndex(to, false));
		return;
	case nir::CastKind::Bitcast: // bitcast
	case nir::CastKind::PtrToInt:
	case nir::CastKind::IntToPtr:
		emit(Op::MOV, dst, src);
		return;
	default:
		throw RuntimeException("tbc: an invalid cast kind");
	}
}

// ---- memory -----------------------------------------------------------------------------------------------

Op memoryOp(Op base, TypeId type) const {
	if (type == TypeId::Bool) {
		return family(base, 10);
	}
	return family(base, familyIndex(type, false));
}
