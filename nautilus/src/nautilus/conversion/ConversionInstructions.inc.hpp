// A part of Conversion.cpp, which includes it in the middle of `FunctionConverter`: instructions and terminators, with
// simplification. Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- instructions -----------------------------------------------------------------------------------------------

uint32_t FunctionConverter::makeEdge(uint32_t from, uint32_t to) {
	dynEdges_.push_back({from, to});
	auto id = static_cast<uint32_t>(dynEdges_.size() - 1);
	auto slot = states_[to].incomingCount++;
	incomingEdges_[preds_.start[to] + slot] = id;
	edgeSlot_.push_back(slot);
	return id;
}

uint32_t FunctionConverter::padFor(const std::vector<std::pair<uint32_t, Ref>>& entries) {
	auto it = padIndex_.find(entries);
	if (it != padIndex_.end()) {
		return it->second;
	}
	pads_.push_back(Pad {entries});
	auto index = static_cast<uint32_t>(pads_.size() - 1);
	padIndex_.emplace(entries, index);
	return index;
}

uint32_t FunctionConverter::convertUnwind(uint32_t b, uint32_t cleanupOffset) {
	const uint32_t* list = pre().extra.data() + cleanupOffset;
	if (list[0] == 0) {
		return NO_CLEANUP;
	}
	std::vector<std::pair<uint32_t, Ref>> entries;
	entries.reserve(list[0]);
	for (uint32_t i = 0; i < list[0]; ++i) {
		entries.emplace_back(list[1 + 2 * i], operand(list[2 + 2 * i], b));
	}
	return padFor(entries);
}

Ref FunctionConverter::simplify(Inst& ni) {
	using namespace semantics;
	auto op = static_cast<Op>(ni.op);
	const auto type = static_cast<TypeId>(ni.type);
	auto isC = [&](Ref r) {
		return isConstRef(r);
	};
	auto bitsOf = [&](Ref r) {
		return out().consts.record(r).bits;
	};
	auto make = [&](uint64_t bits, TypeId t, std::initializer_list<Ref> from) -> Ref {
		auto provenance = Provenance::Literal;
		for (auto r : from) {
			if (isC(r)) {
				provenance = leastTrusted(provenance, static_cast<Provenance>(out().consts.record(r).provenance));
			}
		}
		return out().consts.intern(t, provenance, bits);
	};
	const bool integer = type == TypeId::I8 || type == TypeId::I16 || type == TypeId::I32 || type == TypeId::I64;
	const bool isBool = type == TypeId::Bool;

	switch (op) {
	case Op::Add:
	case Op::Sub:
	case Op::Mul:
	case Op::Div:
	case Op::Rem:
	case Op::And:
	case Op::Or:
	case Op::BAnd:
	case Op::BOr:
	case Op::BXor:
	case Op::Shl:
	case Op::Shr: {
		if (integer || type == TypeId::Ptr) {
			const Ref other = isC(ni.b) ? ni.a : isC(ni.a) ? ni.b : NONE;
			if (isTemp(other) && temps_[other].kind == Kind::Inst &&
			    combines(op, static_cast<Op>(temps_[other].inst.op))) {
				combineConstants(ni);
				op = static_cast<Op>(ni.op); // a difference became the sum with the negated constant
			}
		}
		if (type == TypeId::Ptr) {
			return isC(ni.b) && bitsOf(ni.b) == 0 ? ni.a : NONE;
		}
		if (isC(ni.a) && isC(ni.b)) {
			if (auto r = evalBinary(op, ni.flags, type, bitsOf(ni.a), bitsOf(ni.b))) {
				return make(*r, type, {ni.a, ni.b});
			}
			// a division that throws stays, as the unconditional throw (see simplifyDivision)
			return op == Op::Div || op == Op::Rem ? simplifyDivision(ni) : NONE;
		}
		if (op == Op::Div || op == Op::Rem) {
			return simplifyDivision(ni);
		}
		if (!integer && !isBool) {
			return NONE; // floats: no algebra (IEEE keeps x + 0.0 and x * 1.0 apart from x for -0.0 and NaN payloads)
		}
		if (ni.a == ni.b && (op == Op::And || op == Op::Or || op == Op::BAnd || op == Op::BOr)) {
			return ni.a;
		}
		const bool aZero = isC(ni.a) && canon(bitsOf(ni.a), type) == 0;
		const bool bZero = isC(ni.b) && canon(bitsOf(ni.b), type) == 0;
		const bool aOne = isC(ni.a) && canon(bitsOf(ni.a), type) == 1;
		const bool bOne = isC(ni.b) && canon(bitsOf(ni.b), type) == 1;
		const bool aOnes = isC(ni.a) && canon(bitsOf(ni.a), type) == mask(type);
		const bool bOnes = isC(ni.b) && canon(bitsOf(ni.b), type) == mask(type);
		switch (op) {
		case Op::Add:
			return bZero ? ni.a : aZero ? ni.b : NONE;
		case Op::Sub:
			return bZero ? ni.a : NONE;
		case Op::Mul:
			if (aZero || bZero) {
				return make(0, type, {ni.a, ni.b});
			}
			return bOne ? ni.a : aOne ? ni.b : NONE;
		case Op::BAnd:
			if (aZero || bZero) {
				return make(0, type, {ni.a, ni.b});
			}
			return bOnes ? ni.a : aOnes ? ni.b : NONE;
		case Op::BOr:
			if (aOnes || bOnes) {
				return make(mask(type), type, {ni.a, ni.b});
			}
			return bZero ? ni.a : aZero ? ni.b : NONE;
		case Op::BXor:
			return bZero ? ni.a : aZero ? ni.b : NONE;
		case Op::Shl:
		case Op::Shr:
			return bZero ? ni.a : NONE;
		case Op::And:
			if (aZero || bZero) {
				return make(0, type, {ni.a, ni.b});
			}
			return bOne ? ni.a : aOne ? ni.b : NONE;
		case Op::Or:
			if (aOne || bOne) {
				return make(1, type, {ni.a, ni.b});
			}
			return bZero ? ni.a : aZero ? ni.b : NONE;
		default:
			return NONE;
		}
	}
	case Op::FNeg:
	case Op::Not:
	case Op::BNot:
		if (isC(ni.a)) {
			if (auto r = evalUnary(op, type, bitsOf(ni.a))) {
				return make(*r, type, {ni.a});
			}
		}
		return NONE;
	case Op::Cmp: {
		const auto operandType = typeOfRef(ni.a);
		if (isC(ni.a) && isC(ni.b)) {
			return make(evalCompare(ni.flags, bitsOf(ni.a), bitsOf(ni.b), operandType), TypeId::Bool, {ni.a, ni.b});
		}
		// the same integer value on both sides (a float may be NaN)
		if (ni.a == ni.b && !isFloatType(operandType) && !isC(ni.a)) {
			const unsigned predicate = nir::cmpPredicate(ni.flags);
			return make(predicate == nir::CMP_EQ || predicate == nir::CMP_LE || predicate == nir::CMP_GE ? 1 : 0,
			            TypeId::Bool, {});
		}
		return NONE;
	}
	case Op::Select:
		if (isC(ni.a)) {
			return (bitsOf(ni.a) & 1) ? ni.b : ni.c;
		}
		return ni.b == ni.c ? ni.b : NONE;
	case Op::Cast: {
		if (isC(ni.a)) {
			const auto from = typeOfRef(ni.a);
			if (from != TypeId::Ptr && type != TypeId::Ptr) {
				if (auto r = evalCast(ni.flags & nir::CAST_KIND_MASK, bitsOf(ni.a), from, type)) {
					return make(*r, type, {ni.a});
				}
			}
		}
		return NONE;
	}
	default:
		return NONE;
	}
}

