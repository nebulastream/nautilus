// A part of TBCStitcher.cpp, which includes it in the middle of `Stitcher`: code.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- code -------------------------------------------------------------------------------------------------------

void branchTo(uint32_t field, uint32_t targetWord) {
	if (!loops_.empty() && loopOf(targetWord) != currentLoop_) {
		crossings_.push_back({field, targetWord, currentLoop_});
		return;
	}
	if (targetWord <= currentWord_ && emit_.jumpBackShort(field, words_[targetWord])) {
		return;
	}
	wordFixups_.emplace_back(field, targetWord);
}

void emitPrologue() {
	const auto& fn = *fn_;
	const int64_t frameEnd = (int64_t {frameDistance(fn)} - kHeaderSlots) * kSlotBytes;
	// the arguments of a call are written before the callee makes this check
	const int64_t limit = frameEnd + int64_t {outgoingSlots_} * kSlotBytes;
	if (limit > (int64_t {1} << 30)) {
		emit_.patchJump(emit_.jump(), overflow_);
		return;
	}
	emit_.loadAddress(Registers::kScratch, Registers::kFrame, limit);
	emit_.patchJump(emit_.jumpIfScratchAbove(Registers::kContext, offsetof(VMContext, stitchedEnd)), overflow_);

	size_t constants = 0;
	for (const auto& [reg, bits] : fn.constants) {
		constants += slots_[reg].isRead(); // the others are part of the instructions
	}
	const bool initWithHelper = constants > kInlineConstants || !fn.allocaRegs.empty();
	callsAnything_ = hasInternalCalls_ || hasExternalCalls_ || initWithHelper;
	leaves_[functionIndex_] = !hasInternalCalls_ && !hasExternalCalls_;
	if (callsAnything_) {
		emit_.enterCaller();
	}
	// what a native function that calls back into the VM pushes its frames on; the frames of this function's
	// callees are gone by the time it returns, but they may have changed it
	stackSetOnEntry_ = hasHotExternalCalls_ && !hasInternalCalls_;
	if (stackSetOnEntry_) {
		setContextStack();
	}
	if (initWithHelper) {
		emit_.move(Registers::kIntArguments[0], Registers::kFrame);
		emit_.moveImmediate(Registers::kIntArguments[1], reinterpret_cast<uint64_t>(&fn));
		emit_.callNative(reinterpret_cast<const void*>(&tbcJitInitFrame));
	}
	for (const auto& [reg, bits] : fn.constants) {
		const auto& slot = slots_[reg];
		if (!slot.isRead()) {
			continue;
		}
		if (!initWithHelper && (slot.pin == kNoPin || slot.pinIsFloat || slot.written || slot.inFrame)) {
			emit_.storeImmediate(bits, Registers::kFrame, offsetOf(reg));
		}
		loadPin(reg);
	}
	for (const auto& [reg, offset] : fn.allocaRegs) {
		loadPin(reg);
	}
	for (const auto reg : fn.argRegs) {
		loadPin(reg);
	}
}

void setContextStack() {
	emit_.loadAddress(Registers::kScratch, Registers::kFrame,
	                  (int64_t {frameDistance(*fn_)} - kHeaderSlots) * kSlotBytes);
	emit_.store(Registers::kScratch, Registers::kContext, offsetof(VMContext, sp));
}

