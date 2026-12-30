// A part of X64NirLowering.cpp, which includes it in the middle of `Lowerer`: casts and memory.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- casts ------------------------------------------------------------------------------------------------

/// Makes the register of `operand` the one of `id`, a cast of it that has nothing to do.
void shareRegister(uint32_t id, Ref operand) {
	if (canReuse(operand)) {
		F().regs[id] = F().regs[operand]; // the cast is the last to need it
		return;
	}
	// (the register of a block argument changes only on an edge to its block, past every use of the cast)
	F().deferred[id] |= kAlias;
	F().regs[id] = regOf(operand);
}

void lowerCast(uint32_t id, const nir::Inst& inst) {
	const bool onlyLowBits = (F().deferred[id] & kLowBits) != 0;
	F().deferred[id] &= static_cast<uint8_t>(~kLowBits);
	if (F().fusedLoad[id] != 0) {
		return;
	}
	const auto kind = nir::castKind(inst.flags);
	const auto from = typeOfRef(inst.a);
	const auto to = static_cast<TypeId>(inst.type);
	if (onlyLowBits) {
		return shareRegister(id, inst.a);
	}
	if (nir::isIntegerExtension(kind) && bitsOf(to) < 64) {
		// (a value that is zero-extended from fewer bits has a clear sign bit)
		F().extended[id] = kind == nir::CastKind::Sext ? kSignExtended : kSignExtended | kZeroExtended;
	}
	// (the sign extension of a bool is 0 or -1, whatever the register holds)
	if (nir::isIntegerExtension(kind) && nir::isValueRef(inst.a) &&
	    (kind == nir::CastKind::Zext || from != TypeId::Bool) &&
	    (F().extended[inst.a] & (kind == nir::CastKind::Sext ? kSignExtended : kZeroExtended)) != 0) {
		return shareRegister(id, inst.a); // it holds the widened value already
	}
	switch (kind) {
	case nir::CastKind::Sext: {
		Gp src = gp(inst.a);
		Gp d = destGp(id, inst.a);
		switch (bitsOf(from)) {
		case 8:
			if (from == TypeId::Bool) {
				// 0 or -1
				cc.movzx(d.r32(), src.r8());
				cc.neg(d.r64());
			} else {
				cc.movsx(d.r64(), src.r8());
			}
			break;
		case 16:
			cc.movsx(d.r64(), src.r16());
			break;
		case 32:
			cc.movsxd(d.r64(), src.r32());
			break;
		default:
			cc.mov(d, src);
			break;
		}
		return;
	}
	case nir::CastKind::Zext: {
		Gp src = gp(inst.a);
		Gp d = destGp(id, inst.a);
		switch (bitsOf(from)) {
		case 8:
			cc.movzx(d.r32(), src.r8());
			break;
		case 16:
			cc.movzx(d.r32(), src.r16());
			break;
		case 32:
			cc.mov(d.r32(), src.r32());
			break;
		default:
			cc.mov(d, src);
			break;
		}
		return;
	}
	case nir::CastKind::Trunc: { // trunc: the low bits stay where they are
		bool reused = false;
		Gp d = destGp(id, inst.a, &reused);
		if (!reused) {
			cc.mov(d, gp(inst.a));
		}
		narrowResult(d, to);
		return;
	}
	case nir::CastKind::SiToFp:
	case nir::CastKind::UiToFp:
		return lowerIntToFloat(id, inst, kind == nir::CastKind::SiToFp);
	case nir::CastKind::FpToSi:
	case nir::CastKind::FpToUi:
		return lowerFloatToInt(id, inst, kind == nir::CastKind::FpToSi);
	case nir::CastKind::FpExt: {
		Vec src = xmm(inst.a);
		Vec d = defXmm(id, to);
		cc.cvtss2sd(d, src);
		return;
	}
	case nir::CastKind::FpTrunc: {
		Vec src = xmm(inst.a);
		Vec d = defXmm(id, to);
		cc.cvtsd2ss(d, src);
		return;
	}
	case nir::CastKind::Bitcast: {
		if (isFp(to)) {
			Gp src = gp(inst.a);
			Vec d = defXmm(id, to);
			to == TypeId::F32 ? cc.movd(d, src.r32()) : cc.movq(d, src.r64());
		} else if (isFp(from)) {
			Vec src = xmm(inst.a);
			Gp d = defGp(id);
			from == TypeId::F32 ? cc.movd(d.r32(), src) : cc.movq(d.r64(), src);
		} else {
			bool reused = false;
			Gp d = destGp(id, inst.a, &reused);
			if (!reused) {
				cc.mov(d, gp(inst.a));
			}
		}
		return;
	}
	case nir::CastKind::PtrToInt: // ptrtoint
	case nir::CastKind::IntToPtr: {
		bool reused = false;
		Gp d = destGp(id, inst.a, &reused);
		if (!reused) {
			cc.mov(d, gp(inst.a));
		}
		return;
	}
	default:
		throw RuntimeException("asmjit: an invalid cast kind");
	}
}

