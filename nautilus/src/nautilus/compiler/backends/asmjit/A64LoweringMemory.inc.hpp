// A part of A64NirLowering.cpp, which includes it in the middle of `Lowerer`: casts and memory.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- casts ------------------------------------------------------------------------------------------------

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

void lowerCast(uint32_t id, const nir::Inst& inst) {
	if (F().fusedCompare[id] == kIncrement) {
		return; // the `add` emits it
	}
	const auto kind = nir::castKind(inst.flags);
	const auto from = typeOfRef(inst.a);
	const auto to = static_cast<TypeId>(inst.type);
	if (nir::isIntegerExtension(kind) && (kind == nir::CastKind::Zext || from != TypeId::Bool) &&
	    nir::isValueRef(inst.a) && onlyLowBitsUsed(id, bitsOf(from))) {
		const Gp src = gp(inst.a);
		bool reused = false;
		const Gp d = destGp(id, inst.a, &reused);
		if (!reused) {
			cc.mov(d.x(), src.x());
		}
		return;
	}
	if (nir::isIntegerExtension(kind) && bitsOf(from) == 32 && foldsIntoAddress(id, inst)) {
		F().deferred[id] |= kExtendedIndex;
		return;
	}
	switch (kind) {
	case nir::CastKind::Sext: {
		Gp src = gp(inst.a);
		if (nir::isValueRef(inst.a) && F().signExtended[inst.a] != 0) {
			bool reused = false;
			Gp d = destGp(id, inst.a, &reused);
			if (!reused) {
				cc.mov(d.x(), src.x());
			}
			return;
		}
		Gp d = destGp(id, inst.a);
		switch (bitsOf(from)) {
		case 8:
			if (from == TypeId::Bool) {
				// 0 or -1
				cc.sub(d.x(), Gp(xzr), src.x());
			} else {
				cc.sxtb(d.x(), src.w());
			}
			break;
		case 16:
			cc.sxth(d.x(), src.w());
			break;
		case 32:
			cc.sxtw(d.x(), src.w());
			break;
		default:
			cc.mov(d.x(), src.x());
			break;
		}
		return;
	}
	case nir::CastKind::Zext: {
		Gp src = gp(inst.a);
		if (from == TypeId::Bool || isLoadedExtended(inst.a, false)) { // (a bool is 0 or 1)
			bool reused = false;
			Gp d = destGp(id, inst.a, &reused);
			if (!reused) {
				cc.mov(d.x(), src.x());
			}
			return;
		}
		Gp d = destGp(id, inst.a);
		switch (bitsOf(from)) {
		case 8:
			cc.uxtb(d.w(), src.w());
			break;
		case 16:
			cc.uxth(d.w(), src.w());
			break;
		case 32:
			cc.mov(d.w(), src.w());
			break;
		default:
			cc.mov(d.x(), src.x());
			break;
		}
		return;
	}
	case nir::CastKind::Trunc: {
		bool reused = false;
		Gp d = destGp(id, inst.a, &reused);
		if (!reused) {
			cc.mov(d.x(), gp(inst.a).x());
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
	case nir::CastKind::FpExt:
	case nir::CastKind::FpTrunc: {
		Vec src = vec(inst.a);
		Vec d = defVec(id, to);
		cc.fcvt(d, src);
		return;
	}
	case nir::CastKind::Bitcast: {
		if (isFp(to)) {
			Gp src = gp(inst.a);
			Vec d = defVec(id, to);
			if (to == TypeId::F32) {
				cc.fmov(d, src.w());
			} else {
				cc.fmov(d, src.x());
			}
		} else if (isFp(from)) {
			Vec src = vec(inst.a);
			Gp d = defGp(id);
			if (from == TypeId::F32) {
				cc.fmov(d.w(), src);
			} else {
				cc.fmov(d.x(), src);
			}
		} else {
			bool reused = false;
			Gp d = destGp(id, inst.a, &reused);
			if (!reused) {
				cc.mov(d.x(), gp(inst.a).x());
			}
		}
		return;
	}
	case nir::CastKind::PtrToInt:
	case nir::CastKind::IntToPtr: {
		bool reused = false;
		Gp d = destGp(id, inst.a, &reused);
		if (!reused) {
			cc.mov(d.x(), gp(inst.a).x());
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
	const unsigned bits = bitsOf(from);
	Gp src = gp(inst.a);
	Vec d = defVec(id, to);
	if (bits == 32) {
		// the conversions read a W register as it is
		isSigned ? cc.scvtf(d, src.w()) : cc.ucvtf(d, src.w());
		return;
	}
	if (bits < 64) {
		// the source is extended to a register of its own: scvtf/ucvtf read the whole register
		Gp wide = cc.newInt64();
		if (bits == 8) {
			isSigned ? cc.sxtb(wide.x(), src.w()) : cc.uxtb(wide.w(), src.w());
		} else if (bits == 16) {
			isSigned ? cc.sxth(wide.x(), src.w()) : cc.uxth(wide.w(), src.w());
		} else {
			isSigned ? cc.sxtw(wide.x(), src.w()) : cc.mov(wide.w(), src.w());
		}
		src = wide;
	}
	isSigned ? cc.scvtf(d, src.x()) : cc.ucvtf(d, src.x());
}

/// fcvtzs and fcvtzu saturate and map NaN to 0 themselves (D11); results narrower than 32 bits are clamped.
void lowerFloatToInt(uint32_t id, const nir::Inst& inst, bool isSigned) {
	const auto to = static_cast<TypeId>(inst.type);
	const unsigned bits = bitsOf(to);
	Vec x = vec(inst.a);
	Gp d = defGp(id);
	const unsigned ow = bits == 64 ? 64 : 32;
	isSigned ? cc.fcvtzs(view(d, ow), x) : cc.fcvtzu(view(d, ow), x);
	if (bits >= 32) {
		return;
	}
	Gp limit = cc.newInt64();
	if (isSigned) {
		const uint32_t hi = bits == 8 ? 127 : 32767;
		const uint64_t lo = bits == 8 ? 0xFFFFFF80u : 0xFFFF8000u;
		cc.mov(limit.w(), hi);
		cc.cmp(d.w(), limit.w());
		cc.csel(d.w(), d.w(), limit.w(), Imm(static_cast<uint32_t>(CC::kLE)));
		cc.mov(limit.w(), static_cast<uint32_t>(lo));
		cc.cmp(d.w(), limit.w());
		cc.csel(d.w(), d.w(), limit.w(), Imm(static_cast<uint32_t>(CC::kGE)));
	} else {
		cc.mov(limit.w(), bits == 8 ? 0xFFu : 0xFFFFu);
		cc.cmp(d.w(), limit.w());
		cc.csel(d.w(), d.w(), limit.w(), Imm(static_cast<uint32_t>(CC::kLS)));
	}
}

// ---- memory -----------------------------------------------------------------------------------------------

/// True when one of the next instructions sign-extends the loaded value: the load can do that itself, and whoever
/// reads the value at its own width does not see it.
/// True when `r` is a narrow value as its load left it: extended to the whole register, by sign or by zeros. An
/// operation on it may leave anything above its width; the load does not.
bool isLoadedExtended(Ref r, bool bySign) const {
	return nir::isValueRef(r) && static_cast<N>(f_->insts[r].op) == N::Load && f_->deferred[r] == 0 &&
	       f_->regs[r].isValid() && bitsOf(static_cast<TypeId>(f_->insts[r].type)) < 32 &&
	       static_cast<TypeId>(f_->insts[r].type) != TypeId::Bool && (f_->signExtended[r] != 0) == bySign;
}

bool isSignExtendedLater(uint32_t id) const {
	constexpr uint32_t MAX_DISTANCE = 8;
	const auto end = std::min(static_cast<uint32_t>(f_->insts.size()), id + MAX_DISTANCE);
	for (uint32_t i = id + 1; i < end; ++i) {
		const auto& inst = f_->insts[i];
		if (static_cast<N>(inst.op) == N::Cast && inst.a == id && nir::castKind(inst.flags) == nir::CastKind::Sext) {
			return static_cast<TypeId>(inst.type) == TypeId::I64;
		}
	}
	return false;
}

/// The operand of a load that is executed whether or not its block is: it reads `address` if `holds`, and the
/// stack of this function otherwise, which can always be read (the 16 bytes at `sp` belong to this frame or to
/// the one of the caller). What it read there is not used.
Mem guardedOperand(Ref address, CC holds) {
	Gp target;
	if (isAddressPartDeferred(address)) {
		const auto parts = *matchAddress(address);
		target = cc.newInt64();
		emitAddressInto(target, parts, parts.scaledInput != nir::NONE && isScaledIndexDeferred(parts.offset));
	} else {
		target = gp(address).x();
	}
	const Gp stack = cc.newInt64(), chosen = cc.newInt64();
	cc.mov(stack, a64::sp);
	cc.csel(chosen, target, stack, Imm(static_cast<uint32_t>(holds)));
	++guardedLoadCount_;
	return a64::ptr(chosen);
}

void lowerLoad(uint32_t id, const nir::Inst& inst) {
	const auto t = static_cast<TypeId>(inst.type);
	const auto mem = guardedLoads_.has_value() ? guardedOperand(inst.a, *guardedLoads_) : memOperand(inst.a);
	if (isFp(t)) {
		Vec d = defVec(id, t);
		cc.ldr(d, mem);
		return;
	}
	Gp d = defGp(id);
	if (t != TypeId::Bool && bitsOf(t) < 64 && isSignExtendedLater(id)) {
		F().signExtended[id] = 1;
		bitsOf(t) == 32 ? cc.ldrsw(d.x(), mem) : bitsOf(t) == 16 ? cc.ldrsh(d.x(), mem) : cc.ldrsb(d.x(), mem);
		return;
	}
	switch (bitsOf(t)) {
	case 8:
		cc.ldrb(d.w(), mem);
		break;
	case 16:
		cc.ldrh(d.w(), mem);
		break;
	case 32:
		cc.ldr(d.w(), mem);
		break;
	default:
		cc.ldr(d.x(), mem);
		break;
	}
}

void lowerStore(const nir::Inst& inst) {
	const auto t = typeOfRef(inst.b);
	if (isFp(t)) {
		Vec v = vec(inst.b);
		cc.str(v, memOperand(inst.a));
		return;
	}
	Gp v = gpOrZero(inst.b);
	const auto mem = memOperand(inst.a);
	switch (bitsOf(t)) {
	case 8:
		cc.strb(v.w(), mem);
		break;
	case 16:
		cc.strh(v.w(), mem);
		break;
	case 32:
		cc.str(v.w(), mem);
		break;
	default:
		cc.str(v.x(), mem);
		break;
	}
}

void lowerAlloca(uint32_t id, const nir::Inst& inst) {
	auto& slot = F().allocas.at(inst.a);
	const auto& record = m_.functionAllocas(F().index)[inst.a];
	if (!slot.has_value()) {
		slot = newAlignedStackSlot(cc, record.size, record.align);
	}
	loadStackSlotAddress(cc, defGp(id), *slot, record.align);
}