void emitInstruction(uint32_t word, uint32_t next) {
	const Instr& inst = fn_->code[word];
	currentWord_ = word;
	position_ = positions_[word];
	inColdCode_ = word >= fn_->coldStart;
	const OpcodeForm form = formOf(inst.op);
	switch (form.form) {
	case Form::Nop:
		return;
	case Form::Move:
		return copy(inst.a, inst.b);
	case Form::MoveImmediate:
		if (const auto& slot = slots_[inst.a]; slot.pin != kNoPin) {
			emit_.moveImmediate(slot.pin, movedImmediate(inst));
		} else {
			emit_.storeImmediate(movedImmediate(inst), Registers::kFrame, offsetOf(inst.a));
		}
		return;
	case Form::Jump:
		if (const auto target = targetOf(word); target != next) {
			branchTo(emit_.jump(), target);
		}
		return;
	case Form::Return:
		if (inst.a == kNoReg) {
			emit_.moveImmediate(Registers::kResult, 0);
		} else {
			read(Registers::kResult, inst.a);
			if (fn_->returnType == Type::f32) {
				emit_.zeroExtend(Registers::kResult, 32); // the rest of a floating-point register is undefined
			}
		}
		if (callsAnything_) {
			emit_.leaveCaller();
		}
		return emit_.ret();
	case Form::Call:
		return emitCall(inst);
	case Form::NativeCall: {
		const auto& site = program_.callsites[inst.b];
		return site.native == NativeCall::Dynamic
		           ? emitHelperCall(site, inst.a, reinterpret_cast<const void*>(&tbcJitExtCall), kNoReg)
		           : emitNativeCall(site, inst.a, kNoReg);
	}
	case Form::IndirectCall: {
		const auto& site = program_.callsites[inst.c];
		return site.native == NativeCall::Dynamic
		           ? emitHelperCall(site, inst.a, reinterpret_cast<const void*>(&tbcJitIndCall), inst.b)
		           : emitNativeCall(site, inst.a, inst.b);
	}
	case Form::CheckPending:
		return emitCheckPending(targetOf(word));
	case Form::Select:
		return emitSelect(inst, form, fn_->code[word + 1]);
	case Form::Shift:
		if (slots_[inst.c].constant) {
			return emitShift(inst, form);
		}
		break;
	case Form::ArithmeticImmediate:
		return emitImmediateOperation(inst, form, int32_t {static_cast<int16_t>(inst.c)});
	case Form::Arithmetic:
		if (const auto value = immediateOperand(inst, form)) {
			return emitImmediateOperation(inst, form, *value);
		}
#if defined(__x86_64__)
		return emitOperation(inst, form);
#endif
		break;
	case Form::Scaled:
		if (const auto value = immediateOperand(inst, form)) {
			const MachineReg to = resultRegister(inst.a, Registers::kTemporaries[0]);
			emit_.addScaled(to, inRegister(inst.c, Registers::kTemporaries[0]), inst.op - opIndex(Op::ADDR_i64_x1),
			                *value);
			return write(inst.a, to);
		}
#if defined(__x86_64__)
		return emitIndexedAddress(inst, form);
#endif
		break;
	case Form::Predicate:
		return emitPredicate(inst, form);
	case Form::Bool: {
		const MachineReg to = resultRegister(inst.a, Registers::kTemporaries[0]);
		const MachineReg l = inRegister(inst.b, Registers::kTemporaries[0]);
		const MachineReg r = inRegister(inst.c, Registers::kTemporaries[1]);
		emit_.logical(form.kind == ImmediateKind::And ? Logical::And : Logical::Or, to, l, r);
		write(inst.a, to);
		if (Emitter::kLogicalSetsFlags) {
			flagsEnd_ = code_.size();
			flagsSlot_ = inst.a;
		}
		return;
	}
#if defined(__x86_64__)
	case Form::Load:
		return emitLoad(inst, form);
	case Form::Store:
		return emitStore(inst, form);
	case Form::LoadAndAdd:
		return emitLoadAndAdd(inst, form);
	case Form::IndexedAddress:
		return emitIndexedAddress(inst, form);
#else
	case Form::Load:
	case Form::Store:
	case Form::LoadAndAdd:
	case Form::IndexedAddress:
		break;
#endif
	case Form::Compare:
		if (const auto value = immediateOperand(inst, form)) {
			return emitCompareAndBranch(inst, *value, word, next);
		}
		break;
	case Form::Stencil:
		if (flagsEnd_ == code_.size() && isTarget_[word] == 0 && emitOnFlags(inst, word)) {
			return;
		}
		break;
	}
	emitStencil(word, next);
}

/// An instruction that branches or selects on the bool that the one in front of it computed.
bool emitOnFlags(const Instr& inst, uint32_t word) {
	switch (static_cast<Op>(inst.op)) {
	case Op::CJMP:
	case Op::CJMPN:
		if (inst.a != flagsSlot_) {
			return false;
		}
		branchTo(emit_.jumpIf(static_cast<Op>(inst.op) == Op::CJMP ? Condition::Ne : Condition::Eq), targetOf(word));
		return true;
	case Op::SELECT:
		if (inst.b != flagsSlot_ || slots_[inst.a].pinIsFloat) {
			return false;
		}
		emitSelected(Condition::Ne, inst.a, inst.c, fn_->code[word + 1].a);
		return true;
	default:
		return false;
	}
}

/// The register that holds a slot: its pin, or `temporary` after a load. Leaves the flags alone.
MachineReg inRegister(uint16_t reg, MachineReg temporary) {
	const auto& slot = slots_[reg];
	if (slot.pin == kNoPin) {
		if (isImmediate(slot) && slot.bits != 0) {
			emit_.moveImmediate(temporary, slot.bits);
		} else {
			emit_.load(temporary, Registers::kFrame, offsetOf(reg));
		}
		return temporary;
	}
	if (slot.pinIsFloat) {
		emit_.moveFloatToInt(temporary, slot.pin);
		return temporary;
	}
	return slot.pin;
}
MachineReg inFloatRegister(uint16_t reg, MachineReg temporary) {
	const auto& slot = slots_[reg];
	if (slot.pinIsFloat) {
		return slot.pin;
	}
	if (slot.pin != kNoPin) {
		emit_.moveIntToFloat(temporary, slot.pin);
	} else {
		emit_.loadFloat(temporary, Registers::kFrame, offsetOf(reg));
	}
	return temporary;
}
/// The integer register to compute the new value of a slot in; `write` puts it into its place.
MachineReg resultRegister(uint16_t reg, MachineReg temporary) const {
	const auto& slot = slots_[reg];
	return slot.pin == kNoPin || slot.pinIsFloat ? temporary : slot.pin;
}

void emitShift(const Instr& inst, const OpcodeForm& form) {
	const MachineReg to = resultRegister(inst.a, Registers::kTemporaries[0]);
	const MachineReg from = inRegister(inst.b, Registers::kTemporaries[0]);
	const auto amount = static_cast<uint32_t>(slots_[inst.c].bits) & (form.wide ? 63 : 31);
	emit_.shiftImmediate(form.shift, form.wide, to, from, amount);
	write(inst.a, to);
}

