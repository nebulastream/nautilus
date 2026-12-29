// A part of TBCNirLowering.cpp, which includes it in the middle of `Lowering`: calls.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- calls ------------------------------------------------------------------------------------------------

uint16_t addCallSite(CallSite&& site) {
	if (program_.callsites.size() >= kNoReg) {
		throw RuntimeException("tbc: too many call sites in program");
	}
	classifyCallSite(site);
	program_.callsites.emplace_back(std::move(site));
	return static_cast<uint16_t>(program_.callsites.size() - 1);
}

/// A call of `site.target`: for the interpreter in the form of its argument count, if it has one.
void emitExternalCall(uint16_t dst, CallSite&& site) {
	const auto index = addCallSite(std::move(site));
	const auto& added = program_.callsites.back();
	Op op = Op::CALL_EXT;
	if (!program_.forJit && added.native == NativeCall::Integers) {
		op = family(Op::CALLN_0, static_cast<int>(added.argRegs.size()));
	}
	emit(op, dst, index);
}

/// A call of a native helper that cannot throw.
void emitHelperCall(void* target, ArgumentList<Type> argTypes, ArgumentList<uint16_t> argRegs, Type returnType,
                    uint16_t dst) {
	CallSite site;
	site.target = target;
	site.returnType = returnType;
	site.argTypes = std::move(argTypes);
	site.argRegs = std::move(argRegs);
	emitExternalCall(dst, std::move(site));
}

struct CallArgs {
	ArgumentList<uint16_t> regs;
	uint32_t unwind;
	uint32_t thunk;
};

CallArgs callArguments(const uint32_t* list) {
	CallArgs a;
	const uint32_t argc = list[0];
	for (uint32_t i = 0; i < argc; ++i) {
		a.regs.push_back(reg(list[1 + i]));
	}
	a.unwind = nir::callList(list).unwind();
	a.thunk = nir::callList(list).thunk();
	return a;
}

CallSite siteFor(uint32_t signature, ArgumentList<uint16_t> argRegs) {
	const auto& sig = m_.signatures[signature];
	CallSite site;
	site.returnType = tbcTypeOfWord(sig.result);
	for (uint32_t p = 0; p < sig.paramCount; ++p) {
		site.argTypes.push_back(tbcTypeOfWord(m_.paramType(sig, p)));
	}
	site.argRegs = std::move(argRegs);
	return site;
}

/// After a call that may throw: continue at the pad, or leave the function, if an exception is pending.
void emitCheckPending(uint32_t unwind) {
	if (unwind != nir::NO_UNWIND) {
		emitBranch(Op::CHECK_PENDING, 0, unwindLabel(unwind));
	}
}

uint16_t resultRegister(uint32_t id, const nir::Inst& inst) {
	return static_cast<TypeId>(inst.type) == TypeId::Void ? kNoReg : defineResult(id);
}

/// Whether a function has the size of one that is inlined.
bool isSmall(uint32_t function) const {
	constexpr size_t kMaxOperations = 24;
	const auto& record = m_.functions[function];
	if (record.blockCount != 1 || record.allocaCount != 0) {
		return false;
	}
	const size_t size = m_.functionInsts(function).size(), argCount = m_.functionBlocks(function)[0].argCount;
	return size > argCount && size - argCount <= kMaxOperations;
}

/// Whether a callee is one small block of plain value operations: less work than a call of it. It is still
/// compiled, for other callers and as an export.
bool isInlinable(uint32_t callee) const {
	if (inlining_ || callee == f_ || !isSmall(callee)) {
		return false;
	}
	const auto insts = m_.functionInsts(callee);
	const uint32_t argCount = m_.functionBlocks(callee)[0].argCount;
	if (static_cast<N>(insts.back().op) != N::Ret) {
		return false;
	}
	return std::ranges::all_of(insts.subspan(argCount, insts.size() - argCount - 1), [](const nir::Inst& inst) {
		switch (static_cast<N>(inst.op)) {
		case N::Div:
		case N::Rem:
			return !nir::isChecked(inst.flags); // a checked one has an unwind target of its own
		case N::Add:
		case N::Sub:
		case N::Mul:
		case N::FNeg:
		case N::And:
		case N::Or:
		case N::Not:
		case N::BAnd:
		case N::BOr:
		case N::BXor:
		case N::BNot:
		case N::Shl:
		case N::Shr:
		case N::Cmp:
		case N::Select:
		case N::Cast:
		case N::Load:
		case N::Store:
		case N::DataAddr:
		case N::PtrConst:
			return true;
		default:
			return false;
		}
	});
}

