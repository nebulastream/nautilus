// A part of A64NirLowering.cpp, which includes it in the middle of `Lowerer`: calls and inlining.
// Not a header: it is compiled as part of that one file, so that the class keeps internal linkage.

// ---- calls ------------------------------------------------------------------------------------------------

struct CallRecord {
	std::span<const uint32_t> args;
	uint32_t unwind;
	uint32_t thunk;
};

CallRecord callRecord(const uint32_t* list) const {
	const uint32_t argc = list[0];
	return {std::span<const uint32_t>(list + 1, argc), nir::callList(list).unwind(), nir::callList(list).thunk()};
}

Gp emitCurrentExceptionFrame() {
	FuncSignature sig;
	sig.set_ret(::asmjit::TypeId::kUIntPtr);
	Gp function = newIntPtr(cc);
	cc.mov(function, reinterpret_cast<uint64_t>(&currentExceptionFrame));
	InvokeNode* node = nullptr;
	cc.invoke(Out(node), function, sig);
	// (a copy of its own, for a register that survives the calls)
	Gp result = newIntPtr(cc), frame = newIntPtr(cc);
	node->set_ret(0, result);
	cc.mov(frame, result);
	return frame;
}

void emitCheckPending(uint32_t unwind) {
	if (unwind == nir::NO_UNWIND) {
		return;
	}
	const Label target = unwindLabel(unwind);
	const Gp frame = F().exceptionFrame.is_valid() ? F().exceptionFrame : emitCurrentExceptionFrame();
	Gp pending = newIntPtr(cc);
	cc.ldr(pending, a64::ptr(frame, static_cast<int32_t>(offsetof(ExceptionFrame, pending))));
	cc.cbnz(pending, target);
}

/// The arguments of a call, the integers extended by the extension kinds of the signature when the callee is
/// native. A constant stays an immediate, which takes no virtual register. They are valid until the next call is
/// lowered.
const std::vector<Operand>& callArguments(const nir::SignatureRecord& sig, std::span<const uint32_t> args,
                                          bool native) {
	callArgs_.clear();
	for (size_t i = 0; i < args.size(); ++i) {
		const auto word = m_.paramType(sig, static_cast<uint32_t>(i));
		if (nir::isFloat(nir::typeOf(word))) {
			callArgs_.emplace_back(vec(args[i]));
		} else if (const auto c = constOf(args[i])) {
			callArgs_.emplace_back(Imm(abiBits(*c, word)));
		} else {
			callArgs_.emplace_back(native ? extendedForAbi(args[i], word) : gp(args[i]));
		}
	}
	return callArgs_;
}

/// The argument registers of an intrinsic call (a handler reads registers): constants are materialised, except for
/// those in `immediates`.
std::vector<AsmReg> argumentRegisters(const nir::SignatureRecord& sig, std::span<const uint32_t> args,
                                      std::span<const std::optional<int64_t>> immediates) {
	std::vector<AsmReg> regs;
	regs.reserve(args.size());
	for (size_t i = 0; i < args.size(); ++i) {
		const auto word = m_.paramType(sig, static_cast<uint32_t>(i));
		if (i < immediates.size() && immediates[i].has_value()) {
			regs.emplace_back(Gp());
		} else if (nir::isFloat(nir::typeOf(word))) {
			regs.emplace_back(vec(args[i]));
		} else {
			regs.emplace_back(extendedForAbi(args[i], word));
		}
	}
	return regs;
}

void setInvokeArguments(InvokeNode* node, size_t first, const std::vector<Operand>& args) {
	for (size_t i = 0; i < args.size(); ++i) {
		node->_set_arg(first + i, 0, args[i]);
	}
}

void bindCallResult(InvokeNode* node, uint32_t id, TypeId type) {
	if (type == TypeId::Void) {
		return;
	}
	if (isFp(type)) {
		Vec r = defVec(id, type);
		node->set_ret(0, r);
	} else {
		Gp r = defGp(id);
		node->set_ret(0, r);
		if (type == TypeId::Bool) {
			// the callee guarantees the low byte only
			cc.uxtb(r.w(), r.w());
		}
	}
}

/// Whether a plugin registered a handler for the native function of callee `index`; the answer is kept, so that a
/// function called often is looked up once.
bool hasHandler(uint32_t index, void* target) {
	if (index < handled_.size() && handled_[index] >= 0) {
		return handled_[index] != 0;
	}
	return lookUpHandler(index, target);
}
[[gnu::noinline]] bool lookUpHandler(uint32_t index, void* target) {
	if (handled_.empty()) {
		handled_.assign(m_.callees.size(), -1);
	}
	auto& known = handled_[index];
	if (known < 0) {
		known = intrinsics_.getIntrinsic(target) != nullptr;
	}
	return known != 0;
}
/// Lets the handler of `target` expand the call; false if it declines, and the call is a native one.
bool tryHandler(void* target, const nir::SignatureRecord& sig, const CallRecord& record, uint32_t id) {
	const auto* handler = intrinsics_.getIntrinsic(target);
	std::vector<std::optional<int64_t>> immediates;
	if (const auto operands = intrinsics_.immediateOperands(target)) {
		for (size_t i = 0; i < record.args.size(); ++i) {
			immediates.push_back((operands >> i & 1) != 0 ? constOf(record.args[i]) : std::nullopt);
		}
	}
	const auto regs = argumentRegisters(sig, record.args, immediates);
	IntrinsicCallContext ctx {cc, regs, std::nullopt, immediates, F().useCount[id] != 0};
	if (!(*handler)(ctx)) {
		return false;
	}
	if (ctx.result.has_value()) {
		bindResult(id, *ctx.result);
	}
	return true;
}

