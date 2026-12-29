// A part of A64NirLowering.cpp, which includes it in the middle of `Lowerer`: what the lowering finds out about a
// function before it emits it. Not a header: it is compiled as part of that one file, so that the class keeps internal
// linkage.

// ---- analysis ---------------------------------------------------------------------------------------------

void prepare(Fn& f, uint32_t function) {
	f.index = function;
	f.insts = m_.functionInsts(function);
	f.blocks = m_.functionBlocks(function);
	const auto n = f.insts.size();
	f.regs.assign(n, BaseReg());
	f.useCount.assign(n, 0);
	f.blockOf.assign(n, 0);
	f.addressUses.assign(n, 0);
	f.scaledUses.assign(n, 0);
	f.deferred.assign(n, 0);
	f.constBits.assign(n, 0);
	f.fusedCompare.assign(n, 0);
	f.shared.assign(f.blocks.size(), 0);
	f.soleUser.assign(n, nir::NONE);
	f.signExtended.assign(n, 0);
	f.preds.assign(f.blocks.size(), 0);
	f.converted.assign(f.blocks.size(), 0);
	const auto& record = m_.functions[function];
	nirbackend::checkStackSlots(m_.functionAllocas(function), "asmjit", maxStackSlotBytes<a64::Compiler>());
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
	for (uint32_t id = 0; id < n; ++id) {
		nir::forEachRef(f.insts[id], m_.extra.data(), nir::Level::SSA, [&](const uint32_t& ref) {
			if (nir::isValueRef(ref) && ref < n) {
				f.soleUser[ref] = ++f.useCount[ref] == 1 ? id : nir::NONE;
			}
		});
		countFlow(f, id);
	}
}

/// Counts the edges into the blocks and the calls that may throw.
void countFlow(Fn& f, uint32_t id) {
	const auto& inst = f.insts[id];
	const auto countEdge = [&](uint32_t to) {
		++f.preds[to];
		f.hasLoop |= to <= f.blockOf[id];
	};
	switch (static_cast<N>(inst.op)) {
	case N::Br:
		countEdge(inst.a);
		break;
	case N::CondBr: {
		const uint32_t* list = m_.extra.data() + inst.c;
		countEdge(inst.b);
		countEdge(nir::condBrList(list).falseBlock());
		break;
	}
	case N::Call:
	case N::CallIndirect: {
		const uint32_t* list = m_.extra.data() + inst.c;
		f.pendingChecks += nir::callList(list).unwind() != nir::NO_UNWIND ? 1 : 0;
		break;
	}
	default:
		break;
	}
}

static uint32_t accessSize(TypeId t) {
	return std::max<uint32_t>(nir::sizeOf(t), 1);
}

/// Counts the uses that fold into addresses; needs `f_` to be the function.
void analyzeAddresses() {
	if (!addressFusion_) {
		return;
	}
	auto& f = F();
	for (uint32_t id = 0; id < f.insts.size(); ++id) {
		const auto& inst = f.insts[id];
		switch (static_cast<N>(inst.op)) {
		case N::Load:
		case N::Store: {
			if (!nir::isValueRef(inst.a) || f.blockOf[inst.a] != f.blockOf[id] ||
			    static_cast<N>(f.insts[inst.a].op) != N::Add) {
				break;
			}
			// the address must fit the access: a signed 9-bit or scaled unsigned 12-bit displacement, or an index
			// shifted by the access size or not at all
			const auto t = static_cast<N>(inst.op) == N::Load ? static_cast<TypeId>(inst.type) : typeOfRef(inst.b);
			if (const auto parts = matchAddress(inst.a);
			    parts.has_value() && fitsAccess(*parts, accessSize(t)) &&
			    inst.a != (static_cast<N>(inst.op) == N::Store ? inst.b : nir::NONE)) {
				++f.addressUses[inst.a];
			}
			break;
		}
		case N::Add:
			if (const auto parts = matchAddress(id)) {
				if (parts->scaledInput != nir::NONE && f.blockOf[parts->offset] == f.blockOf[id]) {
					++f.scaledUses[parts->offset];
				}
			}
			break;
		default:
			break;
		}
	}
}

static bool fitsAccess(const AddressParts& parts, uint32_t size) {
	if (parts.offset == nir::NONE) {
		const int64_t disp = parts.disp;
		return (disp >= -256 && disp <= 255) || (disp >= 0 && disp % size == 0 && disp / size < 4096);
	}
	return parts.scaledInput == nir::NONE || parts.shift == 0 || (parts.shift <= 3 && (1u << parts.shift) == size);
}

