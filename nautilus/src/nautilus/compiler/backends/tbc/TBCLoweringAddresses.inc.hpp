// A part of TBCNirLowering.cpp, which includes it in the middle of `Lowering`: addresses and lifetimes.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- addresses --------------------------------------------------------------------------------------------

/// The byte offset of `ptr + constant`, if `id` is one that the 16-bit offset of a load or store can hold.
bool constantOffset(const nir::Inst& inst, nir::Ref& base, int64_t& offset) const {
	if (static_cast<N>(inst.op) != N::Add || static_cast<TypeId>(inst.type) != TypeId::Ptr) {
		return false;
	}
	base = inst.a;
	nir::Ref constant = inst.b;
	if (nir::isConstRef(base)) {
		std::swap(base, constant);
	}
	return nir::isValueRef(base) && nir::isConstRef(constant) && smallImmediate(constant, TypeId::I64, offset);
}

/// log2 of the factor if `inst` multiplies an i64 value by 1, 2, 4 or 8, else -1.
int scaleOf(const nir::Inst& inst) const {
	const auto op = static_cast<N>(inst.op);
	if ((op != N::Mul && op != N::Shl) || static_cast<TypeId>(inst.type) != TypeId::I64 || !nir::isValueRef(inst.a) ||
	    !nir::isConstRef(inst.b)) {
		return -1;
	}
	const uint64_t bits = m_.consts.record(inst.b).bits;
	if (op == N::Shl) {
		return bits <= 3 ? static_cast<int>(bits) : -1;
	}
	return bits == 1 ? 0 : bits == 2 ? 1 : bits == 4 ? 2 : bits == 8 ? 3 : -1;
}

/// Whether `inst` widens an i32 value to i64.
bool widensI32(const nir::Inst& inst) const {
	const auto kind = nir::castKind(inst.flags); // 0 sext, 1 zext
	return static_cast<N>(inst.op) == N::Cast && nir::isIntegerExtension(kind) &&
	       static_cast<TypeId>(inst.type) == TypeId::I64 && nir::isValueRef(inst.a) && typeOfRef(inst.a) == TypeId::I32;
}

bool accessesMemory(uint32_t id) const {
	const auto op = static_cast<N>(insts_[id].op);
	return op == N::Load || op == N::Store;
}

/// Whether `id` needs no instruction of its own: `ptr + constant` becomes the offset of the loads and stores that
/// use it, and the scaled (and widened) index of `ptr + index * size` becomes the operand of one indexed-address
/// instruction. The users must have been decided already.
bool foldsIntoUsers(uint32_t id, const nir::Inst& inst, std::span<const uint32_t> users) const {
	// `base + index`, whose base is an i64 as well as a pointer; at most one of its operands folds
	auto addsToPointer = [&](const nir::Inst& add) {
		const auto type = static_cast<TypeId>(add.type);
		const nir::Ref other = add.a == id ? add.b : add.a;
		return static_cast<N>(add.op) == N::Add && (type == TypeId::Ptr || type == TypeId::I64) &&
		       (add.a == id) != (add.b == id) && !nir::isConstRef(other) &&
		       !(other > id && isFoldedIndex(other)); // (one in front of `id` is not decided yet)
	};
	switch (static_cast<N>(inst.op)) {
	case N::Add: {
		nir::Ref base;
		int64_t offset;
		const unsigned elementSize = indexedElementSize(id, inst);
		if (elementSize == 0 && !constantOffset(inst, base, offset)) {
			return false;
		}
		return std::ranges::all_of(users, [&](uint32_t user) {
			const nir::Inst& access = insts_[user];
			const auto op = static_cast<N>(access.op);
			if (op != N::Load && (op != N::Store || access.b == id)) {
				return false;
			}
			const auto type = op == N::Load ? static_cast<TypeId>(access.type) : typeOfRef(access.b);
			return elementSize == 0 || nir::sizeOf(type) == elementSize;
		});
	}
	case N::Cmp:
		// a comparison that only selects: compare-and-select
		return fusedOp(comparisonOf(inst), false, Op::SELECT_EQ_i32) != Op::COUNT &&
		       std::ranges::all_of(users, [&](uint32_t user) {
			       const nir::Inst& select = insts_[user];
			       return static_cast<N>(select.op) == N::Select && select.a == id && select.b != id && select.c != id;
		       });
	case N::Mul:
	case N::Shl: // of a widened index, by the size of an element (`scaleOf`)
		return std::ranges::all_of(users, [&](uint32_t user) { return addsToPointer(insts_[user]); });
	case N::Cast:
		return widensI32(inst) && std::ranges::all_of(users, [&](uint32_t user) {
			       return (values_[user].folded && scaleOf(insts_[user]) >= 0) || addsToPointer(insts_[user]);
		       });
	default:
		return false;
	}
}