void lowerIntToFloat(uint32_t id, const nir::Inst& inst, bool isSigned) {
	const auto from = typeOfRef(inst.a);
	const auto to = static_cast<TypeId>(inst.type);
	const bool single = to == TypeId::F32;
	Gp src = gp(inst.a);
	Gp wide = src;
	Vec d = defXmm(id, to);
	// cvtsi2s* writes the low lane only: without this it waits for whatever the register held before
	cc.xorps(d, d);
	const unsigned bits = bitsOf(from);
	// the conversion reads 32 or 64 bits: narrower values are extended, an unsigned 32-bit one to 64
	if (bits < 32 || (bits == 32 && !isSigned)) {
		wide = newInt64(cc);
		if (bits == 8) {
			isSigned ? cc.movsx(wide.r32(), src.r8()) : cc.movzx(wide.r32(), src.r8());
		} else if (bits == 16) {
			isSigned ? cc.movsx(wide.r32(), src.r16()) : cc.movzx(wide.r32(), src.r16());
		} else {
			cc.mov(wide.r32(), src.r32());
		}
	}
	if (bits < 32) {
		single ? cc.cvtsi2ss(d, wide.r32()) : cc.cvtsi2sd(d, wide.r32());
		return;
	}
	if (bits == 32) {
		if (isSigned) {
			single ? cc.cvtsi2ss(d, wide.r32()) : cc.cvtsi2sd(d, wide.r32());
		} else {
			single ? cc.cvtsi2ss(d, wide.r64()) : cc.cvtsi2sd(d, wide.r64());
		}
		return;
	}
	if (isSigned) {
		single ? cc.cvtsi2ss(d, src.r64()) : cc.cvtsi2sd(d, src.r64());
		return;
	}
	// unsigned 64-bit: cvtsi2s* reads the source as signed, so values from 2^63 on halve first, keeping the low
	// bit, and double after
	Label done = cc.new_label(), big = cc.new_label();
	Gp tmp = newInt64(cc), lowBit = newInt64(cc);
	cc.test(src, src);
	cc.js(big);
	single ? cc.cvtsi2ss(d, src.r64()) : cc.cvtsi2sd(d, src.r64());
	cc.jmp(done);
	cc.bind(big);
	cc.mov(tmp, src);
	cc.mov(lowBit, src);
	cc.and_(lowBit, 1);
	cc.shr(tmp, 1);
	cc.or_(tmp, lowBit);
	if (single) {
		cc.cvtsi2ss(d, tmp.r64());
		cc.addss(d, d);
	} else {
		cc.cvtsi2sd(d, tmp.r64());
		cc.addsd(d, d);
	}
	cc.bind(done);
}

void ucomis(bool single, const Vec& a, const Vec& b) {
	single ? cc.ucomiss(a, b) : cc.ucomisd(a, b);
}