void FunctionConverter::combineConstants(Inst& ni) {
	const auto op = static_cast<Op>(ni.op);
	const bool sum = op == Op::Add || op == Op::Sub;
	// the value and the constant of `value op constant`; the constant is on the left at most of a commutative integer
	// operation (13 §5.1: a pointer is the left operand of an `add`)
	const auto split = [&](const Inst& inst, Ref& value, Ref& constant) {
		value = inst.a;
		constant = inst.b;
		if (isConstRef(value) && static_cast<Op>(inst.op) != Op::Sub && static_cast<TypeId>(inst.type) != TypeId::Ptr) {
			std::swap(value, constant);
		}
		return isTemp(value) && isConstRef(constant);
	};
	Ref outer = NONE, outerConstant = NONE, inner = NONE, innerConstant = NONE;
	if (!split(ni, outer, outerConstant)) {
		return;
	}
	const auto& from = temps_[outer].inst;
	const auto fromOp = static_cast<Op>(from.op);
	if (from.type != ni.type || !split(from, inner, innerConstant)) {
		return;
	}
	const auto first = out().consts.record(innerConstant);
	const auto second = out().consts.record(outerConstant);
	const auto type = static_cast<TypeId>(second.type);
	if (static_cast<TypeId>(first.type) != type) {
		return;
	}
	// a sum is an addition of both constants, each negated if it is subtracted
	const auto term = [&](Op o, uint64_t bits) {
		return o == Op::Sub ? uint64_t {0} - bits : bits;
	};
	const auto bits = sum ? semantics::evalBinary(Op::Add, 0, type, term(fromOp, first.bits), term(op, second.bits))
	                      : semantics::evalBinary(op, 0, type, first.bits, second.bits);
	if (!bits) {
		return;
	}
	ni.op = static_cast<uint16_t>(sum ? Op::Add : op);
	ni.a = resolve(inner);
	ni.b = out().consts.intern(
	    type, leastTrusted(static_cast<Provenance>(first.provenance), static_cast<Provenance>(second.provenance)),
	    *bits);
	++stats().combinedConstants;
}