/// Compares integers into a bool.
void emitPredicate(const Instr& inst, const OpcodeForm& form) {
	const auto& temporaries = Registers::kTemporaries;
	const auto value = predicateImmediate(inst, form);
	const MachineReg l = inRegister(inst.b, temporaries[0]);
	const MachineReg r = value ? l : inRegister(inst.c, temporaries[1]);
	const MachineReg to = resultRegister(inst.a, Registers::kScratch);
	const bool isZero = Emitter::kZeroesFirst && to != l && to != r;
	if (isZero) {
		emit_.moveImmediate(to, 0);
	}
	if (form.bits != 0) {
		value ? emit_.compareNarrow8(l, *value) : emit_.compareNarrow(form.bits, l, r);
	} else {
		value ? emit_.compareImmediate(form.wide, l, *value) : emit_.compare(form.wide, l, r);
	}
	emit_.setCondition(form.condition, to, isZero);
	write(inst.a, to);
}

#if defined(__x86_64__)
/// The address that the operands `base` and `c` of an instruction name; uses the two temporaries.
Address addressIn(uint16_t base, uint16_t c, const OpcodeForm& form) {
	Address address {inRegister(base, Registers::kTemporaries[0])};
	if (form.index == IndexKind::Offset) {
		address.offset = static_cast<int16_t>(c);
	} else if (form.index != IndexKind::None) {
		address.index = inRegister(c, Registers::kTemporaries[1]);
		address.scale = form.scale;
		if (form.index != IndexKind::Whole) {
			emit_.widen(form.index == IndexKind::Signed32, Registers::kTemporaries[1], address.index);
			address.index = Registers::kTemporaries[1];
		}
	}
	return address;
}
static Address inFrame(uint16_t reg) {
	return {Registers::kFrame, Address::kNoIndex, 0, static_cast<int32_t>(offsetOf(reg))};
}
MachineReg floatResultRegister(uint16_t reg) const {
	return slots_[reg].pinIsFloat ? slots_[reg].pin : Registers::kFloatTemporaries[0];
}

void emitLoad(const Instr& inst, const OpcodeForm& form) {
	const Address from = addressIn(inst.b, inst.c, form);
	if (form.isFloat) {
		const MachineReg to = floatResultRegister(inst.a);
		emit_.loadFloatValue(form.size == 3, to, from);
		return writeFloat(inst.a, to);
	}
	const MachineReg to = resultRegister(inst.a, Registers::kScratch);
	emit_.loadValue(form.size, to, from);
	write(inst.a, to);
}

void emitStore(const Instr& inst, const OpcodeForm& form) {
	const Address to = addressIn(inst.a, inst.c, form);
	if (form.isFloat) {
		return emit_.storeFloatValue(form.size == 3, inFloatRegister(inst.b, Registers::kFloatTemporaries[0]), to);
	}
	if (const auto value = storedImmediate(inst, form)) {
		return emit_.storeConstant(form.size, *value, to);
	}
	emit_.storeValue(form.size, inRegister(inst.b, Registers::kScratch), to);
}

void emitLoadAndAdd(const Instr& inst, const OpcodeForm& form) {
	const Address from = addressIn(inst.b, inst.c, form);
	if (form.isFloat) {
		const MachineReg to = inFloatRegister(inst.a, Registers::kFloatTemporaries[0]);
		emit_.addFloat(form.size == 3, to, from);
		return writeFloat(inst.a, to);
	}
	const auto& slot = slots_[inst.a];
	const bool wide = form.size == 3 || form.widens;
	if (form.widens || slot.pin == kNoPin || slot.pinIsFloat) {
		form.widens ? emit_.loadSignExtended(Registers::kScratch, from)
		            : emit_.loadValue(form.size, Registers::kScratch, from);
		if (slot.pin == kNoPin) {
			emit_.operate(Emitter::Operation::Add, wide, Registers::kScratch, inFrame(inst.a));
			return write(inst.a, Registers::kScratch);
		}
		const MachineReg to = inRegister(inst.a, Registers::kTemporaries[0]);
		emit_.operate(Emitter::Operation::Add, wide, to, Registers::kScratch);
		return write(inst.a, to);
	}
	emit_.operate(Emitter::Operation::Add, wide, slot.pin, from);
}

void emitIndexedAddress(const Instr& inst, const OpcodeForm& form) {
	const Address address = addressIn(inst.b, inst.c, form);
	const MachineReg to = resultRegister(inst.a, Registers::kScratch);
	if (address.scale == 0 && (to == address.base || to == address.index)) {
		emit_.operate(Emitter::Operation::Add, true, to, to == address.base ? address.index : address.base);
	} else {
		emit_.addressOf(to, address);
	}
	write(inst.a, to);
}

