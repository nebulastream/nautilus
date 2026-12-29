// A part of TBCNirLowering.cpp, which includes it in the middle of `Lowering`: conditions.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- conditions -------------------------------------------------------------------------------------------

bool isBranch(uint32_t id) const {
	return static_cast<N>(insts_[id].op) == N::CondBr;
}

/// Whether `user`, the only user of `id`, is the branch that ends `block` and `id` its condition. A value that the
/// branch passes on instead, as an argument of an edge, needs a register.
bool isConditionOfBranch(const nir::BlockRecord& block, uint32_t user, uint32_t id) const {
	return user == block.first + block.count - 1 && isBranch(user) && insts_[user].a == id;
}

/// Whether there is a compare-and-branch for `cmp`: not for all comparisons of narrow values.
bool fusesIntoBranch(const nir::Inst& cmp) const {
	return nir::sizeOf(typeOfRef(cmp.a)) >= 4 || fusedBranchOp(cmp, false) != Op::COUNT;
}

/// Whether a comparison is part of what its only user does: a branch, or an `and` or `or` that is a range check or
/// that a branch splits.
bool foldsIntoCondition(const nir::BlockRecord& block, uint32_t id, const nir::Inst& cmp,
                        std::span<const uint32_t> users) const {
	if (users.size() != 1) {
		return false;
	}
	const uint32_t user = users[0];
	if (isConditionOfBranch(block, user, id)) {
		return fusesIntoBranch(cmp);
	}
	const auto op = static_cast<N>(insts_[user].op);
	if (op != N::And && op != N::Or) {
		return false;
	}
	if (isSplit(user) && fusesIntoBranch(cmp)) {
		return true;
	}
	const uint32_t outer = values_[user].localTemp && isInnerOfRange(user) ? uses_.users(user)[0] : user;
	const auto* range = rangeOf(outer);
	return range != nullptr && (range->lower == id || range->upper == id);
}

/// Whether the `and` or `or` `id`, whose users are all in its block, is the `RangeCheck::inner` of its only one.
bool isInnerOfRange(uint32_t id) const {
	const auto users = uses_.users(id);
	const auto* range = users.size() == 1 ? rangeOf(users[0]) : nullptr;
	return range != nullptr && range->inner == id;
}

/// Decides what becomes of `id`, an `and` or `or` in block `b` whose users are all in the block and decided
/// already: whether it is a range check, whether a branch splits it, and, as the result, whether it is folded.
bool foldsAsCondition(uint32_t b, uint32_t id, const nir::Inst& inst, std::span<const uint32_t> users) {
	const auto& block = blocks_[b];
	const uint32_t user = users[0];
	if (isInnerOfRange(id)) {
		if (isSplit(user)) {
			splits_.push_back(id);
		}
		return true; // `branchOn` and `lowerRangeCheck` skip it
	}
	const auto range = rangeCheck(block, id, inst);
	if (range) {
		ranges_.push_back(*range);
	}
	if (users.size() != 1) {
		return false;
	}
	if (range && range->rest == nir::NONE) { // one comparison
		const nir::Inst& select = insts_[user];
		return isConditionOfBranch(block, user, id) || isSplit(user) ||
		       (static_cast<N>(select.op) == N::Select && select.a == id && select.b != id && select.c != id);
	}
	const bool splits = isConditionOfBranch(block, user, id)
	                        ? ifRole_[b] != IfRole::Branches && leavesLoop(b, inst, insts_[user])
	                        : isSplit(user) && insts_[user].op == inst.op;
	if (splits) {
		splits_.push_back(id);
	}
	return splits;
}

/// Whether the branch that uses the folded `and` or `or` `id` jumps once per operand.
bool isSplit(uint32_t id) const {
	return !splits_.empty() && std::ranges::binary_search(splits_, id, std::greater {});
}