/// Lowers the body of a callee in place of its call. Its parameters are the registers of the arguments, which
/// nothing in one block writes.
void lowerInlined(uint32_t id, const nir::Inst& call, uint32_t callee, const ArgumentList<uint16_t>& args) {
	const auto caller = std::tuple(insts_, blocks_);
	auto uses = std::exchange(uses_, nir::UseTable(m_, callee));
	auto values = std::exchange(values_, {});
	auto ranges = std::exchange(ranges_, {});
	auto splits = std::exchange(splits_, {});
	const bool foldsAcross = foldsAcross_;
	auto padEntries = std::exchange(lastPadEntry_, {});
	auto roles = std::exchange(ifRole_, {IfRole::None});
	insts_ = m_.functionInsts(callee);
	blocks_ = m_.functionBlocks(callee);
	inlining_ = true;
	inlinedArguments_ = {m_.extra.data() + call.c + 1, m_.extra[call.c]};
	analyzeValues();

	const auto& block = blocks_[0];
	for (uint32_t k = 0; k < block.argCount; ++k) {
		values_[block.first + k].reg = args[k];
	}
	const uint32_t ret = block.first + block.count - 1;
	const nir::Ref result = insts_[ret].a == nir::NONE ? nir::NONE : aliased(insts_[ret].a);
	size_t start = SIZE_MAX; // of the instruction that computes the result, if nothing follows it
	for (uint32_t k = block.first + block.argCount; k < ret; ++k) {
		if (!values_[k].folded) {
			start = out_.code.size();
			lowerInstruction(k);
			// (`addsToPrevious` writes it with the instruction in front)
			start = k != result                                                          ? SIZE_MAX
			        : start == out_.code.size() && start > 0 && addsImmediate(start - 1) ? start - 1
			                                                                             : start;
			releaseAfter(k);
		}
	}
	const uint16_t resultReg = result == nir::NONE ? kNoReg : reg(result);
	releaseOperands(ret);

	inlining_ = false;
	std::tie(insts_, blocks_) = caller;
	uses_ = std::move(uses);
	values_ = std::move(values);
	ranges_ = std::move(ranges);
	splits_ = std::move(splits);
	foldsAcross_ = foldsAcross;
	lastPadEntry_ = std::move(padEntries);
	ifRole_ = std::move(roles);
	if (resultReg == kNoReg || static_cast<TypeId>(call.type) == TypeId::Void) {
		return;
	}
	const auto dst = defineResult(id);
	if (start < out_.code.size() && start + opWords(out_.code[start].op) == out_.code.size() &&
	    out_.code[start].a == resultReg) {
		out_.code[start].a = dst;
	} else if (dst != resultReg) {
		emitMove(dst, resultReg);
	}
}

void lowerCall(uint32_t id, const nir::Inst& inst) {
	const auto& callee = m_.callees.at(inst.a);
	auto args = callArguments(m_.extra.data() + inst.c);
	if (static_cast<CalleeKind>(callee.kind) == CalleeKind::Internal && args.unwind == nir::NO_UNWIND &&
	    isInlinable(callee.target)) {
		return lowerInlined(id, inst, callee.target, args.regs);
	}
	auto site = siteFor(callee.signature, std::move(args.regs));
	const auto dst = resultRegister(id, inst);

	switch (static_cast<CalleeKind>(callee.kind)) {
	case CalleeKind::Internal: {
		site.internalFnIdx = callee.target;
		emit(Op::CALL, dst, static_cast<uint16_t>(callee.target), addCallSite(std::move(site)));
		emitCheckPending(args.unwind);
		return;
	}
	case CalleeKind::External:
		return emitNativeCall(std::move(site), nirbackend::resolvePointer(m_, callee.target, host_), args, dst);
	case CalleeKind::Intrinsic: {
		const auto* info = nir::intrinsicOf(m_, callee);
		if (info == nullptr) {
			throw RuntimeException("tbc: an intrinsic callee that is not registered");
		}
		// no backend lowering yet: call the fallback, through the intrinsic's capture thunk if it may throw
		if (args.unwind != nir::NO_UNWIND) {
			args.thunk = nir::NONE;
		}
		return emitNativeCall(std::move(site), info->fallback, args, dst, info->captureThunk);
	}
	case CalleeKind::Imported:
		return lowerImportedCall(std::move(site), callee, args, dst);
	}
}