/// Whether `inst` only drops upper bits, or adds ones that nobody reads. Instructions read as many bits of a
/// register as their type has, so the users can read the register of the operand.
static bool isNarrowInteger(TypeId type) {
	return type == TypeId::I8 || type == TypeId::I16 || type == TypeId::I32;
}
bool isAlias(const nir::Inst& inst, unsigned bitsRead) const {
	const auto kind = nir::castKind(inst.flags); // 0 sext, 1 zext, 2 trunc
	const auto from = typeOfRef(inst.a), to = static_cast<TypeId>(inst.type);
	return isNarrowInteger(to) && nir::isValueRef(inst.a) &&
	       (kind == nir::CastKind::Trunc
	            ? from != TypeId::Bool
	            : nir::isIntegerExtension(kind) && isNarrowInteger(from) && nir::sizeOf(from) * 8 >= bitsRead);
}
/// How many low bits the instructions of a block read of the i32 value `id`, as far as it is worth to know: what
/// is computed only to be truncated. (C++ computes with 8 and 16 bits by way of int.)
uint8_t bitsRead(std::span<const uint32_t> users, uint32_t id) const {
	uint8_t bits = 0;
	for (const auto user : users) {
		const nir::Inst& inst = insts_[user];
		switch (static_cast<N>(inst.op)) {
		case N::Shl:
			if (inst.a != id || !nir::isConstRef(inst.b)) {
				return 32;
			}
			[[fallthrough]];
		case N::Add:
		case N::Sub:
		case N::Mul:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
			bits = std::max(bits, values_[user].bits);
			break;
		case N::Cast:
			if (nir::castKind(inst.flags) != nir::CastKind::Trunc || !isNarrowInteger(static_cast<TypeId>(inst.type))) {
				return 32;
			}
			bits = std::max(bits, static_cast<uint8_t>(nir::sizeOf(static_cast<TypeId>(inst.type)) * 8));
			break;
		default:
			return 32;
		}
	}
	return bits;
}
/// Whether `r` is a cast that has the register of its operand.
bool isAliased(nir::Ref r) const {
	return nir::isValueRef(r) && values_[r].folded && static_cast<N>(insts_[r].op) == N::Cast &&
	       (isNarrowInteger(static_cast<TypeId>(insts_[r].type)) || isExtendedAlready(insts_[r]));
}
/// The value whose register holds `r`, which is another one for a cast that is an alias.
nir::Ref aliased(nir::Ref r) const {
	while (isAliased(r)) {
		r = insts_[r].a;
	}
	return r;
}

/// The base register and the constant offset of a load or store address.
std::pair<uint16_t, uint16_t> foldedAddress(nir::Ref address) {
	nir::Ref base = 0;
	int64_t offset = 0;
	constantOffset(insts_[address], base, offset);
	return {reg(base), static_cast<uint16_t>(offset)};
}

/// Whether all users of the scaled index `index`, one of which is the addition to a pointer `user`, are such
/// additions that it is sure to fold into: `x[i]` and `y[i]` often share it.
bool onlyOffsetsPointers(uint32_t index, uint32_t user) const {
	const auto users = uses_.users(index);
	return !isHoisted(index) && users.front() > index &&
	       ((users.size() == 1 && users.front() == user) ||
	        (users.size() <= 4 && std::ranges::all_of(users, [&](uint32_t other) {
		         const nir::Inst& add = insts_[other];
		         const nir::Ref base = add.a == index ? add.b : add.a;
		         if (static_cast<N>(add.op) != N::Add || add.a == add.b ||
		             static_cast<TypeId>(add.type) != TypeId::Ptr || !nir::isValueRef(base)) {
			         return false;
		         }
		         // only one operand of an addition folds, so the other one must not be able to
		         const auto op = static_cast<N>(insts_[base].op);
		         return op != N::Mul && op != N::Shl && op != N::Cast;
	         })));
}