FunctionConverter::URange FunctionConverter::urangeOf(Ref r, int depth) const {
	using namespace semantics;
	const TypeId t = typeOfRef(r);
	const uint64_t full = mask(t);
	const URange any {0, full};
	if (isConstRef(r)) {
		const auto v = canon(out().consts.record(r).bits, t);
		return {v, v};
	}
	if (!isTemp(r)) {
		return any;
	}
	r = resolve(r);
	if (isConstRef(r)) {
		const auto v = canon(out().consts.record(r).bits, t);
		return {v, v};
	}
	if (depth <= 0 || temps_[r].kind != Kind::Inst || t == TypeId::Ptr || isFloatType(t)) {
		return any;
	}
	const Inst& i = temps_[r].inst;
	auto constantAmount = [&](Ref amount, uint64_t& k) {
		if (!isConstRef(amount)) {
			return false;
		}
		k = canon(out().consts.record(amount).bits, t) % widthOf(t);
		return true;
	};
	switch (static_cast<Op>(i.op)) {
	case Op::Cast: {
		const auto from = typeOfRef(i.a);
		if (from == TypeId::Ptr || isFloatType(from)) {
			return any;
		}
		const auto ra = urangeOf(i.a, depth - 1);
		switch (nir::castKind(i.flags)) {
		case nir::CastKind::Zext: // zext: the same unsigned value
			return ra;
		case nir::CastKind::Sext: // sext: the same value where the operand is not negative
			return ra.hi < (1ull << (widthOf(from) - 1)) ? ra : any;
		case nir::CastKind::Trunc: // trunc: the same value where it fits
			return ra.hi <= full ? ra : any;
		default:
			return any;
		}
	}
	case Op::BAnd: {
		const auto ra = urangeOf(i.a, depth - 1), rb = urangeOf(i.b, depth - 1);
		return {0, std::min(ra.hi, rb.hi)};
	}
	case Op::BOr: {
		// no bit is cleared, so the result is at least each operand, and below the next power of two above both
		const auto ra = urangeOf(i.a, depth - 1), rb = urangeOf(i.b, depth - 1);
		const uint64_t top = std::max(ra.hi, rb.hi);
		const uint64_t cap = top == 0 ? 0 : (~0ull >> std::countl_zero(top));
		return {std::max(ra.lo, rb.lo), cap & full};
	}
	case Op::Add: {
		const auto ra = urangeOf(i.a, depth - 1), rb = urangeOf(i.b, depth - 1);
		uint64_t lo, hi;
		if (__builtin_add_overflow(ra.lo, rb.lo, &lo) || __builtin_add_overflow(ra.hi, rb.hi, &hi) || hi > full) {
			return any; // may wrap
		}
		return {lo, hi};
	}
	case Op::Mul: {
		const auto ra = urangeOf(i.a, depth - 1), rb = urangeOf(i.b, depth - 1);
		uint64_t lo, hi;
		if (__builtin_mul_overflow(ra.lo, rb.lo, &lo) || __builtin_mul_overflow(ra.hi, rb.hi, &hi) || hi > full) {
			return any;
		}
		return {lo, hi};
	}
	case Op::Shr: {
		uint64_t k;
		if (!nir::hasUnsignedBit(i.flags) || !constantAmount(i.b, k)) {
			return any;
		}
		const auto ra = urangeOf(i.a, depth - 1);
		return {ra.lo >> k, ra.hi >> k};
	}
	case Op::Shl: {
		uint64_t k;
		if (!constantAmount(i.b, k)) {
			return any;
		}
		const auto ra = urangeOf(i.a, depth - 1);
		return ra.hi <= (full >> k) ? URange {ra.lo << k, ra.hi << k} : any;
	}
	case Op::Div:
	case Op::Rem: {
		if (!nir::hasUnsignedBit(i.flags)) {
			return any;
		}
		const auto ra = urangeOf(i.a, depth - 1);
		if (static_cast<Op>(i.op) == Op::Div) {
			return {0, ra.hi};
		}
		const auto rb = urangeOf(i.b, depth - 1);
		return {0, rb.hi == 0 ? ra.hi : std::min(ra.hi, rb.hi - 1)};
	}
	case Op::Select: {
		const auto rb = urangeOf(i.b, depth - 1), rc = urangeOf(i.c, depth - 1);
		return {std::min(rb.lo, rc.lo), std::max(rb.hi, rc.hi)};
	}
	default:
		return any;
	}
}