/// Whether the loop around block `b` ends where one operand of the `and` (`or`) alone decides the branch: `while (a
/// && b)`. Such a branch goes the same way until the last iteration, so a jump per operand is predicted, and
/// cheaper than bringing the operands together. (Elsewhere, on data that does not repeat, one branch is. And so it
/// is in the interpreter: every branch makes the address of the next instruction depend on the values it compares.)
bool leavesLoop(uint32_t b, const nir::Inst& condition, const nir::Inst& branch) const {
	const auto [header, end] = invariants_.loopAround(b);
	if (header == 0 || !program_.forJit) {
		return false;
	}
	const uint32_t* list = m_.extra.data() + branch.c;
	const uint32_t onTrue = branch.b, onFalse = nir::condBrList(list).falseBlock();
	const bool isAnd = static_cast<N>(condition.op) == N::And;
	const uint32_t decided = isAnd ? onFalse : onTrue, other = isAnd ? onTrue : onFalse;
	const uint32_t argc =
	    isAnd ? nir::condBrList(list).falseArgc() : list[1]; // (the moves of an edge need a label of their own)
	return other >= header && other <= end && (decided < header || decided > end) && argc == 0;
}

/// What the comparison `ref` of a value and a constant says about the value: it is at least (`isLower`) or at most
/// `bound`. Of the opposite comparison if `negate`.
struct Bound {
	nir::Ref x;
	bool isLower, isUnsigned;
	int64_t bound;
};
std::optional<Bound> boundOf(const nir::BlockRecord& block, nir::Ref ref, bool negate) const {
	if (!nir::isValueRef(ref) || !inBlock(block, ref) || static_cast<N>(insts_[ref].op) != N::Cmp ||
	    uses_.useCount(ref) != 1) {
		return std::nullopt;
	}
	const nir::Inst& cmp = insts_[ref];
	const auto type = typeOfRef(cmp.a);
	unsigned predicate = nir::cmpPredicate(cmp.flags); // eq ne lt le gt ge
	nir::Ref x = cmp.a, constant = cmp.b;
	if (predicate < nir::CMP_LT || (!isNarrowInteger(type) && type != TypeId::I64)) {
		return std::nullopt;
	}
	if (nir::isConstRef(x)) {
		std::swap(x, constant);
		predicate = predicate < nir::CMP_GT ? predicate + 2 : predicate - 2; // lt <-> gt, le <-> ge
	}
	if (nir::isConstRef(x) || !nir::isConstRef(constant)) {
		return std::nullopt;
	}
	if (negate) {
		predicate = 7 - predicate; // lt <-> ge, le <-> gt
	}
	const bool isUnsigned = nir::cmpIsUnsigned(cmp.flags);
	const auto value = static_cast<int64_t>(extended(m_.consts.record(constant).bits, bitWidth(type), !isUnsigned));
	// (an unsigned constant above the greatest signed one, or `value - 1` and `value + 1` that wrap)
	if (value == INT64_MIN || value == INT64_MAX || (isUnsigned && value < 0)) {
		return std::nullopt;
	}
	return Bound {x, predicate >= nir::CMP_GT, isUnsigned,
	              value + (predicate == nir::CMP_GT   ? 1
	                       : predicate == nir::CMP_LT ? -1
	                                                  : 0)};
}

/// The range check that the `and` or `or` `id` of two comparisons is: of its operands, or of the right one and the
/// end of the chain on the left, as `a && x >= 1 && x < 5` groups them.
std::optional<RangeCheck> rangeCheck(const nir::BlockRecord& block, uint32_t id, const nir::Inst& inst) const {
	const bool isOr = static_cast<N>(inst.op) == N::Or;
	const auto second = boundOf(block, inst.b, isOr);
	if (!second || !nir::isValueRef(inst.a)) {
		return std::nullopt;
	}
	const nir::Inst& left = insts_[inst.a];
	RangeCheck range {.id = id, .lower = inst.a, .upper = inst.b, .x = second->x, .negated = isOr};
	if (left.op == inst.op && inBlock(block, inst.a) && uses_.useCount(inst.a) == 1) {
		range.inner = inst.a;
		range.rest = left.a;
		range.lower = left.b;
	}
	const auto first = boundOf(block, range.lower, isOr);
	if (!first || first->x != second->x || first->isLower == second->isLower ||
	    first->isUnsigned != second->isUnsigned) {
		return std::nullopt;
	}
	const int64_t lo = first->isLower ? first->bound : second->bound;
	const int64_t hi = first->isLower ? second->bound : first->bound;
	const unsigned bits = bitWidth(typeOfRef(range.x));
	const int64_t min = first->isUnsigned ? 0 : bits == 64 ? INT64_MIN : -(int64_t {1} << (bits - 1));
	const int64_t max = bits == 64 ? INT64_MAX : (int64_t {1} << (first->isUnsigned ? bits : bits - 1)) - 1;
	if (lo > hi || lo < min || hi > max) { // an empty range, or a bound outside of the type
		return std::nullopt;
	}
	range.lo = static_cast<uint64_t>(lo);
	range.span = static_cast<uint64_t>(hi) - static_cast<uint64_t>(lo);
	return range;
}