/// The size of the elements that `id`, `ptr + index * size`, can address as part of their loads and stores, else 0.
/// The scaled index is only added to pointers, which makes it fold in its turn.
unsigned indexedElementSize(uint32_t id, const nir::Inst& inst) const {
	if (static_cast<TypeId>(inst.type) != TypeId::Ptr || nir::isConstRef(inst.a) || nir::isConstRef(inst.b)) {
		return 0;
	}
	for (const auto index : {inst.b, inst.a}) {
		if (const int scale = scaleOf(insts_[index]); scale >= 0 && onlyOffsetsPointers(index, id)) {
			return 1u << scale;
		}
	}
	return 1; // two registers
}

/// The operands of `base + index`, whose index may be folded.
struct IndexedAddress {
	uint16_t base, index;
	int kind;  // the type of the index: 0 i32, 1 ui32, 2 i64
	int scale; // log2 of the element size
};
IndexedAddress indexedAddress(const nir::Inst& add) {
	nir::Ref base = add.a, index = add.b;
	if (isFoldedIndex(base)) {
		std::swap(base, index);
	}
	int scale = 0;
	if (isFoldedIndex(index) && scaleOf(insts_[index]) >= 0) {
		scale = scaleOf(insts_[index]);
		index = insts_[index].a;
	}
	int kind = 2;
	if (isFoldedIndex(index)) {
		kind = nir::castKind(insts_[index].flags) == nir::CastKind::Sext ? 0 : 1;
		index = insts_[index].a;
	}
	return {reg(base), reg(index), kind, scale};
}

/// Whether `r` is a scaled or widened index that its users compute.
bool isFoldedIndex(nir::Ref r) const {
	return nir::isValueRef(r) && values_[r].folded && !isAliased(r);
}
bool hasFoldedIndex(const nir::Inst& add) const {
	return isFoldedIndex(add.a) || isFoldedIndex(add.b);
}
/// Whether a folded address is the sum of two registers, not of one and a constant.
static bool isIndexed(const nir::Inst& add) {
	return !nir::isConstRef(add.a) && !nir::isConstRef(add.b);
}

/// `base + index` whose index is folded: one indexed-address instruction.
bool lowerIndexedAddress(uint32_t id, const nir::Inst& inst) {
	if (!hasFoldedIndex(inst)) {
		return false;
	}
	const auto address = indexedAddress(inst);
	releaseOperands(id);
	const auto dst = defineResult(id);
	if (address.kind == 0 && address.scale == 0 && dst == address.base && accumulateWidened(inst, address)) {
		return true;
	}
	emit(family(Op::ADDR_i32_x1, address.kind * 4 + address.scale), dst, address.base, address.index);
	return true;
}

/// `sum = sum + int64_t(x)`, which is a base and an index of bytes, in the register `sum`: the same as `accumulate`
/// if the instruction in front loads the i32 element `x` of an array.
bool accumulateWidened(const nir::Inst& add, const IndexedAddress& address) {
	if (out_.code.empty() || lastBound_ == out_.code.size() || out_.code.back().a != address.index) {
		return false;
	}
	Instr& previous = out_.code.back();
	const int load = previous.op - opIndex(Op::LOADX_i8_i32); // by index type, then by element type
	const nir::Ref cast = isFoldedIndex(add.b) ? add.b : add.a;
	const nir::Ref element = insts_[cast].a;
	if (load < 0 || load >= 18 || load % 6 != 2 || uses_.useCount(cast) != 1 || uses_.useCount(element) != 1 ||
	    static_cast<N>(insts_[element].op) != N::Load ||
	    (program_.forJit && (previous.b == address.base || previous.c == address.base))) {
		return false;
	}
	previous.op = opIndex(family(Op::ADDX_i32to64_i32, load / 6 * 5));
	previous.a = address.base;
	return true;
}

/// The indexed form of a load or store of type `type`; `op` is the first one of the family.
static Op indexedOp(Op op, int kind, TypeId type) {
	const int index = type == TypeId::Bool ? 0 : familyIndex(type, false);
	return family(op, kind * 6 + (index >= 8 ? index - 4 : index));
}

// ---- lifetimes --------------------------------------------------------------------------------------------