/// Saturating float to integer conversion (D11): the truncating `cvtt` plus a fixup. The instruction yields the
/// "integer indefinite" (the minimum) for NaN and every value out of range; a compare with 1 overflows exactly for
/// the minimum, and only then does a cold block tell NaN (0), too large (maximum) and too small (the minimum
/// that is already there) apart.
void lowerFloatToInt(uint32_t id, const nir::Inst& inst, bool isSigned) {
	const auto from = typeOfRef(inst.a);
	const auto to = static_cast<TypeId>(inst.type);
	const bool single = from == TypeId::F32;
	const unsigned bits = bitsOf(to);
	Vec x = xmm(inst.a);
	Gp d = defGp(id);
	auto cvtt = [&](const Gp& g) {
		single ? cc.cvttss2si(g, x) : cc.cvttsd2si(g, x);
	};
	// the conversion is carried out in 64 bits for every unsigned result and for 64-bit ones, else in 32
	const bool wide = !isSigned || bits == 64;
	const unsigned convBits = wide ? 64 : 32;
	const Gp dc = view(d, convBits);

	if (!isSigned && bits == 64) {
		// below 2^63 the signed conversion is exact; from there subtract 2^63 in the float domain (exact),
		// convert and set bit 63 back
		Label done = cc.new_label(), big = cc.new_label(), negative = cc.new_label(), max = cc.new_label();
		const Mem threshold = single ? cc.new_float_const(ConstPoolScope::kLocal, 9223372036854775808.0f)
		                             : cc.new_double_const(ConstPoolScope::kLocal, 9223372036854775808.0);
		single ? cc.ucomiss(x, threshold) : cc.ucomisd(x, threshold);
		cc.jae(big);
		cvtt(d);
		cc.test(d, d);
		cc.js(negative);
		cc.bind(done);
		F().cold.push_back([=, this]() {
			// NaN and everything below -1
			cc.bind(negative);
			cc.xor_(d.r32(), d.r32());
			cc.jmp(done);
			cc.bind(big);
			Vec adjusted = single ? cc.new_xmm_ss() : cc.new_xmm_sd();
			single ? cc.movss(adjusted, x) : cc.movsd(adjusted, x);
			single ? cc.subss(adjusted, threshold) : cc.subsd(adjusted, threshold);
			single ? cc.cvttss2si(d, adjusted) : cc.cvttsd2si(d, adjusted);
			cc.test(d, d);
			cc.js(max);
			cc.btc(d, 63);
			cc.jmp(done);
			// 2^64 and more
			cc.bind(max);
			cc.mov(d, Imm(-1));
			cc.jmp(done);
		});
		return;
	}

	cvtt(dc);
	Label cold = cc.new_label(), back = cc.new_label();
	cc.cmp(dc, 1);
	cc.jo(cold);
	cc.bind(back);
	F().cold.push_back([=, this]() {
		cc.bind(cold);
		Label nan = cc.new_label(), positive = cc.new_label();
		ucomis(single, x, x);
		cc.jp(nan);
		Vec zero = single ? cc.new_xmm_ss() : cc.new_xmm_sd();
		cc.xorps(zero, zero);
		ucomis(single, x, zero);
		cc.ja(positive);
		cc.jmp(back); // below the range: the minimum is there already
		cc.bind(positive);
		convBits == 64 ? cc.mov(d, Imm(INT64_MAX)) : cc.mov(d.r32(), Imm(INT32_MAX));
		cc.jmp(back);
		cc.bind(nan);
		cc.xor_(d.r32(), d.r32());
		cc.jmp(back);
	});

	if (bits >= 32 && (isSigned || bits == 64)) {
		return;
	}
	// the range of a narrower result: clamp with conditional moves
	Gp limit = newInt64(cc);
	if (isSigned) {
		const int32_t hi = bits == 8 ? 127 : 32767, lo = bits == 8 ? -128 : -32768;
		cc.mov(limit.r32(), hi);
		cc.cmp(d.r32(), hi);
		cc.cmovg(d.r32(), limit.r32());
		cc.mov(limit.r32(), lo);
		cc.cmp(d.r32(), lo);
		cc.cmovl(d.r32(), limit.r32());
	} else {
		// negative values (and NaN, already 0) clamp to 0, large ones to the maximum of the width
		Gp zero = newInt64(cc);
		cc.xor_(zero.r32(), zero.r32());
		cc.test(d, d);
		cc.cmovs(d, zero);
		const uint64_t maxValue = bits == 8 ? 0xFF : bits == 16 ? 0xFFFF : 0xFFFFFFFFu;
		cc.mov(limit.r32(), static_cast<uint32_t>(maxValue));
		cc.cmp(d, limit);
		cc.cmova(d, limit);
	}
}

// ---- memory -----------------------------------------------------------------------------------------------

bool isFoldedLoad(Ref r) const {
	return nir::isValueRef(r) && r < f_->deferred.size() && (f_->deferred[r] & kFoldedLoad) != 0;
}

/// The memory operand of the deferred load `r`, for the instruction that is its only user.
Mem takeLoad(Ref r) {
	++foldedLoads_;
	return memOperand(F().insts[r].a, std::max(bitsOf(typeOfRef(r)), 8u) / 8);
}

/// The memory operand of float value `r`: a constant of the pool or a deferred load.
std::optional<Mem> fpMemOperand(Ref r) {
	if (const auto c = constOf(r)) {
		return *c != 0 ? std::optional<Mem>(floatConst(*c, typeOfRef(r))) : std::nullopt;
	}
	return isFoldedLoad(r) ? std::optional<Mem>(takeLoad(r)) : std::nullopt;
}