/// The range check that the `and` or `or` `id` is, if it is one.
const RangeCheck* rangeOf(uint32_t id) const {
	const auto range = std::ranges::lower_bound(ranges_, id, std::greater {}, &RangeCheck::id);
	return range != ranges_.end() && range->id == id ? &*range : nullptr;
}

/// A comparison to emit: of two registers, as the type with the family index `index`.
struct Comparison {
	int index;
	unsigned predicate; // eq ne lt le gt ge
	uint16_t l = 0, r = 0;
};

/// Computes `x - lo` into a scratch register, to be compared with the span of the range.
Comparison emitRange(const RangeCheck& range) {
	const auto type = typeOfRef(range.x);
	const unsigned bits = bitWidth(type);
	const bool wide = bits == 64;
	uint16_t moved = reg(range.x);
	if (const auto offset = static_cast<int64_t>(0 - range.lo); bits < 32) {
		const auto x = std::exchange(moved, scratch(0));
		if (offset == 0) {
			emit(bits == 8 ? Op::CAST_ui8_ui32 : Op::CAST_ui16_ui32, moved, x);
		} else {
			emit(bits == 8 ? Op::ADD_ui8 : Op::ADD_ui16, moved, x, constSlot(extended(0 - range.lo, bits, false)));
		}
	} else if (offset != 0) {
		const auto x = std::exchange(moved, scratch(0));
		if (offset >= -32768 && offset <= 32767) {
			emit(wide ? Op::ADD_imm_i64 : Op::ADD_imm_i32, moved, x, static_cast<uint16_t>(offset));
		} else {
			emit(wide ? Op::ADD_i64 : Op::ADD_i32, moved, x, constSlot(extended(0 - range.lo, bits, false)));
		}
	}
	return {wide ? 7 : 6, range.negated ? 4u : 3u, moved, constSlot(range.span)};
}

/// The one comparison that the folded condition `id` is.
Comparison emitComparison(uint32_t id) {
	if (const auto* range = rangeOf(id)) {
		return emitRange(*range);
	}
	const nir::Inst& cmp = insts_[id];
	Comparison result = comparisonOf(cmp);
	result.l = reg(cmp.a);
	result.r = reg(cmp.b);
	return result;
}

/// Whether the register of a value narrower than 32 bits holds nothing above it. The register of a cast may be the
/// one of its operand.
bool isZeroExtended(nir::Ref r) const {
	const auto type = typeOfRef(r);
	if (type == TypeId::Bool) {
		return true;
	}
	if (nir::isConstRef(r)) {
		return m_.consts.record(r).bits >> bitWidth(type) == 0;
	}
	switch (static_cast<N>(insts_[r].op)) {
	case N::Load:
	case N::Add:
	case N::Sub:
	case N::Mul:
	case N::BAnd:
	case N::BOr:
	case N::BXor:
		return true;
	default:
		return false;
	}
}