/// Fills `values_` and `lastPadEntry_`. Users come after what they use, so one pass that goes backward sees them
/// first. The use table lists them in order, so its ends tell the last one and whether all of them are in the
/// block, without another walk over the operands.
void analyzeValues() {
	if (inlining_ || invariants_.empty()) {
		analyzeValuesOf<false>();
	} else {
		analyzeValuesOf<true>();
	}
}
/// `kHoists`: whether other blocks than their own compute some of the values. A test for each value that is never
/// true would take a few percent of the lowering.
template <bool kHoists>
void analyzeValuesOf() {
	values_ = std::make_unique_for_overwrite<Value[]>(insts_.size());
	lastPadEntry_.assign(blocks_.size(), 0);
	foldsAcross_ = false;
	const uint32_t* nextHoisted = kHoists ? &invariants_.ids().back() : nullptr;
	uint32_t hoisted = kHoists ? *nextHoisted : nir::NONE; // the next one that the walk comes to
	for (uint32_t b = static_cast<uint32_t>(blocks_.size()); b-- > 0;) {
		const auto& block = blocks_[b];
		const uint32_t firstInst = block.first + block.argCount;
		bool folds = foldsAcross_; // whether an instruction of the block is folded, or one that may use its values
		bool truncates = false;
		for (uint32_t id = block.first + block.count; id-- > block.first;) {
			const nir::Inst& inst = insts_[id];
			const auto users = uses_.users(id);
			uint32_t lastUse = 0;
			bool local = true;
			const bool isAhead = kHoists && id == hoisted;
			if (isAhead) [[unlikely]] {
				hoisted = nextHoisted == invariants_.ids().data() ? nir::NONE : *--nextHoisted;
			}
			if (!users.empty()) {
				lastUse = users.back();
				local = users.front() >= block.first && lastUse < block.first + block.count && !isAhead;
			}
			if (folds && local) {
				for (const auto user : users) {
					lastUse = std::max(lastUse, values_[user].folded ? values_[user].lastUse : user);
					local &= !values_[user].folded || values_[user].localTemp;
				}
			}
			// (a value that a branch passes back to the loop around it has a user in front of it)
			const auto isFoldable = [&] {
				return !users.empty() && (local || (users.front() > id && !isAhead));
			};
			bool folded = false;
			uint8_t bits = 32;
			if (truncates && local && static_cast<TypeId>(inst.type) == TypeId::I32) {
				bits = bitsRead(users, id);
			}
			if (id >= firstInst) {
				switch (static_cast<N>(inst.op)) {
				case N::Add:
					// (most have a user that is neither a load nor a store)
					folded = local && lastUse != 0 && accessesMemory(lastUse) && foldsIntoUsers(id, inst, users);
					folds |= folded;
					break;
				case N::Mul:
				case N::Shl:
					folded = isFoldable() && scaleOf(inst) >= 0 && foldsIntoUsers(id, inst, users);
					folds |= folded;
					foldsAcross_ |= folded && !local;
					break;
				case N::Cast:
					// (stitched code widens it once if it has users in several blocks)
					folded = !users.empty() && ((local && isAlias(inst, bits)) ||
					                            (widensI32(inst) && isFoldable() &&
					                             (isExtendedAlready(inst) ||
					                              ((local || !program_.forJit) && foldsIntoUsers(id, inst, users)))));
					folds |= folded;
					foldsAcross_ |= folded && !local;
					truncates |= nir::castKind(inst.flags) == nir::CastKind::Trunc;
					break;
				case N::Cmp:
					folded = local && !users.empty() &&
					         (foldsIntoCondition(block, id, inst, users) || foldsIntoUsers(id, inst, users));
					folds |= folded;
					break;
				case N::And:
				case N::Or:
					if (local && !users.empty()) {
						folded = foldsAsCondition(b, id, inst, users);
						folds |= folded;
					}
					break;
				case N::Call: {
					const auto& callee = m_.callees.at(inst.a);
					if (static_cast<CalleeKind>(callee.kind) == CalleeKind::Internal && isSmall(callee.target)) {
						inlinedInsts_ += m_.functionInsts(callee.target).size();
					}
					[[fallthrough]];
				}
				case N::Div:
				case N::Rem:
				case N::CallIndirect:
					if (lastPadEntry_[b] == 0 && entersPad(inst)) {
						lastPadEntry_[b] = id;
					}
					break;
				default:
					break;
				}
			}
			uint32_t nextReleased = kUnbound;
			if (local && !folded && lastUse != 0) {
				nextReleased = std::exchange(values_[lastUse].released, id);
			}
			values_[id] = {.reg = kUnbound,
			               .lastUse = lastUse,
			               .released = kUnbound,
			               .nextReleased = nextReleased,
			               .classRoot = id,
			               .classNext = id,
			               .classSize = 1,
			               .localTemp = local,
			               .pooled = false,
			               .folded = folded,
			               .isFloat = nir::isFloat(static_cast<TypeId>(inst.type)),
			               .bits = bits};
		}
	}
}