/// Whether the only user of load `id` reads it as a memory operand: an arithmetic operation or a compare of the
/// same block, with nothing in between that may write memory. One instruction and one register less for the
/// allocator. The load then happens at the user; a user that needs it in a register after all loads it there
/// (regOf).
bool foldsIntoUser(uint32_t id, TypeId t) {
	auto& f = F();
	const uint32_t user = f.soleUser[id];
	if (!loadFolding_ || user == nir::NONE || f.blockOf[user] != f.blockOf[id]) {
		return false;
	}
	const auto& u = f.insts[user];
	const auto op = static_cast<N>(u.op);
	if (t == TypeId::Bool) {
		// a flag of a record that decides a branch
		constexpr uint32_t MAX_DISTANCE = 16;
		return op == N::CondBr && u.a == id && user - id <= MAX_DISTANCE && !writesMemoryBetween(id, user);
	}
	if ((f.deferred[user] & kUpdate) != 0) {
		return false; // the memory operand is the one that is updated
	}
	const Ref other = u.a == id ? u.b : u.a;
	uint32_t position = user;
	switch (op) {
	case N::BAnd:
		if (f.fusedCompare[user] == kNotEmitted) {
			// a bit test, which its compare emits, or what emits that
			position = f.soleUser[user];
			if ((f.fusedCompare[position] & kNotEmitted) != 0) {
				position = f.soleUser[position];
			}
			if (position == nir::NONE || f.blockOf[position] != f.blockOf[id] || !foldsIntoTest(u, id, t)) {
				return false;
			}
			break;
		}
		[[fallthrough]];
	case N::Add:
	case N::Mul:
	case N::BOr:
	case N::BXor:
	case N::Sub:
	case N::Div:
		if (f.fusedCompare[user] == kNotEmitted) {
			return false; // the select that it is a part of emits it
		}
		if (!isFp(t)) {
			// (an operation on 8 or 16 bits would write a part of its register)
			if (op == N::Div || bitsOf(t) < 32 || constOf(other).has_value() ||
			    (f.addressUses[user] != 0 && f.addressUses[user] == f.useCount[user]) ||
			    (f.scaledUses[user] != 0 && f.scaledUses[user] == f.useCount[user])) {
				return false;
			}
		}
		if (op == N::Sub || op == N::Div ? u.b != id : constOf(other).has_value()) {
			return false; // (the constant is the operand that is read from memory)
		}
		break;
	case N::Cmp:
		if (isFp(t)) {
			// the operand that ucomis reads from memory is the left one of `lt` and `le`
			if ((u.b == id) ==
			    (nir::cmpPredicate(u.flags) == nir::CMP_LT || nir::cmpPredicate(u.flags) == nir::CMP_LE)) {
				return false;
			}
		} else if (bitsOf(t) == 16 && constOf(other).has_value()) {
			return false; // a 16-bit immediate stalls the decoder
		}
		if ((f.fusedCompare[user] & kNotEmitted) != 0) {
			position = f.soleUser[user];
			if (position == nir::NONE || f.blockOf[position] != f.blockOf[id]) {
				return false;
			}
		}
		break;
	default:
		return false;
	}
	// of two loads the right one is folded
	if (u.a == id && nir::isValueRef(other) && static_cast<N>(f.insts[other].op) == N::Load &&
	    f.soleUser[other] == user && f.blockOf[other] == f.blockOf[id]) {
		return false;
	}
	constexpr uint32_t MAX_DISTANCE = 16;
	return position - id <= MAX_DISTANCE && !writesMemoryBetween(id, position);
}

/// Whether one of the next few instructions sign-extends value `id`, which has other users as well.
bool isSignExtendedLater(uint32_t id) const {
	constexpr uint32_t MAX_DISTANCE = 8;
	if (f_->useCount[id] < 2) {
		return false;
	}
	const auto end = std::min(static_cast<uint32_t>(f_->insts.size()), id + MAX_DISTANCE);
	for (uint32_t i = id + 1; i < end; ++i) {
		const auto& inst = f_->insts[i];
		if (static_cast<N>(inst.op) == N::Cast && inst.a == id && nir::castKind(inst.flags) == nir::CastKind::Sext) {
			return true;
		}
	}
	return false;
}

void lowerLoad(uint32_t id, const nir::Inst& inst) {
	if (foldsIntoUser(id, static_cast<TypeId>(inst.type))) {
		F().deferred[id] |= kFoldedLoad;
		return;
	}
	emitLoad(id, inst);
}