/// How to compare the operands of `cmp`: narrow ones that are zero-extended like 32-bit ones, if that is the same.
Comparison comparisonOf(const nir::Inst& cmp) const {
	const unsigned predicate = nir::cmpPredicate(cmp.flags);
	int index = compareIndex(cmp);
	if ((index == 0 || index == 1 || index == 4 || index == 5) && (predicate < nir::CMP_LT || index >= 4) &&
	    isZeroExtended(cmp.a) && isZeroExtended(cmp.b)) {
		index = 6;
	}
	return {index, predicate};
}

/// Jumps to `target` if the condition `cond` is `when`, else continues behind, or at `otherwise` if that is a
/// label. Returns whether the last instruction is a fused branch that nothing jumps behind.
bool branchOn(nir::Ref cond, bool when, uint32_t target, uint32_t otherwise = kUnbound) {
	if (nir::isConstRef(cond) || !values_[cond].folded) {
		emitBranch(when ? Op::CJMP : Op::CJMPN, reg(cond), target);
		return false;
	}
	if (!isSplit(cond)) {
		const auto comparison = emitComparison(cond);
		emitFusedBranch(fusedOp(comparison, !when, Op::CJMP_EQ_i32), comparison.l, comparison.r, target);
		return true;
	}
	const nir::Inst& inst = insts_[cond];
	const bool decides = static_cast<N>(inst.op) == N::Or; // the value of an operand that decides the condition
	const RangeCheck* range = rangeOf(cond);
	const uint32_t skip = decides == when ? target : otherwise != kUnbound ? otherwise : newLabel();
	branchOn(range != nullptr ? range->rest : inst.a, decides, skip);
	bool fused;
	if (range != nullptr) {
		const auto comparison = emitRange(*range);
		emitFusedBranch(fusedOp(comparison, !when, Op::CJMP_EQ_i32), comparison.l, comparison.r, target);
		fused = true;
	} else {
		fused = branchOn(inst.b, when, target, otherwise);
	}
	if (skip != target && skip != otherwise) {
		bind(skip);
		return false;
	}
	return fused;
}

// `for (int32_t i = a; i < n; i = i + 1) x[i]` widens i in every iteration. The counter cannot wrap: `i + 1` is
// computed only where `i < n` holds. So a 64-bit register that counts it stays extended if it starts so, and the
// widening cast is the register itself.

/// Finds the i32 parameters of loop headers that are such counters and that a widening cast reads.
void findCounters() {
	std::vector<ControlFlowEdge> edges;
	for (uint32_t header = 1; header < blocks_.size(); ++header) {
		const auto& block = blocks_[header];
		const nir::Inst& branch = insts_[block.first + block.count - 1];
		if (static_cast<N>(branch.op) != N::CondBr || !nir::isValueRef(branch.a)) {
			continue;
		}
		// the comparison that keeps the loop going: `x < bound` or `x <= bound`, or several that all have to hold
		nir::Ref condition = branch.a;
		for (int i = 0; i < 4 && static_cast<N>(insts_[condition].op) == N::And; ++i) {
			const nir::Inst& both = insts_[condition];
			if (nir::isValueRef(both.b) && static_cast<N>(insts_[both.b].op) == N::Cmp) {
				findCounter(header, branch, insts_[both.b], edges);
			}
			if (!nir::isValueRef(both.a)) {
				break;
			}
			condition = both.a;
		}
		if (static_cast<N>(insts_[condition].op) == N::Cmp) {
			findCounter(header, branch, insts_[condition], edges);
		}
	}
}