bool FunctionConverter::divisionProvenSafe(const Inst& ni, bool isUnsigned, TypeId type) const {
	using namespace semantics;
	const auto divisor = urangeOf(ni.b, 4);
	if (divisor.lo == 0) {
		return false; // may be 0
	}
	if (isUnsigned || divisor.hi < mask(type)) {
		return true; // not 0, and (signed) not -1
	}
	// the divisor may be -1: the division is still safe if the dividend cannot be the minimum
	const auto dividend = urangeOf(ni.a, 4);
	const uint64_t minimum = 1ull << (widthOf(type) - 1);
	return dividend.hi < minimum || dividend.lo > minimum;
}

/// The folding of an integer or float `div`/`rem` (D10, 06 §4): kept out of `simplify`, whose path for the other
/// operations is the hot one.
Ref FunctionConverter::simplifyDivision(Inst& ni) {
	using namespace semantics;
	const auto op = static_cast<Op>(ni.op);
	const auto type = static_cast<TypeId>(ni.type);
	auto isC = [&](Ref r) {
		return isConstRef(r);
	};
	auto bitsOf = [&](Ref r) {
		return out().consts.record(r).bits;
	};
	auto make = [&](uint64_t bits, TypeId t, std::initializer_list<Ref> from) -> Ref {
		auto provenance = Provenance::Literal;
		for (auto r : from) {
			if (isC(r)) {
				provenance = leastTrusted(provenance, static_cast<Provenance>(out().consts.record(r).provenance));
			}
		}
		return out().consts.intern(t, provenance, bits);
	};
	if (isC(ni.a) && isC(ni.b)) {
		if (auto r = evalBinary(op, ni.flags, type, bitsOf(ni.a), bitsOf(ni.b))) {
			return make(*r, type, {ni.a, ni.b});
		}
		// a division that throws stays, as the unconditional throw: the minimum divided by -1 becomes a division by 0,
		// which every backend and the folding below recognize
		if (nir::isChecked(ni.flags) && canon(bitsOf(ni.b), type) != 0 && !keepsThrowingOperands()) {
			ni.a = make(0, type, {});
			ni.b = make(0, type, {});
			++stats().throwingDivisions;
		}
		return NONE;
	}
	if (isFloatType(type)) {
		return NONE;
	}
	const bool isUnsigned = nir::hasUnsignedBit(ni.flags);
	if (isC(ni.b) && canon(bitsOf(ni.b), type) == 0) {
		// a divisor of 0 throws whatever the dividend is: the instruction is the unconditional throw, and
		// does not keep its dividend alive (13 §5.10; NIR 1.0 has no terminator that does not return)
		if (nir::isChecked(ni.flags) && (!isC(ni.a) || canon(bitsOf(ni.a), type) != 0) && !keepsThrowingOperands()) {
			ni.a = make(0, type, {});
			++stats().throwingDivisions;
		}
		return NONE;
	}
	if (isC(ni.b) && divisorIsAlwaysSafe(isUnsigned, type, bitsOf(ni.b))) {
		// a divisor that makes every division safe needs no check, and by 1 the division is the identity
		if (nir::isChecked(ni.flags)) {
			ni.flags &= ~uint8_t(2);
			++stats().uncheckedDivisions;
		}
		if (canon(bitsOf(ni.b), type) == 1) {
			return op == Op::Div ? ni.a : make(0, type, {ni.a});
		}
	} else if (nir::isChecked(ni.flags) && divisionProvenSafe(ni, isUnsigned, type)) {
		ni.flags &= ~uint8_t(2);
		++stats().uncheckedDivisions;
		++stats().provenDivisions;
	}
	return NONE;
}

bool FunctionConverter::keepsThrowingOperands() {
	if (!takesFunctionAddress_) {
		takesFunctionAddress_ = std::any_of(pre().insts.begin(), pre().insts.end(),
		                                    [](const Inst& inst) { return static_cast<Op>(inst.op) == Op::FuncAddr; });
	}
	return *takesFunctionAddress_;
}