/// `a = b op c` for integers. A slot that has no register is read by the instruction itself.
void emitOperation(const Instr& inst, const OpcodeForm& form) {
	using Operation = Emitter::Operation;
	static constexpr Operation kOperations[] = {Operation::Add, Operation::Subtract, Operation::Multiply,
	                                            Operation::And, Operation::Or,       Operation::Xor};
	const Operation op = kOperations[static_cast<uint8_t>(form.kind)];
	const auto isInRegister = [&](uint16_t reg) {
		return slots_[reg].pin != kNoPin;
	};
	const auto operate = [&](MachineReg to, uint16_t from) {
		if (isInRegister(from) || isImmediate(slots_[from])) {
			emit_.operate(op, form.wide, to, inRegister(from, Registers::kTemporaries[1]));
		} else {
			emit_.operate(op, form.wide, to, inFrame(from));
		}
	};
	const MachineReg to = resultRegister(inst.a, Registers::kScratch);
	uint16_t left = inst.b, right = inst.c;
	const auto isResult = [&](uint16_t reg) {
		return isInRegister(reg) && !slots_[reg].pinIsFloat && slots_[reg].pin == to;
	};
	if (op != Operation::Subtract && (isResult(right) || !isInRegister(left))) {
		std::swap(left, right);
	}
	if (isResult(right) && !isResult(left)) { // a subtraction
		emit_.negate(form.wide, to);
		if (isInRegister(left) || isImmediate(slots_[left])) {
			emit_.operate(Operation::Add, form.wide, to, inRegister(left, Registers::kTemporaries[1]));
		} else {
			emit_.operate(Operation::Add, form.wide, to, inFrame(left));
		}
	} else if (op == Operation::Add && !isResult(left) && isInRegister(left) && isInRegister(right)) {
		const MachineReg base = inRegister(left, Registers::kTemporaries[0]);
		emit_.addressOf(to, {base, inRegister(right, Registers::kTemporaries[1])}, form.wide);
	} else {
		read(to, left);
		operate(to, right);
	}
	if (form.bits != 0) {
		emit_.zeroExtend(to, form.bits);
	}
	write(inst.a, to);
}
#endif

void emitImmediateOperation(const Instr& inst, const OpcodeForm& form, int32_t value) {
	const MachineReg to = resultRegister(inst.a, Registers::kTemporaries[0]);
	const MachineReg from = inRegister(inst.b, Registers::kTemporaries[0]);
	switch (form.kind) {
	case ImmediateKind::Add:
	case ImmediateKind::Subtract:
		// Always all 64 bits, since nobody reads the upper half of an i32: recent x86-64 processors add a small
		// constant while they rename the registers, but only to a whole register.
		emit_.add(true, to, from, form.kind == ImmediateKind::Add ? value : -value);
		break;
	case ImmediateKind::Multiply:
		emit_.multiply(form.wide, to, from, value);
		break;
	default:
		emit_.logicalImmediate(form.kind == ImmediateKind::And  ? Logical::And
		                       : form.kind == ImmediateKind::Or ? Logical::Or
		                                                        : Logical::Xor,
		                       form.wide, to, from, value);
	}
	if (form.bits != 0) {
		emit_.zeroExtend(to, form.bits);
	}
	write(inst.a, to);
}

void emitCompareAndBranch(const Instr& inst, int32_t value, uint32_t word, uint32_t next) {
	const uint32_t index = inst.op - opIndex(Op::CJMP_EQ_i32);
	const uint32_t target = targetOf(word);
	const uint32_t otherwise = word + static_cast<uint32_t>(elseOffset(fn_->code[word + 1]));
	const MachineReg l = inRegister(inst.a, Registers::kTemporaries[0]);
	if (target <= word) {
		emit_.alignLoopEnd(value >= -128 && value < 128 ? 10 : 13, words_[target]);
	}
	emit_.compareImmediate((index & 1) != 0, l, value);
	branchTo(emit_.jumpIf(static_cast<Condition>(index / 2)), target);
	if (otherwise != next) {
		branchTo(emit_.jump(), otherwise);
	}
}