/// The same for the loop header `header`, which ends in `branch` and stays in the loop only if `cmp` holds.
void findCounter(uint32_t header, const nir::Inst& branch, const nir::Inst& cmp, std::vector<ControlFlowEdge>& edges) {
	const auto& block = blocks_[header];
	const auto isCounter = [&](nir::Ref r) {
		return nir::isValueRef(r) && r >= block.first && r < block.first + block.argCount &&
		       typeOfRef(r) == TypeId::I32;
	};
	const unsigned predicate = nir::cmpPredicate(cmp.flags); // eq ne lt le gt ge
	const bool less = predicate == nir::CMP_LT || predicate == nir::CMP_LE,
	           greater = predicate == nir::CMP_GT || predicate == nir::CMP_GE;
	const nir::Ref x = less ? cmp.a : cmp.b, bound = less ? cmp.b : cmp.a;
	if ((!less && !greater) || !isCounter(x) || x == bound) {
		return;
	}
	const bool isUnsigned = nir::cmpIsUnsigned(cmp.flags);
	const auto extension = isUnsigned ? Extension::Zero : Extension::Sign;
	if (std::ranges::none_of(uses_.users(x), [&](uint32_t user) {
		    return widensI32(insts_[user]) &&
		           nir::castKind(insts_[user].flags) == (isUnsigned ? nir::CastKind::Zext : nir::CastKind::Sext);
	    })) {
		return;
	}
	const uint32_t trueBlock = branch.b;
	const uint32_t* list = m_.extra.data() + branch.c;
	if (nir::condBrList(list).falseBlock() == trueBlock) {
		return;
	}
	// the greatest value inside the loop, for a bound that is not constant the greatest of the type
	const int64_t typeMax = isUnsigned ? int64_t {0xFFFFFFFF} : int64_t {0x7FFFFFFF};
	const int64_t maxInLoop = (nir::isConstRef(bound) ? extendedConstant(bound, extension) : typeMax) -
	                          (predicate == nir::CMP_LT || predicate == nir::CMP_GT ? 1 : 0);
	if (edges.empty()) {
		edges = collectEdges(m_, insts_, blocks_);
		extended_.assign(insts_.size(), Extension::None);
	}
	bool counts = false, joins = false;
	std::vector<uint32_t> steps;
	for (auto e = firstEdgeTo(edges, header); e != edges.end() && e->to == header; ++e) {
		// (a converted `if` writes the parameters of the block behind it with selects)
		joins = joins || ifRole_[e->from] != IfRole::None;
		const nir::Ref next = e->args[x - block.first];
		if (!nir::isValueRef(next) || next == x) {
			continue;
		}
		const nir::Inst& add = insts_[next];
		int64_t step;
		if (static_cast<N>(add.op) != N::Add || add.a != x || !nir::isConstRef(add.b) ||
		    !smallImmediate(add.b, TypeId::I32, step) || step <= 0 || maxInLoop > typeMax - step ||
		    !onlyThrough(edges, header, trueBlock, blockIndexOf(next))) {
			continue; // a start value, whatever it is: extended on its edge
		}
		counts = true;
		steps.push_back(next);
	}
	if (counts && !joins) {
		extended_[x] = extension;
		for (const auto next : steps) {
			extended_[next] = extension;
		}
	}
}

static int64_t extend(uint64_t bits, Extension extension) {
	return extension == Extension::Sign ? static_cast<int64_t>(static_cast<int32_t>(bits))
	                                    : static_cast<int64_t>(static_cast<uint32_t>(bits));
}
int64_t extendedConstant(nir::Ref r, Extension extension) const {
	return extend(m_.consts.record(r).bits, extension);
}

Extension extensionOf(nir::Ref r) const {
	return extended_.empty() || inlining_ || !nir::isValueRef(r) ? Extension::None : extended_[r];
}
/// Whether the operand of `cast`, which widens an i32 value, is already in the register the way it extends it.
bool isExtendedAlready(const nir::Inst& cast) const {
	const auto extension = nir::castKind(cast.flags) == nir::CastKind::Sext ? Extension::Sign : Extension::Zero;
	return extensionOf(cast.a) == extension || extensionOfDivision(cast.a) == extension;
}
/// The same for a division of i32 values by a constant, which `lowerConstantDivision` computes with 64 bits.
Extension extensionOfDivision(nir::Ref r) const {
	if (!program_.forJit || !nir::isValueRef(r)) {
		return Extension::None;
	}
	const nir::Inst& inst = insts_[r];
	const auto op = static_cast<N>(inst.op);
	if ((op != N::Div && op != N::Rem) || static_cast<TypeId>(inst.type) != TypeId::I32 || !nir::isValueRef(inst.a) ||
	    !nir::isConstRef(inst.b)) {
		return Extension::None;
	}
	const bool isUnsigned = nir::hasUnsignedBit(inst.flags);
	const int64_t divisor = extend(m_.consts.record(inst.b).bits, isUnsigned ? Extension::Zero : Extension::Sign);
	if (divisor >= -1 && divisor <= 1) {
		return Extension::None;
	}
	return isUnsigned ? Extension::Zero : Extension::Sign;
}
/// How `argument` has to be extended when an edge passes it to `parameter`, a value of a loop header or not.
Extension extensionOnEdge(uint32_t parameter, nir::Ref argument) const {
	const auto extension = extensionOf(parameter);
	if (extension == Extension::None) {
		return Extension::None;
	}
	const bool extended = nir::isConstRef(argument) ? extendedConstant(argument, extension) ==
	                                                      static_cast<int64_t>(m_.consts.record(argument).bits)
	                                                : extensionOf(argument) == extension;
	return extended ? Extension::None : extension;
}