void lowerCall(uint32_t id, const nir::Inst& inst) {
	const auto& callee = m_.callees.at(inst.a);
	const auto& sig = m_.signatures[callee.signature];
	const auto record = callRecord(m_.extra.data() + inst.c);
	const auto type = nir::typeOf(sig.result);
	switch (static_cast<CalleeKind>(callee.kind)) {
	case CalleeKind::Internal: {
		if (tryInline(callee.target, id, inst, record)) {
			return;
		}
		const auto& args = callArguments(sig, record.args, false);
		// blr takes a register: the label's address is built with adr
		Gp target = newIntPtr(cc);
		cc.adr(target, nodes_.at(callee.target)->label());
		InvokeNode* node = nullptr;
		cc.invoke(Out(node), target, signatureOf(sig));
		setInvokeArguments(node, 0, args);
		bindCallResult(node, id, type);
		emitCheckPending(record.unwind);
		return;
	}
	case CalleeKind::External: {
		void* target = nirbackend::resolvePointer(m_, callee.target, host_);
		// a traced call names its callee by address; the plugin that registered a handler for it does too
		if (hasHandler(inst.a, target) && tryHandler(target, sig, record, id)) {
			return;
		}
		void* thunk = nullptr;
		if (record.unwind != nir::NO_UNWIND) {
			if (record.thunk == nir::NONE) {
				throw RuntimeException("asmjit: a call that may throw names no capture thunk");
			}
			thunk = nirbackend::resolvePointer(m_, record.thunk, host_);
		}
		return emitNativeCall(sig, target, thunk, record, id, type);
	}
	case CalleeKind::Intrinsic: {
		const auto* info = nir::intrinsicOf(m_, callee);
		if (info == nullptr) {
			throw RuntimeException("asmjit: an intrinsic callee that is not registered");
		}
		if (hasHandler(inst.a, info->fallback) && tryHandler(info->fallback, sig, record, id)) {
			return;
		}
		void* thunk = record.unwind != nir::NO_UNWIND ? info->captureThunk : nullptr;
		if (record.unwind != nir::NO_UNWIND && thunk == nullptr) {
			throw RuntimeException("asmjit: an intrinsic that may throw has no capture thunk");
		}
		return emitNativeCall(sig, info->fallback, thunk, record, id, type);
	}
	case CalleeKind::Imported:
		return emitImportedCall(callee, sig, record, id, type);
	}
}

/// A call of an exported function of another module (13 §5.7): the entry point of the exporter's current code is
/// read from the import slot with an acquire load and called with the C convention of the signature. One that may
/// throw goes through the import's capture thunk, as an indirect call does, since the exporter may be code that
/// throws natively.
void emitImportedCall(const nir::CalleeRecord& callee, const nir::SignatureRecord& sig, const CallRecord& record,
                      uint32_t id, TypeId type) {
	if (host_.imports == nullptr) {
		throw RuntimeException("asmjit: the module calls an imported function but was not linked");
	}
	Gp slot = newIntPtr(cc);
	cc.mov(slot, reinterpret_cast<uint64_t>(host_.imports->address(callee.target)));
	Gp entry = newIntPtr(cc);
	cc.ldar(entry, a64::ptr(slot));
	const auto& args = callArguments(sig, record.args, true);
	InvokeNode* node = nullptr;
	void* thunk = record.unwind != nir::NO_UNWIND ? host_.imports->captureThunk(callee.target) : nullptr;
	if (thunk != nullptr) {
		Gp thunkReg = newIntPtr(cc);
		cc.mov(thunkReg, reinterpret_cast<uint64_t>(thunk));
		cc.invoke(Out(node), thunkReg, signatureOf(sig, true));
		node->set_arg(0, entry);
		setInvokeArguments(node, 1, args);
	} else {
		cc.invoke(Out(node), entry, signatureOf(sig));
		setInvokeArguments(node, 0, args);
	}
	bindCallResult(node, id, type);
	emitCheckPending(record.unwind);
}

void emitNativeCall(const nir::SignatureRecord& sig, void* target, void* thunk, const CallRecord& record, uint32_t id,
                    TypeId type) {
	const auto& args = callArguments(sig, record.args, true);
	InvokeNode* node = nullptr;
	if (thunk != nullptr) {
		Gp thunkReg = newIntPtr(cc);
		cc.mov(thunkReg, reinterpret_cast<uint64_t>(thunk));
		cc.invoke(Out(node), thunkReg, signatureOf(sig, true));
		node->set_arg(0, Imm(reinterpret_cast<uint64_t>(target)));
		setInvokeArguments(node, 1, args);
	} else {
		Gp targetReg = newIntPtr(cc);
		cc.mov(targetReg, reinterpret_cast<uint64_t>(target));
		cc.invoke(Out(node), targetReg, signatureOf(sig));
		setInvokeArguments(node, 0, args);
	}
	bindCallResult(node, id, type);
	emitCheckPending(record.unwind);
}