Ref FunctionConverter::foldDataLoad(const Inst& ni) {
	using namespace semantics;
	const auto type = static_cast<TypeId>(ni.type);
	auto isC = [&](Ref r) {
		return isConstRef(r);
	};
	auto bitsOf = [&](Ref r) {
		return out().consts.record(r).bits;
	};
	auto make = [&](uint64_t bits, TypeId t, std::initializer_list<Ref>) -> Ref {
		return out().consts.intern(t, Provenance::Literal, bits);
	};
	// a load from a data object at a constant offset reads bytes the module owns (13 §5.8): `data.addr`, possibly
	// advanced by constant `add`s
	const bool scalar = type == TypeId::I8 || type == TypeId::I16 || type == TypeId::I32 || type == TypeId::I64 ||
	                    type == TypeId::F32 || type == TypeId::F64;
	if (!scalar) {
		return NONE;
	}
	uint64_t offset = 0;
	Ref base = ni.a;
	for (int depth = 0; depth < 16 && isTemp(base); ++depth) {
		base = resolve(base);
		const auto& t = temps_[base];
		if (t.kind != Kind::Inst) {
			return NONE;
		}
		if (t.inst.op == static_cast<uint16_t>(Op::DataAddr)) {
			if (t.inst.a >= out().data.size()) {
				return NONE;
			}
			const auto& object = out().data[t.inst.a];
			const uint64_t size = widthOf(type) / 8;
			if (offset > object.size || size > object.size - offset || offset % size != 0 || object.align < size) {
				return NONE; // outside the object or not aligned: undefined, so left to run
			}
			uint64_t bits = 0;
			std::memcpy(&bits, out().dataBytes.data() + object.byteOffset + offset, size);
			return make(bits, type, {});
		}
		if (t.inst.op == static_cast<uint16_t>(Op::Add) && t.type == TypeId::Ptr && isC(t.inst.b)) {
			offset += bitsOf(t.inst.b);
			base = t.inst.a;
			continue;
		}
		return NONE;
	}
	return NONE;
}

void FunctionConverter::convertInstruction(uint32_t b, uint32_t id, const Inst& inst) {
	const auto op = static_cast<Op>(inst.op);
	switch (op) {
	case Op::BlockArg:
		return; // the parameters were made with the entry block
	case Op::Var: {
		Ref value = operand(inst.a, b);
		if (isVariable_[id]) {
			define(id, b, value);
		} else {
			valueOf_[id] = value;
		}
		return;
	}
	case Op::Assign:
		define(inst.a, b, operand(inst.b, b));
		return;
	case Op::LoopAttributes:
		// which loop the block is in is known when the branches are folded
		loopNotes_.push_back({b, inst.a});
		return;
	default:
		break;
	}
	const auto* info = coreOpInfo(inst.op);
	if (info == nullptr) [[unlikely]] {
		return convertExtension(b, id, inst);
	}
	Inst ni = inst;
	if (info->a == OperandKind::Value || info->a == OperandKind::ValueOpt) {
		ni.a = operand(inst.a, b);
	}
	if (info->b == OperandKind::Value) {
		ni.b = operand(inst.b, b);
	}
	if (info->c == OperandKind::Value) {
		ni.c = operand(inst.c, b);
	}
	if (optimize_) {
		if (Ref folded = op == Op::Load ? foldDataLoad(ni) : simplify(ni); folded != NONE) {
			++stats().folded;
			if (isVariable_[id]) {
				define(id, b, folded);
			} else {
				valueOf_[id] = folded;
			}
			return;
		}
	}
	AvailKey key {};
	bool shareable = false;
	if (optimize_ && op != Op::Call) {
		shareable = availKey(ni, b, {}, key);
		if (shareable) {
			if (Ref hit = findAvailable(key, b); hit != NONE) {
				++stats().cse;
				if (isVariable_[id]) {
					define(id, b, hit);
				} else {
					valueOf_[id] = hit;
				}
				return;
			}
		}
	}
	auto t = newTemp(Kind::Inst, static_cast<TypeId>(inst.type), b);
	temps_[t].inst = ni;
	switch (op) {
	case Op::Div:
	case Op::Rem:
		if (nir::isChecked(ni.flags)) {
			auto pad = convertUnwind(b, inst.c);
			temps_[t].aux = static_cast<uint32_t>(calls_.size());
			calls_.push_back(CallInfo {0, 0, 0, 0, pad, pad != NO_CLEANUP});
		}
		temps_[t].inst.c = 0;
		break;
	case Op::Call:
	case Op::CallIndirect: {
		const uint32_t* list = pre().extra.data() + inst.c;
		const uint32_t argc = list[0];
		args_.clear();
		for (uint32_t i = 0; i < argc; ++i) {
			args_.push_back(operand(list[1 + i], b)); // may grow temps_ and words_
		}
		const uint32_t unwind = nir::callList(list).unwind();
		// a callee that cannot throw needs no unwind entry and no cleanup (M3.5: only where the final noUnwind is
		// clear)
		const bool cannotThrow =
		    optimize_ && op == Op::Call && inst.a < callees().size() && (callees()[inst.a].attrs & AttrNoUnwind) != 0;
		CallInfo call;
		if (unwind == NO_UNWIND) {
			call.unwind = NO_UNWIND;
		} else if (cannotThrow) {
			call.unwind = NO_UNWIND;
			++stats().droppedUnwinds;
			stats().droppedCaptureThunks += needsCaptureThunk(op, inst.a);
		} else {
			auto pad = convertUnwind(b, unwind);
			call.unwind = pad;
			call.usesPad = pad != NO_CLEANUP;
		}
		const uint32_t* tail = list + 2 + argc;
		const uint32_t tailCount = op == Op::Call ? 1 : 2;
		call.list = static_cast<uint32_t>(words_.size());
		call.listCount = argc;
		appendWords(words_, args_.data(), args_.size());
		call.tail = static_cast<uint32_t>(words_.size());
		call.tailCount = tailCount;
		appendWords(words_, tail, tailCount);
		temps_[t].aux = static_cast<uint32_t>(calls_.size());
		calls_.push_back(call);
		temps_[t].inst.c = 0;
		if (cannotThrow) { // (else it cannot be shared, see availKey)
			argsResolved_.clear();
			for (auto v : args_) {
				argsResolved_.push_back(resolve(v));
			}
			shareable = availKey(ni, b, argsResolved_, key);
			if (shareable) {
				if (Ref hit = findAvailable(key, b); hit != NONE) {
					// the temporary stays out of the block's body and is never emitted
					++stats().cse;
					if (isVariable_[id]) {
						define(id, b, hit);
					} else {
						valueOf_[id] = hit;
					}
					return;
				}
			}
		}
		break;
	}
	default:
		break;
	}
	// a store, and a call that may write, start a new memory epoch, in which a load of what was stored is known
	if (optimize_ && !shareable) {
		if (mayWrite(inst)) {
			states_[b].epochAtEnd = nextEpoch_++;
			++writes_;
		}
		if (op == Op::Store) {
			addStored(ni, b);
		}
	}
	if (shareable && inst.type != static_cast<uint8_t>(TypeId::Void)) {
		addAvailable(key, b, t);
	}
	bodyAll_.push_back(t);
	if (inst.type != static_cast<uint8_t>(TypeId::Void)) {
		if (isVariable_[id]) {
			define(id, b, t);
		} else {
			valueOf_[id] = t;
		}
	}
}