/// A call of an exported function of another module (13 §5.7): load the entry point from the import slot and call
/// it with the C convention of the signature. The slot is read with a plain load, which the target orders: the call
/// depends on the loaded address.
void lowerImportedCall(CallSite&& site, const nir::CalleeRecord& callee, const CallArgs& args, uint16_t dst) {
	if (host_.imports == nullptr) {
		throw RuntimeException("tbc: the module calls an imported function but was not linked");
	}
	const auto slot = callee.target;
	const auto target = newRegister();
	emit(memoryOp(Op::LOAD_i8, TypeId::Ptr), target,
	     constSlot(reinterpret_cast<uint64_t>(host_.imports->address(slot))));
	void* thunk = args.unwind == nir::NO_UNWIND ? nullptr : host_.imports->captureThunk(slot);
	if (thunk == nullptr) {
		emit(Op::CALL_IND, dst, target, addCallSite(std::move(site)));
	} else {
		// the exporter may be code that throws natively (a tier that unwinds): the thunk is a C++ frame that
		// catches it, as for an external call, so that it does not cross the interpreter
		site.argTypes.push_front(Type::ptr);
		site.argRegs.push_front(target);
		site.target = thunk;
		emitExternalCall(dst, std::move(site));
	}
	emitCheckPending(args.unwind);
}

void emitNativeCall(CallSite&& site, void* target, const CallArgs& args, uint16_t dst, void* intrinsicThunk = nullptr) {
	if (args.unwind == nir::NO_UNWIND) {
		site.target = target;
		emitExternalCall(dst, std::move(site));
		return;
	}
	// a call that may throw goes through the capture thunk, a real C++ frame, so that the exception is caught
	// before it crosses the dyncall trampoline; the target becomes the thunk's first argument
	void* thunk = intrinsicThunk;
	if (thunk == nullptr) {
		if (args.thunk == nir::NONE) {
			throw RuntimeException("tbc: a call that may throw names no capture thunk");
		}
		thunk = nirbackend::resolvePointer(m_, args.thunk, host_);
	}
	site.argTypes.push_front(Type::ptr);
	site.argRegs.push_front(constSlot(reinterpret_cast<uint64_t>(target)));
	site.target = thunk;
	emitExternalCall(dst, std::move(site));
	emitCheckPending(args.unwind);
}

void lowerCallIndirect(uint32_t id, const nir::Inst& inst) {
	const uint32_t* list = m_.extra.data() + inst.c;
	auto args = callArguments(list);
	auto site = siteFor(inst.b, std::move(args.regs));
	const auto target = reg(inst.a);
	const auto dst = resultRegister(id, inst);
	if (args.unwind == nir::NO_UNWIND) {
		emit(Op::CALL_IND, dst, target, addCallSite(std::move(site)));
		return;
	}
	if (args.thunk == nir::NONE) {
		throw RuntimeException("tbc: an indirect call that may throw names no capture thunk");
	}
	site.argTypes.push_front(Type::ptr);
	site.argRegs.push_front(target);
	site.target = nirbackend::resolvePointer(m_, args.thunk, host_);
	emitExternalCall(dst, std::move(site));
	emitCheckPending(args.unwind);
}

void lowerFuncAddr(uint32_t id, const nir::Inst& inst) {
	const auto& callee = m_.callees.at(inst.a);
	uint64_t address = 0;
	switch (static_cast<CalleeKind>(callee.kind)) {
	case CalleeKind::Internal:
		// internal functions have no machine code; the native closure built for them is a real C function
		address = reinterpret_cast<uint64_t>(closureEntry(program_, callee.target));
		break;
	case CalleeKind::External:
		address = reinterpret_cast<uint64_t>(nirbackend::resolvePointer(m_, callee.target, host_));
		break;
	case CalleeKind::Imported:
		// the stub that calls through the import slot (13 §5.7) is not built by any backend yet; nothing in the C++
		// front end takes the address of an imported function
		throw NotImplementedException("tbc: the address of an imported function (funcaddr) is not supported");
	case CalleeKind::Intrinsic:
		throw RuntimeException("tbc: an intrinsic has no address");
	}
	values_[id].reg = constSlot(address);
}