/// Compare and select without a branch. It has five operands, too many for a stencil per placement.
void emitSelect(const Instr& inst, const OpcodeForm& form, const Instr& values) {
	const auto& temporaries = Registers::kTemporaries;
	Condition condition;
	const bool isFloatResult = slots_[inst.a].pinIsFloat;
	if (inst.op >= opIndex(Op::SELECT_EQ_f32)) {
		const uint32_t index = inst.op - opIndex(Op::SELECT_EQ_f32);
		static constexpr Condition kConditions[] = {Condition::FloatEq, Condition::FloatNe, Condition::FloatGt,
		                                            Condition::FloatGe, Condition::FloatGt, Condition::FloatGe};
		condition = kConditions[index / 2];
		MachineReg l = inFloatRegister(inst.b, Registers::kFloatTemporaries[0]);
		MachineReg r = inFloatRegister(inst.c, Registers::kFloatTemporaries[1]);
		uint16_t greater = inst.b, other = inst.c;
		if (index / 2 == 2 || index / 2 == 3) {
			std::swap(l, r); // less than
			std::swap(greater, other);
		}
		if constexpr (Emitter::kHasMinMax) {
			// `l > r ? l : r` and `l > r ? r : l`; the second operand of the instruction is the result if they
			// are unordered or equal
			const bool isMax = values.a == greater && values.b == other;
			if (condition == Condition::FloatGt && l != r && (isMax || (values.a == other && values.b == greater))) {
				const MachineReg first = isMax ? l : r, second = isMax ? r : l;
				const MachineReg to = isFloatResult && slots_[inst.a].pin != second ? slots_[inst.a].pin
				                      : second == Registers::kFloatTemporaries[0]   ? Registers::kFloatTemporaries[1]
				                                                                    : Registers::kFloatTemporaries[0];
				emit_.moveFloat(to, first);
				emit_.minMax((index & 1) != 0, isMax, to, second);
				return writeFloat(inst.a, to);
			}
		}
		emit_.compareFloat((index & 1) != 0, l, r);
	} else {
		const uint32_t index = inst.op - opIndex(Op::SELECT_EQ_i32);
		condition = static_cast<Condition>(index / 2); // the signed predicates, then the unsigned orderings
		const MachineReg l = inRegister(inst.b, temporaries[0]);
		if (const auto value = immediateOf(ImmediateKind::Compare, form.wide, inst.c)) {
			emit_.compareImmediate((index & 1) != 0, l, *value);
		} else {
			emit_.compare((index & 1) != 0, l, inRegister(inst.c, temporaries[1]));
		}
	}
	if constexpr (Emitter::kSelectsFloats) {
		if (isFloatResult) {
			const MachineReg ifTrue = inFloatRegister(values.a, Registers::kFloatTemporaries[0]);
			const MachineReg ifFalse = inFloatRegister(values.b, Registers::kFloatTemporaries[1]);
			return emit_.selectFloat(condition, slots_[inst.a].pin, ifTrue, ifFalse);
		}
	}
	emitSelected(condition, inst.a, values.a, values.b);
}

/// Copies one of two slots, as the flags tell.
void emitSelected(Condition condition, uint16_t dst, uint16_t trueSlot, uint16_t falseSlot) {
	const auto& temporaries = Registers::kTemporaries;
	const MachineReg ifTrue = inRegister(trueSlot, temporaries[0]);
	const MachineReg ifFalse = inRegister(falseSlot, temporaries[1]);
	const MachineReg to = resultRegister(dst, temporaries[1]);
	emit_.select(condition, to, ifTrue, ifFalse);
	write(dst, to);
}

/// A call of another function of the program. The callee keeps the frame and context registers and nothing
/// else.
void emitCall(const Instr& inst) {
	const auto& site = program_.callsites[inst.c];
	const auto& callee = program_.functions[inst.b];
	const int64_t distance = int64_t {frameDistance(*fn_)} * kSlotBytes;
	savePins(false);
	if (distance + int64_t {outgoingSlots_} * kSlotBytes < (int64_t {1} << 30)) { // otherwise it is never reached
		for (size_t i = 0; i < site.argRegs.size(); ++i) {
			copyTo(distance + offsetOf(callee.argRegs[i]), site.argRegs[i]);
		}
		emit_.addImmediate(Registers::kFrame, distance);
		calls_.emplace_back(emit_.call(), inst.b);
		emit_.addImmediate(Registers::kFrame, -distance);
	}
	if (inst.a != kNoReg) {
		write(inst.a, Registers::kResult);
	}
	restorePins(inst.a);
}

/// Loads an argument of a native call. Pins that are argument registers too may already be overwritten, but the
/// ones that do not survive the call are in their slots at this point.
void loadArgument(MachineReg to, uint16_t reg) {
	const auto& slot = slots_[reg];
	if (isImmediate(slot)) {
		emit_.moveImmediate(to, slot.bits);
	} else if (slot.pin != kNoPin && survivesNativeCalls(slot)) {
		emit_.move(to, slot.pin);
	} else if (slot.pin != to || slot.pinIsFloat) {
		emit_.load(to, Registers::kFrame, offsetOf(reg));
	}
}
void loadArgument(MachineReg to, uint16_t reg, Type type) {
	loadArgument(to, reg);
	if (type == Type::i8 || type == Type::i16) {
		emit_.signExtend(to, type == Type::i8 ? 8 : 16);
	} else if (type == Type::b || type == Type::ui8 || type == Type::ui16) {
		emit_.zeroExtend(to, type == Type::ui16 ? 16 : 8); // the rest of the slot is undefined
	}
}