void FunctionConverter::convertBoolDiamond(uint32_t b, const Inst& branch, Ref value) {
	const auto diamond = boolDiamond(branch);
	if (diamond.negated) {
		Inst negation {static_cast<uint16_t>(Op::Not), static_cast<uint8_t>(TypeId::Bool), 0, value, 0, 0};
		value = simplify(negation);
		if (value == NONE) {
			value = newTemp(Kind::Inst, TypeId::Bool, b);
			temps_[value].inst = negation;
			bodyAll_.push_back(value);
		}
	}
	define(diamond.variable, b, value);
	++stats().boolDiamonds;
}

/// The view a simplification hook has of the function.
class FunctionConverter::ExtensionSimplifier final : public ext::SimplifyContext {
public:
	explicit ExtensionSimplifier(FunctionConverter& converter) : converter_(converter) {
	}
	const Inst* definition(Ref value) const override {
		value = converter_.resolve(value);
		if (!converter_.isTemp(value) || converter_.temps_[value].kind != Kind::Inst) {
			return nullptr;
		}
		return &converter_.temps_[value].inst;
	}
	std::vector<Ref> extensionOperands(Ref value) const override {
		std::vector<Ref> result;
		value = converter_.resolve(value);
		if (converter_.isTemp(value) && converter_.temps_[value].inst.op >= FIRST_EXTENSION_OP) {
			const auto& temp = converter_.temps_[value];
			Inst copy = temp.inst;
			forEachExtensionRef(copy, converter_.payloadOf(temp).data(),
			                    [&](Ref r) { result.push_back(converter_.resolve(r)); });
		}
		return result;
	}
	std::optional<uint64_t> constant(Ref value) const override {
		if (!isConstRef(value) || isExtension(typeOf(value))) {
			return std::nullopt;
		}
		return pool().record(value).bits;
	}
	std::span<const std::byte> constantBytes(Ref value) const override {
		if (!isConstRef(value) || !isExtension(typeOf(value))) {
			return {};
		}
		const auto& record = pool().record(value);
		return pool().wideBytes(record, ext::ExtensionRegistry::instance().type(record.type)->size);
	}
	Ref makeConstant(TypeId type, uint64_t bits) override {
		return pool().intern(type, Provenance::Literal, bits);
	}
	Ref makeConstant(TypeId type, std::span<const std::byte> bytes) override {
		const auto* info = ext::ExtensionRegistry::instance().type(static_cast<uint8_t>(type));
		const std::vector<std::byte> copy(bytes.begin(), bytes.end()); // `bytes` may be a slice of the pool
		return pool().internBytes(type, Provenance::Literal, copy, std::min<uint32_t>(info->align, 16));
	}

private:
	ConstPool& pool() const {
		return converter_.out().consts;
	}
	TypeId typeOf(Ref value) const {
		return static_cast<TypeId>(pool().record(value).type);
	}
	FunctionConverter& converter_;
};