std::optional<std::pair<Ref, uint32_t>> scaledOf(Ref candidate) {
	if (!nir::isValueRef(candidate)) {
		return std::nullopt;
	}
	const auto& c = F().insts[candidate];
	if (static_cast<TypeId>(c.type) != TypeId::I64) {
		return std::nullopt;
	}
	if (static_cast<N>(c.op) == N::Mul) {
		for (int side = 0; side < 2; ++side) {
			const Ref x = side == 0 ? c.a : c.b, k = side == 0 ? c.b : c.a;
			const auto value = constOf(k);
			if (value.has_value() && !constOf(x).has_value() && *value > 0 && std::has_single_bit(*value)) {
				return std::make_pair(x, static_cast<uint32_t>(std::countr_zero(*value)));
			}
		}
	} else if (static_cast<N>(c.op) == N::Shl) {
		const auto count = constOf(c.b);
		if (count.has_value() && *count <= 63 && !constOf(c.a).has_value()) {
			return std::make_pair(c.a, static_cast<uint32_t>(*count));
		}
	}
	return std::nullopt;
}

std::optional<AddressParts> matchAddress(uint32_t id) {
	if (!addressFusion_) {
		return std::nullopt;
	}
	const auto& add = F().insts[id];
	const auto type = static_cast<TypeId>(add.type);
	if (type != TypeId::Ptr && type != TypeId::I64) {
		return std::nullopt;
	}
	Ref base = add.a, offset = add.b;
	if (constOf(base).has_value() && constOf(offset).has_value()) {
		return std::nullopt;
	}
	AddressParts parts;
	if (const auto disp = constOf(offset); disp.has_value() && constFolding_) {
		const auto s = static_cast<int64_t>(*disp);
		if (s < INT32_MIN || s > INT32_MAX || constOf(base).has_value()) {
			return std::nullopt;
		}
		parts.base = base;
		parts.disp = static_cast<int32_t>(s);
		return parts;
	}
	if (type != TypeId::Ptr && !scaledOf(offset).has_value() && scaledOf(base).has_value()) {
		std::swap(base, offset);
	}
	parts.base = base;
	parts.offset = offset;
	if (const auto scaled = scaledOf(offset)) {
		parts.scaledInput = scaled->first;
		parts.shift = scaled->second;
	}
	return parts;
}

bool isScaledIndexDeferred(Ref r) const {
	return nir::isValueRef(r) && (f_->deferred[r] & kScaledIndex) != 0;
}
bool isAddressPartDeferred(Ref r) const {
	return nir::isValueRef(r) && (f_->deferred[r] & kAddressPart) != 0;
}

bool isExtendedIndexDeferred(Ref r) const {
	return nir::isValueRef(r) && (f_->deferred[r] & kExtendedIndex) != 0;
}

struct ExtendedIndex {
	Gp reg; ///< the W register that is extended
	bool isSigned;

	arm::Shift by(uint32_t shift) const {
		return isSigned ? a64::sxtw(shift) : a64::uxtw(shift);
	}
};
ExtendedIndex extendedIndex(Ref cast) {
	const auto& inst = F().insts[cast];
	return {gp(inst.a).w(), nir::castKind(inst.flags) == nir::CastKind::Sext};
}

/// True when the 32-bit operand of the extension `id` can be extended by the one address that reads it, scaled or
/// not: `[base, w, sxtw #k]`, or an `add` with an extended register.
bool foldsIntoAddress(uint32_t id, const nir::Inst& inst) {
	const auto& f = F();
	if (!addressFusion_ || static_cast<TypeId>(inst.type) != TypeId::I64 || constOf(inst.a).has_value()) {
		return false;
	}
	uint32_t user = f.soleUser[id];
	if (user == nir::NONE || f.blockOf[user] != f.blockOf[id]) {
		return false;
	}
	if (const auto scaled = scaledOf(user)) {
		// only as a scaled index that the address adds fold: they shift the register by up to 4
		return scaled->first == id && scaled->second <= 4 && f.scaledUses[user] == f.useCount[user];
	}
	if (static_cast<N>(f.insts[user].op) != N::Add) {
		return false;
	}
	const auto parts = matchAddress(user);
	return parts.has_value() && parts->offset == id && parts->scaledInput == nir::NONE;
}

Mem memFromParts(const AddressParts& parts) {
	auto base = gp(parts.base);
	if (parts.offset == nir::NONE) {
		return a64::ptr(base, parts.disp);
	}
	if (isExtendedIndexDeferred(parts.offset)) {
		const auto index = extendedIndex(parts.offset);
		return a64::ptr(base, index.reg, index.by(0));
	}
	if (parts.scaledInput != nir::NONE && isScaledIndexDeferred(parts.offset)) {
		if (isExtendedIndexDeferred(parts.scaledInput)) {
			const auto index = extendedIndex(parts.scaledInput);
			return a64::ptr(base, index.reg, index.by(parts.shift));
		}
		auto index = gp(parts.scaledInput);
		return parts.shift == 0 ? a64::ptr(base, index) : a64::ptr(base, index, arm::lsl(parts.shift));
	}
	return a64::ptr(base, gp(parts.offset));
}

Mem memOperand(Ref address) {
	if (isAddressPartDeferred(address)) {
		++fusedAddresses_;
		return memFromParts(*matchAddress(address));
	}
	return a64::ptr(gp(address));
}