/// Whether the lowering of `inst` writes its result into a register that `defineResult` picks. The others have a
/// pinned register: a constant slot or the pointer of an alloca.
static bool definesRegister(const nir::Inst& inst) {
	switch (static_cast<N>(inst.op)) {
	case N::Alloca:
	case N::FuncAddr:
	case N::BindAddr:
	case N::DataAddr:
	case N::PtrConst:
		return false;
	default:
		return true;
	}
}

/// Whether `inst`, a division or a call, can continue at a landing pad.
bool entersPad(const nir::Inst& inst) const {
	uint32_t unwind = nir::NO_UNWIND;
	if (static_cast<N>(inst.op) == N::Div || static_cast<N>(inst.op) == N::Rem) {
		unwind = nir::isChecked(inst.flags) ? inst.c : nir::NO_UNWIND;
	} else {
		const uint32_t* list = m_.extra.data() + inst.c;
		unwind = nir::callList(list).unwind();
	}
	return unwind != nir::NO_UNWIND && unwind != nir::NO_CLEANUP;
}

/// The instruction after which `id`, defined in `block`, holds its value: itself, or the last parameter.
uint32_t definedAt(const nir::BlockRecord& block, uint32_t id) const {
	return std::max(id, block.first + block.argCount - (block.argCount > 0 ? 1 : 0));
}

/// Whether `other` is still needed, or written, in `block` while the register holds `id`: from the definition of
/// `id` to the end of its block. Values that are live into the successor are not looked for (see below).
bool interferes(const nir::BlockRecord& block, uint32_t id, uint32_t other) const {
	const uint32_t from = definedAt(block, id);
	if (inBlock(block, other)) {
		const bool parameters = id < block.first + block.argCount && other < block.first + block.argCount;
		if (parameters || other > from) {
			return true;
		}
	}
	return isReadAfter(block, other, from);
}

/// Whether an instruction of `block` behind `from` reads the register of `id`, possibly by way of a folded one.
bool isReadAfter(const nir::BlockRecord& block, uint32_t id, uint32_t from) const {
	const auto users = uses_.users(id);
	for (auto it = std::lower_bound(users.begin(), users.end(), block.first);
	     it != users.end() && *it < block.first + block.count; ++it) {
		const Value& user = values_[*it];
		if (user.folded && !user.localTemp) {
			continue; // below
		}
		if ((user.folded ? user.lastUse : *it) > from) {
			return true;
		}
	}
	return foldsAcross_ && std::ranges::any_of(users, [&](uint32_t user) {
		       return values_[user].folded && !values_[user].localTemp && isReadAfter(block, user, from);
	       });
}