/// A call that passes all arguments the way the C calling convention does (classifyCallSite), to the target of
/// the site or the one in `targetReg`.
void emitNativeCall(const CallSite& site, uint16_t dst, uint16_t targetReg) {
	if (!stackSetOnEntry_) {
		setContextStack();
	}
	savePins(true);

	uint32_t ints = 0, floats = 0;
	stackArguments_.clear();
	for (size_t i = 0; i < site.argRegs.size(); ++i) {
		const bool inFloat = isFloat(site.argTypes[i]);
		if (inFloat ? floats++ >= Registers::kFloatArguments : ints++ >= std::size(Registers::kIntArguments)) {
			stackArguments_.push_back(i);
		}
	}
	const auto stackBytes = static_cast<int64_t>((stackArguments_.size() * kSlotBytes + 15) & ~size_t {15});
	if (stackBytes != 0) {
		emit_.addImmediate(Registers::kStack, -stackBytes);
		for (size_t i = 0; i < stackArguments_.size(); ++i) {
			const auto argument = stackArguments_[i];
			loadArgument(Registers::kScratch, site.argRegs[argument], site.argTypes[argument]);
			emit_.store(Registers::kScratch, Registers::kStack, static_cast<int64_t>(i) * kSlotBytes);
		}
	}
	ints = floats = 0;
	for (size_t i = 0; i < site.argRegs.size(); ++i) {
		const auto reg = site.argRegs[i];
		if (!isFloat(site.argTypes[i])) {
			if (ints < std::size(Registers::kIntArguments)) {
				loadArgument(Registers::kIntArguments[ints++], reg, site.argTypes[i]);
			}
		} else if (floats < Registers::kFloatArguments) {
			const auto to = static_cast<MachineReg>(floats++);
			if (!(slots_[reg].pinIsFloat && slots_[reg].pin == to)) {
				emit_.loadFloat(to, Registers::kFrame, offsetOf(reg));
			}
		}
	}
	if (targetReg == kNoReg) {
		emit_.callNative(site.target);
	} else {
		loadArgument(Registers::kScratch, targetReg);
		emit_.callRegister(Registers::kScratch);
	}
	if (stackBytes != 0) {
		emit_.addImmediate(Registers::kStack, stackBytes);
	}

	if (dst != kNoReg && site.returnType != Type::v) {
		if (isFloat(site.returnType)) {
			if (slots_[dst].pinIsFloat) {
				emit_.moveFloat(slots_[dst].pin, Registers::kFloatResult);
			} else {
				emit_.storeFloat(Registers::kFloatResult, Registers::kFrame, offsetOf(dst));
			}
		} else {
			normalizeResult(site.returnType);
			write(dst, Registers::kResult);
		}
	}
	restorePins(dst);
}

/// Only the bits of its type are defined in the register of a native result.
void normalizeResult(Type type) {
	switch (type) {
	case Type::b:
		return emit_.normalizeBool(Registers::kResult);
	case Type::i8:
	case Type::ui8:
		return emit_.zeroExtend(Registers::kResult, 8);
	case Type::i16:
	case Type::ui16:
		return emit_.zeroExtend(Registers::kResult, 16);
	case Type::i32:
	case Type::ui32:
		return emit_.zeroExtend(Registers::kResult, 32);
	default:
		return;
	}
}

/// A call that a helper makes from the values in the slots:
/// uint64_t helper(context, site, frame, dst, target); it returns 0 if the call failed.
void emitHelperCall(const CallSite& site, uint16_t dst, const void* helper, uint16_t targetReg) {
	if (!stackSetOnEntry_) {
		setContextStack();
	}
	savePins(true);
	for (const auto reg : site.argRegs) {
		writeBack(reg);
	}
	const auto& arguments = Registers::kIntArguments;
	if (targetReg != kNoReg) {
		loadArgument(arguments[4], targetReg);
	}
	emit_.move(arguments[0], Registers::kContext);
	emit_.moveImmediate(arguments[1], reinterpret_cast<uint64_t>(&site));
	emit_.move(arguments[2], Registers::kFrame);
	emit_.moveImmediate(arguments[3], dst);
	emit_.callNative(helper);
	emit_.move(Registers::kScratch, Registers::kResult);
	emit_.patchJump(emit_.jumpIfScratchZero(), unwind_);
	if (dst != kNoReg) {
		loadPin(dst);
	}
	restorePins(dst);
}

/// Branches if the innermost exception frame has a pending exception (exceptionPending).
void emitCheckPending(uint32_t target) {
	static_assert(sizeof(std::exception_ptr) == sizeof(void*));
	emit_.load(Registers::kScratch, Registers::kContext, offsetof(VMContext, exceptionFrame));
	emit_.load(Registers::kScratch, Registers::kScratch, 0);
	const uint32_t noFrame = emit_.jumpIfScratchZero();
	emit_.load(Registers::kScratch, Registers::kScratch, offsetof(ExceptionFrame, pending));
	branchTo(emit_.jumpIfScratchNotZero(), target);
	emit_.patchJump(noFrame, code_.size());
}