void emitLoad(uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	if (isFp(t)) {
		const auto mem = memOperand(inst.a, t == TypeId::F32 ? 4 : 8);
		Vec d = defXmm(id, t);
		t == TypeId::F32 ? cc.movss(d, mem) : cc.movsd(d, mem);
		return;
	}
	const unsigned bits = bitsOf(t);
	const auto mem = memOperand(inst.a, bits / 8);
	Gp d =
	    canReuse(inst.a) && F().regs[inst.a].is_gp() && !isAddressPartDeferred(inst.a) ? destGp(id, inst.a) : defGp(id);
	// the load and the widening of its value are one movsx or movzx from memory (the extension is the load's only
	// use, in the same block, so its value is the same wherever it is computed)
	if (bits < 64 && F().soleUser[id] != nir::NONE && F().blockOf[F().soleUser[id]] == F().blockOf[id] &&
	    t != TypeId::Bool) {
		const uint32_t castId = F().soleUser[id];
		const auto& cast = F().insts[castId];
		const auto kind = nir::castKind(cast.flags);
		if (static_cast<N>(cast.op) == N::Cast && cast.a == id &&
		    (kind == nir::CastKind::Sext || kind == nir::CastKind::Zext) &&
		    bitsOf(static_cast<TypeId>(cast.type)) > bits) {
			F().regs[castId] = d;
			F().fusedLoad[castId] = 1;
			if (bitsOf(static_cast<TypeId>(cast.type)) < 64) {
				F().extended[castId] = kind == nir::CastKind::Sext ? kSignExtended : kSignExtended | kZeroExtended;
			}
			if (kind == nir::CastKind::Sext) {
				bits == 32 ? cc.movsxd(d.r64(), mem) : cc.movsx(d.r64(), mem);
			} else {
				bits == 32 ? cc.mov(d.r32(), mem) : cc.movzx(d.r32(), mem);
			}
			return;
		}
	}
	if (bits < 64 && t != TypeId::Bool) {
		// the register is written as a whole anyway: extended as a later widening cast wants it
		const bool sign = isSignExtendedLater(id);
		F().extended[id] = sign ? kSignExtended : kZeroExtended;
		if (sign) {
			bits == 32 ? cc.movsxd(d.r64(), mem) : cc.movsx(d.r64(), mem);
			return;
		}
	}
	switch (bits) {
	case 8:
		cc.movzx(d.r32(), mem);
		break;
	case 16:
		cc.movzx(d.r32(), mem);
		break;
	case 32:
		cc.mov(d.r32(), mem);
		break;
	default:
		cc.mov(d.r64(), mem);
		break;
	}
}

/// `*p = *p op x` (markUpdate).
void lowerUpdate(const nir::Inst& store) {
	const auto& operation = F().insts[store.b];
	const auto op = static_cast<N>(operation.op);
	const unsigned bits = bitsOf(static_cast<TypeId>(operation.type));
	const Ref x =
	    nir::isValueRef(operation.a) && (F().deferred[operation.a] & kUpdate) != 0 ? operation.b : operation.a;
	const auto emit = [&](const Mem& mem, const auto& operand) {
		switch (op) {
		case N::Add:
			cc.add(mem, operand);
			break;
		case N::Sub:
			cc.sub(mem, operand);
			break;
		case N::BAnd:
			cc.and_(mem, operand);
			break;
		case N::BOr:
			cc.or_(mem, operand);
			break;
		default:
			cc.xor_(mem, operand);
			break;
		}
	};
	++foldedUpdates_;
	// (a 16-bit immediate stalls the decoder)
	if (const auto imm = bits != 16 ? immFor(x, bits) : std::nullopt) {
		++foldedImmediates_;
		return emit(memOperand(store.a, bits / 8), *imm);
	}
	const Gp value = view(gp(x), bits);
	emit(memOperand(store.a, bits / 8), value);
}

void lowerStore(const nir::Inst& inst) {
	const auto t = typeOfRef(inst.b);
	if (isFp(t)) {
		Vec v = xmm(inst.b);
		const auto mem = memOperand(inst.a, t == TypeId::F32 ? 4 : 8);
		t == TypeId::F32 ? cc.movss(mem, v) : cc.movsd(mem, v);
		return;
	}
	const unsigned bits = bitsOf(t);
	if (const auto imm = immFor(inst.b, bits)) {
		const auto mem = memOperand(inst.a, bits / 8);
		cc.mov(mem, *imm);
		++foldedImmediates_;
		return;
	}
	Gp v = gp(inst.b);
	const auto mem = memOperand(inst.a, bits / 8);
	cc.mov(mem, view(v, bits));
}

void lowerAlloca(uint32_t id, const nir::Inst& inst) {
	auto& slot = F().allocas.at(inst.a);
	const auto& record = m_.functionAllocas(F().index)[inst.a];
	if (!slot.has_value()) {
		slot = newAlignedStackSlot(cc, record.size, record.align);
	}
	loadStackSlotAddress(cc, defGp(id), *slot, record.align);
}