/// Gives a value that is only passed on to a block parameter the register of the parameter, so that the edge needs
/// no move: `i = i + 1` at the end of a loop becomes one instruction. That is done for the arguments of an
/// unconditional branch from `B` to `T` whose value is defined in `B` and read nowhere else. Such a value is alive
/// from its definition to the end of `B`, and it may take the register of the parameter if no value that already
/// shares the register is alive there. Reads and writes in `B` are looked up. No sharing value can be alive at the
/// end of `B`: the only successor is `T`, which writes the parameter, the parameter is alive on entry to `T`, and
/// two values that share a register are never alive together. An instruction that can continue at a landing pad
/// would be a second successor, so there must be none while the value is alive.
void coalesceBlockArguments() {
	for (uint32_t b = 0; b < blocks_.size(); ++b) {
		const auto& block = blocks_[b];
		const nir::Inst& terminator = insts_[block.first + block.count - 1];
		if (static_cast<N>(terminator.op) != N::Br || ifRole_[b] == IfRole::Arm) {
			continue; // an arm is also computed when it is not taken, so it must not write the parameters
		}
		const uint32_t* list = m_.extra.data() + terminator.c;
		if (list[0] == 0) {
			continue;
		}
		const uint32_t pad = lastPadEntry_[b];
		for (uint32_t i = 0; i < list[0]; ++i) {
			const nir::Ref value = aliased(list[1 + i]);
			const uint32_t parameter = blocks_[terminator.a].first + i;
			if (!nir::isValueRef(value) || !inBlock(block, value) || !values_[value].localTemp ||
			    uses_.useCount(parameter) == 0 || values_[value].classRoot == values_[parameter].classRoot ||
			    values_[value].classRoot != value || !definesRegister(insts_[value]) ||
			    pad >= definedAt(block, value) ||
			    values_[value].classSize + values_[values_[parameter].classRoot].classSize > kMaxClassSize) {
				continue;
			}
			if (!classesInterfere(value, parameter)) {
				mergeClasses(parameter, value);
			}
		}
	}
}

/// Whether a member of the class of `value` cannot share a register with one of the class of `parameter`. All of
/// the first are block-local values that are passed on, so each is alive to the end of its own block.
bool classesInterfere(uint32_t value, uint32_t parameter) const {
	uint32_t member = value;
	do {
		const auto& block = blockOfValue(member);
		uint32_t other = parameter;
		do {
			if (interferes(block, member, other)) {
				return true;
			}
			other = values_[other].classNext;
		} while (other != parameter);
		member = values_[member].classNext;
	} while (member != value);
	return false;
}

uint32_t blockIndexOf(uint32_t id) const {
	auto it = std::upper_bound(blocks_.begin(), blocks_.end(), id,
	                           [](uint32_t v, const nir::BlockRecord& block) { return v < block.first; });
	return static_cast<uint32_t>(it - blocks_.begin()) - 1;
}
const nir::BlockRecord& blockOfValue(uint32_t id) const {
	return blocks_[blockIndexOf(id)];
}

void mergeClasses(uint32_t into, uint32_t from) {
	const uint32_t root = values_[into].classRoot, old = values_[from].classRoot;
	uint32_t member = from;
	do {
		values_[member].classRoot = root;
		member = values_[member].classNext;
	} while (member != from);
	values_[root].classSize += values_[old].classSize;
	std::swap(values_[into].classNext, values_[from].classNext); // joins the two circular lists
}

/// Gives the registers of the temporaries back whose last use is `id`. An instruction that reads all its operands
/// before it writes its result calls it before `defineResult`, so that the result can take an operand's register.
[[gnu::always_inline]] void releaseOperands(uint32_t id) {
	if (values_[id].released != kUnbound) { // else there is none, or they were released before
		releaseList(std::exchange(values_[id].released, kUnbound));
	}
}

void releaseList(uint32_t next) {
	do {
		Value& value = values_[next];
		if (value.pooled) {
			release(value);
		}
		next = value.nextReleased;
	} while (next != kUnbound);
}

/// Gives the registers of the temporaries back whose last use is `id`, and the result's own when it is never used.
[[gnu::always_inline]] void releaseAfter(uint32_t id) {
	releaseOperands(id);
	if (values_[id].pooled && values_[id].lastUse == 0) {
		release(values_[id]);
	}
}

void release(Value& value) {
	value.pooled = false;
	freeRegs_[value.isFloat].push_back(static_cast<uint16_t>(value.reg));
}