void emitStencil(uint32_t word, uint32_t next) {
	const Instr& inst = fn_->code[word];
	if (inst.op >= kOpCount) {
		whyNot_ = "unknown opcode";
		return;
	}
	const OpcodeOperands& operands = kOperands[inst.op];
	const uint16_t regs[] = {inst.a, inst.b, inst.c, (operands.registers & 8) != 0 ? fn_->code[word + 1].a : kNoReg};
	MachineReg pins[] = {kNoPin, kNoPin, kNoPin, kNoPin};
	uint32_t pinned = 0; // the operands in registers, like `operands.registers`
	for (uint32_t left = operands.registers; left != 0; left &= left - 1) {
		const auto i = static_cast<uint32_t>(std::countr_zero(left));
		pins[i] = slots_[regs[i]].pin;
		pinned |= uint32_t {pins[i] != kNoPin} << i;
	}
	bool anyInt = false, anyFloat = false;
	if (inst.op == opIndex(Op::SELECT)) { // copies slots of either kind
		for (const uint32_t i : {0, 2, 3}) {
			if ((pinned >> i & 1) != 0) {
				(slots_[regs[i]].pinIsFloat ? anyFloat : anyInt) = true;
			}
		}
	}
	const uint32_t op = anyFloat ? kSelectFloat : inst.op;

	const StencilRow* row = nullptr;
	bool loadResult = false;
	if (!(anyInt && anyFloat)) {
		auto place = (pinned & 1) != 0 ? Place::Register : Place::Memory;
		if (operands.writes && (pinned & 1) != 0) {
			// the operands in the same register as the result; the stencils expect at most one
			const uint32_t shared = pinned >> 1 & (uint32_t {regs[1] == regs[0]} | uint32_t {regs[2] == regs[0]} << 1 |
			                                       uint32_t {regs[3] == regs[0]} << 2);
			static constexpr Place kPlaces[] = {Place::Register, Place::SameAsB, Place::SameAsC, Place::Memory,
			                                    Place::SameAsD,  Place::Memory,  Place::Memory,  Place::Memory};
			place = kPlaces[shared];
			loadResult = place == Place::Memory;
		}
		// (an opcode that also reads its result has no stencils for a shared register)
		row = operands.updates && loadResult ? nullptr : stencils_.find(op, placementCode(place, pinned >> 1));
		if (row == nullptr && operands.writes && !operands.updates && place != Place::Memory) {
			loadResult = true;
			row = stencils_.find(op, placementCode(Place::Memory, pinned >> 1));
		}
	}
	if (row == nullptr) {
		for (uint32_t i = 0; i < 4; ++i) {
			if ((pinned & operands.reads & 1u << i) != 0) {
				writeBack(regs[i]);
			}
		}
		loadResult = operands.writes && (pinned & 1) != 0;
		row = stencils_.find(inst.op, placementCode(Place::Memory, 0));
		if (row == nullptr) {
			whyNot_ = std::string("no stencil for opcode ") + opName(static_cast<Op>(inst.op));
			return;
		}
	}

	const bool isCompareAndBranch = inst.op >= opIndex(Op::CJMP_EQ_i32) && inst.op <= opIndex(Op::CJMP_NGE_f64);
	const uint32_t otherwise =
	    isCompareAndBranch ? word + static_cast<uint32_t>(elseOffset(fn_->code[word + 1])) : next;
	if (otherwise >= fn_->code.size()) {
		throw RuntimeException("tbc-jit: continuation outside function");
	}
	if (inst.op >= opIndex(Op::CAST_i8_i8) && inst.op <= opIndex(Op::CAST_f64_f64) && (pinned & 1) != 0 &&
	    !loadResult && slots_[regs[0]].pinIsFloat && !(pins[1] == pins[0] && slots_[regs[1]].pinIsFloat)) {
		emit_.breakDependency(pins[0]);
	}
	if (isCompareAndBranch && targetOf(word) <= word) {
		emit_.alignLoopEnd(row->size, words_[targetOf(word)]);
	}
	copyStencil(*row, regs, pins, operands.immediate, word, otherwise);
	if (loadResult) {
		loadPin(regs[0]);
	}
	if (otherwise != next) {
		branchTo(emit_.jump(), otherwise);
	}
}

void copyStencil(const StencilRow& row, const uint16_t (&regs)[4], const MachineReg (&pins)[4],
                 [[maybe_unused]] bool cIsImmediate, uint32_t word, uint32_t otherwise) {
	const StencilTable& table = stencils_.table();
	const uint32_t start = code_.size();
	// by blocks, since hardly any stencil is longer than one
	uint8_t* to = code_.makeRoom(row.size + kStencilPadding);
	for (uint32_t i = 0; i < row.size; i += kStencilPadding) {
		std::memcpy(to + i, table.code + row.code + i, kStencilPadding);
	}
	code_.append(row.size);
	for (const StencilHole hole : std::span(table.holes + row.holes, row.holeCount)) {
		uint8_t* at = to + hole.offset();
		const auto field = static_cast<uint32_t>(hole.sym());
		const auto immediate = [&] {
			return int32_t {static_cast<int16_t>(regs[2])};
		};
		switch (hole.kind()) {
#if defined(__x86_64__)
		case HoleKind::Abs32: {
			const bool isImmediate = hole.sym() == HoleSym::C && cIsImmediate;
			const int32_t value = (isImmediate ? immediate() : int32_t {regs[field]} * 8) + hole.addend();
			std::memcpy(at, &value, sizeof(value));
			break;
		}
		case HoleKind::Rel32:
			if (hole.sym() == HoleSym::Data) {
				dataFixups_.emplace_back(start + hole.offset(), hole.addend());
			} else {
				branchTo(start + hole.offset(), hole.sym() == HoleSym::Target ? targetOf(word) : otherwise);
			}
			break;
		case HoleKind::X64RegLow:
			setRegister(at, pins[field], 0, 1, hole.addend());
			break;
		case HoleKind::X64RegIndex:
			setRegister(at, pins[field], 3, 2, hole.addend());
			break;
		case HoleKind::X64RegHigh:
			setRegister(at, pins[field], 3, 4, hole.addend());
			break;
#else
		case HoleKind::A64Branch26:
			branchTo(start + hole.offset(), hole.sym() == HoleSym::Target ? targetOf(word) : otherwise);
			break;
		case HoleKind::A64Slot:
			if (regs[field] > Registers::kMaxStencilSlot) {
				farAccesses_.emplace_back(start + hole.offset(), regs[field]);
				break;
			}
			setBits(at, uint32_t {regs[field]} << 10);
			break;
		case HoleKind::A64Imm16: {
			const int32_t value = immediate();
			if (value >= 0) {
				setBits(at, static_cast<uint32_t>(value) << 5);
			} else {
				uint32_t instruction;
				std::memcpy(&instruction, at, sizeof(instruction));
				instruction ^= 0x40000000; // movz -> movn
				instruction |= static_cast<uint32_t>(~value) << 5;
				std::memcpy(at, &instruction, sizeof(instruction));
			}
			break;
		}
		case HoleKind::A64Reg:
			setBits(at, uint32_t {pins[field]} << hole.addend());
			break;
#endif
		default:
			throw RuntimeException("tbc-jit: unknown hole");
		}
	}
}