void lowerCallIndirect(uint32_t id, const nir::Inst& inst) {
	const auto& sig = m_.signatures[inst.b];
	const auto record = callRecord(m_.extra.data() + inst.c);
	const auto type = nir::typeOf(sig.result);
	Gp target = gp(inst.a);
	const auto& args = callArguments(sig, record.args, true);
	InvokeNode* node = nullptr;
	if (record.unwind != nir::NO_UNWIND) {
		if (record.thunk == nir::NONE) {
			throw RuntimeException("asmjit: an indirect call that may throw names no capture thunk");
		}
		Gp thunkReg = newIntPtr(cc);
		cc.mov(thunkReg, reinterpret_cast<uint64_t>(nirbackend::resolvePointer(m_, record.thunk, host_)));
		cc.invoke(Out(node), thunkReg, signatureOf(sig, true));
		node->set_arg(0, target);
		setInvokeArguments(node, 1, args);
	} else {
		cc.invoke(Out(node), target, signatureOf(sig));
		setInvokeArguments(node, 0, args);
	}
	bindCallResult(node, id, type);
	emitCheckPending(record.unwind);
}

void lowerFuncAddr(uint32_t id, const nir::Inst& inst) {
	const auto& callee = m_.callees.at(inst.a);
	switch (static_cast<CalleeKind>(callee.kind)) {
	case CalleeKind::Internal: {
		Gp d = defGp(id);
		cc.adr(d, nodes_.at(callee.target)->label());
		return;
	}
	case CalleeKind::External:
		return deferConstant(id, reinterpret_cast<uint64_t>(nirbackend::resolvePointer(m_, callee.target, host_)));
	case CalleeKind::Imported:
		// the stub that calls through the import slot (13 §5.7) is not built by any backend yet; nothing in the C++
		// front end takes the address of an imported function
		throw NotImplementedException("asmjit: the address of an imported function (funcaddr) is not supported");
	case CalleeKind::Intrinsic:
		throw RuntimeException("asmjit: an intrinsic has no address");
	}
}

// ---- inlining (see X64NirLowering.cpp) --------------------------------------------------------------------

bool isInlinable(uint32_t callee) {
	if (callee == F().index || F().inlined) {
		return false;
	}
	auto& cached = inlinable_[callee];
	if (cached >= 0) {
		return cached != 0;
	}
	cached = 0;
	const auto& record = m_.functions[callee];
	if (record.blockCount != 1 || record.allocaCount != 0) {
		return false;
	}
	const auto insts = m_.functionInsts(callee);
	const auto& block = m_.functionBlocks(callee)[0];
	if (insts.size() <= block.argCount || insts.size() - block.argCount > inliningMaxOperations_ ||
	    static_cast<N>(insts.back().op) != N::Ret) {
		return false;
	}
	for (size_t i = block.argCount; i + 1 < insts.size(); ++i) {
		const auto& inst = insts[i];
		switch (static_cast<N>(inst.op)) {
		case N::Div:
		case N::Rem:
			if (nir::isChecked(inst.flags)) {
				return false;
			}
			break;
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
			break;
		default:
			return false;
		}
	}
	cached = 1;
	return true;
}

bool tryInline(uint32_t calleeIndex, uint32_t id, const nir::Inst& inst, const CallRecord& record) {
	if (!inlining_ || record.unwind != nir::NO_UNWIND || !isInlinable(calleeIndex)) {
		return false;
	}
	const auto& block = m_.functionBlocks(calleeIndex)[0];
	if (block.argCount != record.args.size()) {
		return false;
	}
	Fn callee;
	Fn* caller = f_;
	prepare(callee, calleeIndex);
	callee.inlined = true;
	callee.nextBlock = nir::NONE;
	for (uint32_t k = 0; k < block.argCount; ++k) {
		const auto pid = block.first + k;
		const Ref arg = record.args[k];
		if (const auto c = constOf(arg); c.has_value() && !isFp(typeOfRef(arg))) {
			callee.deferred[pid] |= kConstValue;
			callee.constBits[pid] = *c;
		} else if (isFp(typeOfRef(arg))) {
			callee.regs[pid] = vec(arg);
		} else {
			callee.regs[pid] = gp(arg);
		}
	}
	f_ = &callee;
	analyzeAddresses();
	markFusedCompares();
	for (uint32_t k = block.argCount; k + 1 < block.count; ++k) {
		lowerInstruction(block.first + k);
	}
	lowerRet(callee.insts.back());
	auto result = std::move(callee.inlineResult);
	f_ = caller;
	if (result.has_value() && static_cast<TypeId>(inst.type) != TypeId::Void) {
		bindResult(id, *result);
	}
	++inlinedCalls_;
	return true;
}