Ref FunctionConverter::simplifyExtension(const ext::ExtOpInfo& info, const Inst& inst, std::span<uint32_t> payload) {
	if (!info.simplify) {
		return NONE;
	}
	std::vector<Ref> operands;
	Inst copy = inst;
	forEachExtensionRef(copy, payload.data(), [&](Ref r) { operands.push_back(resolve(r)); });
	ExtensionSimplifier context(*this);
	context.operands = operands;
	context.flags = inst.flags;
	return info.simplify(context);
}

void FunctionConverter::convertExtension(uint32_t b, uint32_t id, const Inst& inst) {
	const auto* info = ext::ExtensionRegistry::instance().op(inst.op);
	if (info == nullptr) {
		fail(f_, "the extension operation " + std::to_string(inst.op) + ", which is not registered");
	}
	hasExtensions_ = true;
	const auto setResult = [&](Ref value) {
		if (isVariable_[id]) {
			define(id, b, value);
		} else {
			valueOf_[id] = value;
		}
	};
	Inst ni = inst;
	args_.clear();
	if (info->shape.c == ext::FieldKind::List) {
		const uint32_t* list = pre().extra.data() + inst.c;
		args_.assign(list, list + 1 + list[0]);
		ni.c = 0;
	}
	forEachExtensionRef(ni, args_.data(), [&](uint32_t& r) { r = operand(r, b); });
	forEachExtensionRef(ni, args_.data(), [&](uint32_t& r) { r = resolve(r); });
	const bool pure = optimize_ && isPureExtension(*info);
	AvailKey key {};
	if (pure) {
		if (Ref folded = simplifyExtension(*info, ni, args_); folded != NONE) {
			++stats().folded;
			return setResult(folded);
		}
		key = AvailKey {ni.op, ni.type, ni.flags, ni.a, ni.b, ni.c, 0, args_, 0};
		if ((info->traits & ext::TraitCommutative) != 0 && info->shape.a == ext::FieldKind::Value &&
		    info->shape.b == ext::FieldKind::Value && key.a > key.b) {
			std::swap(key.a, key.b);
		}
		key.epoch = info->effects == ext::EffectClass::Read ? states_[b].epochAtEnd : 0;
		key.hash = hashOf(key);
		if (Ref hit = findAvailable(key, b); hit != NONE) {
			++stats().cse;
			return setResult(hit);
		}
	} else if (mayWrite(*info)) {
		states_[b].epochAtEnd = nextEpoch_++;
		++writes_;
	}
	const auto t = newTemp(Kind::Inst, static_cast<TypeId>(inst.type), b);
	temps_[t].inst = ni;
	if (!args_.empty()) {
		CallInfo payload;
		payload.list = static_cast<uint32_t>(words_.size());
		payload.listCount = static_cast<uint32_t>(args_.size());
		appendWords(words_, args_.data(), args_.size());
		temps_[t].aux = static_cast<uint32_t>(calls_.size());
		calls_.push_back(payload);
	}
	if (pure && inst.type != static_cast<uint8_t>(TypeId::Void)) {
		addAvailable(key, b, t);
	}
	bodyAll_.push_back(t);
	if (inst.type != static_cast<uint8_t>(TypeId::Void)) {
		setResult(t);
	}
}

uint32_t FunctionConverter::refoldExtension(uint32_t t) {
	auto& temp = temps_[t];
	const auto& info = extensionInfo(temp.inst.op);
	if (!isPureExtension(info)) {
		return 0;
	}
	bool resolved = false;
	forEachExtensionRef(temp.inst, payloadOf(temp).data(), [&](uint32_t& r) {
		const auto now = resolve(r);
		resolved |= now != r;
		r = now;
	});
	if (!resolved) {
		return 0;
	}
	const Ref folded = simplifyExtension(info, temp.inst, payloadOf(temp));
	if (folded == NONE || folded == t) {
		return 0;
	}
	fwd_[t] = folded;
	++stats().refoldedInsts;
	return 1;
}