#if defined(__x86_64__)
/// Writes the low bits of a register number to the byte at `at` and the highest one to the REX prefix.
static void setRegister(uint8_t* at, MachineReg reg, uint32_t shift, uint8_t rexBit, int32_t distanceToRex) {
	*at |= static_cast<uint8_t>((reg & 7) << shift);
	at[-distanceToRex] |= reg >= 8 ? rexBit : 0;
}
#elif defined(__aarch64__)
static void setBits(uint8_t* at, uint32_t bits) {
	uint32_t instruction;
	std::memcpy(&instruction, at, sizeof(instruction));
	instruction |= bits;
	std::memcpy(at, &instruction, sizeof(instruction));
}
#endif

const TBCProgram& program_;
const ResolvedStencils& stencils_;
CodeBuffer code_;
Emitter emit_;
std::string whyNot_;
uint32_t unwind_ = 0;
uint32_t overflow_ = 0;
std::vector<uint32_t> entries_;                    // by function
std::vector<uint8_t> leaves_;                      // by function: whether it calls nothing
std::vector<std::vector<uint32_t>> wordOffsets_;   // by function, for a profile
std::vector<std::pair<uint32_t, uint32_t>> calls_; // jump field, function
std::vector<std::pair<uint32_t, int32_t>> dataFixups_;

// the function that is stitched
const TBCFunction* fn_ = nullptr;
uint32_t functionIndex_ = 0;
std::vector<uint32_t> words_;                           // offset of the code of each word
std::vector<std::pair<uint32_t, uint32_t>> wordFixups_; // jump field, word
#if !defined(__x86_64__)
std::vector<std::pair<uint32_t, uint32_t>> farAccesses_; // load or store, slot beyond its reach
#endif
std::vector<SlotInfo> slots_;
std::array<std::vector<PinnedRange>, kPinCount> pinned_;
std::vector<Position> positions_; // by word
Position position_ {};            // of the current instruction
bool inColdCode_ = false;
bool underPressure_ = false;  // whether a slot that is used in a loop has no pin
std::vector<LoopPins> loops_; // by position
LoopPins* currentLoop_ = nullptr;
struct Crossing {
	uint32_t field, target; // jump field, word
	LoopPins* from;
};
std::vector<Crossing> crossings_;   // branches into or out of one of `loops_`
bool ordered_ = true;               // whether the positions are known
std::vector<uint16_t> overwritten_; // slots with an initial value that the function changes
uint32_t currentWord_ = 0;          // the one that is emitted; the code of those in front of it is in place
std::vector<uint8_t> isTarget_;     // by word: whether a branch leads there
uint32_t flagsEnd_ = ~0u;           // the end of the code after which the flags tell whether `flagsSlot_` is true
uint16_t flagsSlot_ = 0;
std::vector<uint32_t> loopEnd_;    // by the word a loop starts at: the word behind it, or 0
std::vector<float> weight_;        // by word
std::vector<float> internalCalls_; // by position: the weights of the calls there, then of all up to there
std::vector<float> externalCalls_;
bool hasInternalCalls_ = false;
bool hasExternalCalls_ = false;
bool hasHotExternalCalls_ = false;
bool callsAnything_ = false;
bool stackSetOnEntry_ = false;
uint32_t outgoingSlots_ = 0; // how much of its frame a callee may have written by its callers

// scratch space
std::vector<std::pair<uint32_t, uint32_t>> coldEntries_; // word, the branch that leads there
std::vector<std::pair<uint32_t, uint32_t>> backward_;    // loops: positions of the header and of the end
struct ColdRegion {
	uint32_t begin, end;
	bool calls;
};
std::vector<ColdRegion> regions_;
std::vector<uint32_t> headers_;                          // the words that loops start at
std::vector<std::pair<uint32_t, int32_t>> depthChanges_; // word, by how much
std::vector<uint16_t> candidates_;
std::vector<SlotInfo> loopSlots_; // the uses in one loop, and the pins there
std::vector<uint16_t> touched_;   // the slots that it uses
std::vector<float> best_;
std::vector<uint32_t> entered_;
std::vector<size_t> stackArguments_;
std::vector<PinnedRange> lostPins_; // of the call that is emitted