std::optional<bool> FunctionConverter::knownCondition(Ref cond, uint32_t b) {
	// how far up the dominator tree a branch on the same value is looked for
	constexpr uint32_t MaxSteps = 64;
	const auto withoutNegations = [&](Ref value, bool& negated) {
		value = resolve(value);
		while (isTemp(value) && temps_[value].kind == Kind::Inst &&
		       temps_[value].inst.op == static_cast<uint16_t>(Op::Not)) {
			value = resolve(temps_[value].inst.a);
			negated = !negated;
		}
		return value;
	};
	bool negated = false;
	cond = withoutNegations(cond, negated);
	if (!isTemp(cond)) {
		return std::nullopt;
	}
	if (!temps_[cond].tested) {
		temps_[cond].tested = true; // most conditions are tested once
		return std::nullopt;
	}
	for (uint32_t steps = 0; b != 0 && steps < MaxSteps; ++steps) {
		const uint32_t dominator = cfg_.dominators.idom(b);
		// if the edge from the dominator is the only way into the block, the block knows which way the branch went
		const auto succ = succ_[dominator];
		if (preds_[b].size() == 1 && succ.size() == 2 && succ[0] != succ[1]) {
			const auto& branch = temps_[bodyAll_[states_[dominator].bodyEnd - 1]].inst;
			bool otherNegated = false;
			if (branch.op == static_cast<uint16_t>(Op::CondBr) && withoutNegations(branch.a, otherNegated) == cond) {
				return ((succ[0] == b) != otherNegated) != negated;
			}
		}
		b = dominator;
	}
	return std::nullopt;
}

void FunctionConverter::convertTerminator(uint32_t b, const Inst& inst) {
	auto t = newTemp(Kind::Inst, TypeId::Void, b);
	temps_[t].inst = inst;
	// the successors whose edge is live: both of a conditional branch unless its condition folded
	std::array<uint32_t, 2> targets {};
	uint32_t targetCount = 0;
	uint32_t dropped = NONE;
	const auto succ = succ_[b];
	switch (static_cast<Op>(inst.op)) {
	case Op::Ret:
		temps_[t].inst.a = operand(inst.a, b);
		break;
	case Op::Br:
		targets[targetCount++] = succ[0];
		temps_[t].inst.a = succ[0];
		break;
	case Op::CondBr: {
		const uint32_t* list = pre().extra.data() + inst.c;
		auto cond = operand(inst.a, b);
		if (succ.size() == 1) [[unlikely]] {
			convertBoolDiamond(b, inst, cond);
			temps_[t].inst = Inst {static_cast<uint16_t>(Op::Br), static_cast<uint8_t>(TypeId::Void), 0, succ[0], 0, 0};
			targets[targetCount++] = succ[0];
			break;
		}
		temps_[t].inst.a = cond;
		temps_[t].inst.b = succ[0];
		temps_[t].inst.c = list[0]; // the probability
		std::optional<bool> known;
		if (foldBranches_) {
			known = isConstRef(cond) ? out().consts.record(cond).bits & 1 : knownCondition(cond, b);
		}
		if (known) {
			const bool taken = *known;
			const auto target = succ[taken ? 0 : 1];
			// the conditional branch becomes a jump to the taken target
			temps_[t].inst.op = static_cast<uint16_t>(Op::Br);
			temps_[t].inst.a = target;
			temps_[t].inst.b = 0;
			temps_[t].inst.c = 0;
			targets[targetCount++] = target;
			dropped = succ[taken ? 1 : 0];
			++stats().foldedBranches;
			graphChanged_ = true;
		} else {
			targets[targetCount++] = succ[0];
			targets[targetCount++] = succ[1];
		}
		break;
	}
	default:
		fail(f_, "not a terminator");
	}
	bodyAll_.push_back(t);
	// register the live edges; a block whose last incoming edge this was can be sealed
	for (uint32_t i = 0; i < targetCount; ++i) {
		auto e = makeEdge(b, targets[i]);
		if (i == 0) {
			temps_[t].aux = e; // the false edge, if any, is the next one
		}
	}
	for (uint32_t i = 0; i < targetCount; ++i) {
		if (--states_[targets[i]].pending == 0) {
			seal(targets[i]);
		}
	}
	if (dropped != NONE && --states_[dropped].pending == 0) {
		seal(dropped);
	}
}

void FunctionConverter::convertBlock(uint32_t b) {
	const auto ids = blockIds(b);
	states_[b].bodyBegin = static_cast<uint32_t>(bodyAll_.size());
	const bool debug = pre().hasDebugData();
	for (size_t k = 0; k + 1 < ids.size(); ++k) {
		convertInstruction(b, ids[k], insts_[ids[k]]);
		if (debug) {
			bodySrc_.resize(bodyAll_.size(), ids[k]);
		}
	}
	convertTerminator(b, insts_[ids.back()]);
	if (debug) {
		bodySrc_.resize(bodyAll_.size(), ids.back());
	}
	states_[b].bodyEnd = static_cast<uint32_t>(bodyAll_.size());
}
