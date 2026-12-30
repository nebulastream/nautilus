#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: recording an operation. What a build that cannot trace C++ functions leaves out is in
// NirTracerSession.cpp, NirTracerBranches.cpp and NirTracerScopes.cpp.

namespace nautilus::tracing::nirtrace {

NirTracer::NirTracer() = default;
NirTracer::~NirTracer() = default;

// ---- passes, phases and statistics -------------------------------------------------------------------------------

void NirTracer::accountPhase(std::chrono::steady_clock::time_point now) {
	if (!rerunPass_) {
		return;
	}
	const double ms = std::chrono::duration<double, std::milli>(now - phaseStart_).count();
	auto& stats = session_->stats_;
	switch (phase_) {
	case Phase::Follow:
		stats.rerunFollowMs += ms;
		break;
	case Phase::Record:
		stats.rerunRecordMs += ms;
		break;
	case Phase::Paused:
		stats.rerunPausedMs += ms;
		break;
	case Phase::None:
		break;
	}
}

void NirTracer::enterPhase(Phase phase) {
	if (phase_ == Phase::None || phase_ == phase) {
		return;
	}
	const auto now = std::chrono::steady_clock::now();
	accountPhase(now);
	phase_ = phase;
	phaseStart_ = now;
}

void NirTracer::pauseAndUnwind() {
	pause();
	if (unwindEnabled_ && std::uncaught_exceptions() == 0) {
		// R4: the rest of the pass records nothing, so leave the body instead of running it out
		unwindThrown_ = true;
		++session_->stats_.unwoundPasses;
		throw PausedPass {};
	}
}

PausedPass NirTracer::finishPass() {
	pause();
	// unlike the unwinding of a merged pass this does not depend on an option: the code after an exit must not run
	unwindThrown_ = true;
	return {};
}

Snapshot NirTracer::recordSnapshot(bool force) {
	if (!TRACES_CPP || (optimistic_ && !force)) {
		return {};
	}
	++session_->stats_.snapshots;
	return {state->tagRecorder->createTag(), hashStaticVector(staticVars) ^ aliveVars.hash()};
}

void NirTracer::checkOperands(uint32_t operation, uint32_t operands) {
	const auto& recorded = state->trace.meta[operation];
	if (recorded.operands == operands || recorded.operands == 0 || operands == 0 || !session_->checkOperands_) {
		return;
	}
	fail(makeDiagnostic(
	    "NAUT-T006", "operands differ per path",
	    "two paths reach the same operation with different operands, and the trace has room for those of "
	    "one of them only",
	    "use select(c, x, y) or copy into a val (`val<T> v = c ? x : y`) instead of using `c ? x : y` or "
	    "a reference to it as an operand; do not let a traced branch change plain C++ state"));
}

// ---- recording ---------------------------------------------------------------------------------------------------

nir::Ref NirTracer::emitConversion(const TypedValueRef& source, Type target) {
	auto from = typeInfo(source.type);
	auto to = typeInfo(target);
	const nir::Ref value = source.ref;
	enum : uint8_t { Sext, Zext, Trunc, SiToFp, UiToFp, FpToSi, FpToUi, FpExt, FpTrunc, Bitcast, PtrToInt, IntToPtr };
	auto isInt = [](TypeId t) {
		return nir::isInteger(t);
	};
	auto width = [](TypeId t) {
		return nir::sizeOf(t);
	};
	auto& module = state->trace.module();
	if (from.id == to.id) {
		// the same representation (int32 <-> uint32, ptr <-> ptr): a new variable with the same value
		return emit(NOp::Var, to.id, 0, value);
	}
	if (from.id == TypeId::Bool && isInt(to.id)) {
		return emitCast(value, Zext, to.id);
	}
	if ((isInt(from.id) || from.isFloat) && to.id == TypeId::Bool) {
		// C++ converts to bool by comparing with zero (a NaN is true); truncation to bool is not a NIR cast
		auto zero = module.consts.intern(from.id, nir::Provenance::Literal, 0);
		return emit(NOp::Cmp, TypeId::Bool, 1 /* ne */, value, zero);
	}
	if (from.id == TypeId::Bool && to.isFloat) {
		return emitCast(emitCast(value, Zext, TypeId::I32), UiToFp, to.id);
	}
	if (isInt(from.id) && isInt(to.id)) {
		if (width(to.id) > width(from.id)) {
			return emitCast(value, from.isSigned ? Sext : Zext, to.id);
		}
		return emitCast(value, Trunc, to.id);
	}
	if (isInt(from.id) && to.isFloat) {
		return emitCast(value, from.isSigned ? SiToFp : UiToFp, to.id);
	}
	if (from.isFloat && isInt(to.id)) {
		return emitCast(value, to.isSigned ? FpToSi : FpToUi, to.id);
	}
	if (from.id == TypeId::F32 && to.id == TypeId::F64) {
		return emitCast(value, FpExt, to.id);
	}
	if (from.id == TypeId::F64 && to.id == TypeId::F32) {
		return emitCast(value, FpTrunc, to.id);
	}
	if (from.id == TypeId::Ptr && isInt(to.id)) {
		auto asInt = emitCast(value, PtrToInt, TypeId::I64);
		return to.id == TypeId::I64 ? asInt : emitCast(asInt, Trunc, to.id);
	}
	if (from.id == TypeId::Ptr && to.isFloat) {
		return emitCast(emitCast(value, PtrToInt, TypeId::I64), UiToFp, to.id);
	}
	if (isInt(from.id) && to.id == TypeId::Ptr) {
		auto wide = from.id == TypeId::I64 ? value : emitCast(value, from.isSigned ? Sext : Zext, TypeId::I64);
		return emitCast(wide, IntToPtr, TypeId::Ptr);
	}
	throw RuntimeException(
	    fmt::format("NIR trace: no NIR cast from {} to {}", toString(source.type), toString(target)));
}

namespace {
nir::Inst instruction(NOp op, TypeId type, uint32_t a, uint32_t b = 0, uint32_t c = 0) {
	return {static_cast<uint16_t>(op), static_cast<uint8_t>(type), 0, a, b, c};
}
} // namespace

TypedValueRef& NirTracer::record(const Snapshot& tag, const nir::Inst& inst, Type type, uint32_t operands) {
	const auto id = state->trace.recordOperation(inst, tag, type, operands);
	noteSource(id);
	result_ = TypedValueRef(type == Type::v ? 0 : id, type);
	return result_;
}

// ---- the traced operations ---------------------------------------------------------------------------------------

TypedValueRef& NirTracer::registerFunctionArgument(Type type, size_t index) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (parent_ != nullptr) {
		throw RuntimeException("Invalid region()" + describeCurrentFunction() +
		                       ": a region body has no arguments of its own.");
	}
	auto& trace = state->trace;
	if (trace.parameters.size() <= index) {
		trace.parameters.resize(index + 1, 0);
	}
	if (trace.parameters[index] == 0) {
		nir::Inst inst {};
		inst.op = static_cast<uint16_t>(NOp::BlockArg);
		inst.type = static_cast<uint8_t>(typeInfo(type).id);
		inst.a = static_cast<uint32_t>(index);
		const auto id = trace.addParameter(inst, type);
		trace.parameters[index] = id;
	}
	result_ = TypedValueRef(trace.parameters[index], type);
	return result_;
}

TypedValueRef& NirTracer::traceConstant(Type type, const ConstantLiteral& value) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (isFollowing()) {
		return follow();
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	auto& module = trace.module();
	const auto existing = operationWith(tag);
	const auto first = trace.nextId();
	const auto info = typeInfo(type);

	nir::Ref created;
	if (info.id == TypeId::Ptr) {
		// a traced pointer is never a constant: it is a ptr.const of a pointers entry (01 §6)
		auto address = std::get<void*>(value);
		if (address == nullptr) {
			created = emit(NOp::PtrConst, TypeId::Ptr, 0, nir::NONE);
		} else {
			const auto entry = pointerEntry(nir::PointerKind::TracedAddress, address,
			                                static_cast<uint8_t>(nir::Provenance::RawProcessValue));
			created = emit(NOp::PtrConst, TypeId::Ptr, 0, entry);
		}
		if (existing != nir::NONE) {
			// the same call site reached on another path: a write onto the variable the first visit made (#95)
			const auto original = TypedValueRef(trace.meta[existing].result, type);
			emit(NOp::Assign, TypeId::Void, 0, original.ref, created);
			return finish(first, tag, original);
		}
		return finish(first, tag, created, type);
	}
	const auto constant = module.consts.intern(info.id, nir::Provenance::Literal, literalBits(value));
	if (existing != nir::NONE) {
		const auto original = TypedValueRef(trace.meta[existing].result, type);
		emit(NOp::Assign, TypeId::Void, 0, original.ref, constant);
		return finish(first, tag, original);
	}
	return record(tag, instruction(NOp::Var, info.id, constant), type);
}

TypedValueRef NirTracer::constantOperand(Type type, uint64_t bits) {
	if (paused_ || isFollowing()) {
		return {nir::CONST_BIT, type}; // some constant: the operation is recorded already
	}
	return {state->trace.module().consts.intern(typeInfo(type).id, nir::Provenance::Literal, bits), type};
}

TypedValueRef& NirTracer::traceAlloca(size_t size, size_t align) {
	return traceOperation([] { return 0u; },
	                      [&, size, align](Snapshot& tag) -> TypedValueRef& {
		                      auto& trace = state->trace;
		                      const auto first = trace.nextId();
		                      const auto index = static_cast<uint32_t>(trace.allocas.size());
		                      trace.allocas.push_back({static_cast<uint32_t>(size), static_cast<uint32_t>(align)});
		                      const auto id = emit(NOp::Alloca, TypeId::Ptr, 0, index);
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

TypedValueRef& NirTracer::traceCopy(TypedValueRef ref) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const bool explicitCopy = std::exchange(nextCopyExplicit_, false);
	if (isFollowing()) {
		return follow([&] { return operandsOf(ASSIGN, ref); });
	}
	++(explicitCopy ? session_->stats_.copiesExplicit : session_->stats_.copiesConstruct);
	if (TRACES_CPP && session_->recordCopySites_) [[unlikely]] {
		session_->copyTags_.push_back(state->tagRecorder->createTag());
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	if (const auto existing = operationWith(tag); existing != nir::NONE) {
		const auto first = trace.nextId();
		// This copy's call site was already reached by a different path (the other arm of a native `c ? a : b`): the
		// source differs per path, so this is no control-flow merge. It writes the new source onto the variable of the
		// first visit (#95), and the value of the copy stays that variable.
		const auto original = TypedValueRef(trace.meta[existing].result, ref.type);
		emit(NOp::Assign, TypeId::Void, 0, original.ref, ref.ref);
		trace.meta[first].operands = operandsOf(ASSIGN, ref);
		return finish(first, tag, original);
	}
	return record(tag, instruction(NOp::Var, typeInfo(ref.type).id, ref.ref), ref.type, operandsOf(ASSIGN, ref));
}

namespace {

/// How a binary operation of the tracing interface is written in NIR.
struct BinaryOperation {
	enum Kind : uint8_t {
		Special, ///< see `specialBinaryInst`
		Result,  ///< one instruction of the result type
		Fixed,   ///< one instruction of the type `type`
	};
	NOp op = NOp::Add;
	Kind kind = Special;
	TypeId type = TypeId::Void;
	uint8_t flags = 0;
};

constexpr auto binaryOperations = [] {
	std::array<BinaryOperation, static_cast<size_t>(FUNC_ADDR) + 1> table {};
	table[ADD] = {NOp::Add, BinaryOperation::Result};
	table[SUB] = {NOp::Sub, BinaryOperation::Result};
	table[MUL] = {NOp::Mul, BinaryOperation::Result};
	table[LSH] = {NOp::Shl, BinaryOperation::Result};
	table[RSH] = {NOp::Shr, BinaryOperation::Special};
	table[DIV] = {NOp::Div, BinaryOperation::Special};
	table[MOD] = {NOp::Rem, BinaryOperation::Special};
	table[BAND] = {NOp::BAnd, BinaryOperation::Special};
	table[BOR] = {NOp::BOr, BinaryOperation::Special};
	table[BXOR] = {NOp::BXor, BinaryOperation::Special};
	// the flags of a comparison are its predicate
	table[EQ] = {NOp::Cmp, BinaryOperation::Fixed, TypeId::Bool, 0};
	table[NEQ] = {NOp::Cmp, BinaryOperation::Fixed, TypeId::Bool, 1};
	table[LT] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 2};
	table[LTE] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 3};
	table[GT] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 4};
	table[GTE] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 5};
	table[AND] = {NOp::And, BinaryOperation::Fixed, TypeId::Bool};
	table[OR] = {NOp::Or, BinaryOperation::Fixed, TypeId::Bool};
	table[STORE] = {NOp::Store, BinaryOperation::Fixed, TypeId::Void};
	return table;
}();

} // namespace

inline nir::Inst NirTracer::binaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	const auto operation = op < binaryOperations.size() ? binaryOperations[op] : BinaryOperation {};
	const auto type = operation.kind == BinaryOperation::Fixed ? operation.type : typeInfo(resultType).id;
	if (operation.kind == BinaryOperation::Special || type == TypeId::Ptr) [[unlikely]] {
		return specialBinaryInst(op, resultType, left, right);
	}
	return {static_cast<uint16_t>(operation.op), static_cast<uint8_t>(type), operation.flags, left.ref, right.ref, 0};
}

nir::Inst NirTracer::specialBinaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	const auto operation = op < binaryOperations.size() ? binaryOperations[op] : BinaryOperation {};
	const auto result = typeInfo(resultType);
	nir::Inst inst {
	    static_cast<uint16_t>(operation.op), static_cast<uint8_t>(result.id), operation.flags, left.ref, right.ref, 0};
	switch (op) {
	case LT:
	case LTE:
	case GT:
	case GTE: {
		inst.type = static_cast<uint8_t>(TypeId::Bool);
		const auto operand = typeInfo(left.type);
		inst.flags |= nir::isInteger(operand.id) && !operand.isSigned ? 8 : 0; // an order of unsigned values
		break;
	}
	case ADD:
	case SUB:
		// pointer arithmetic takes a 64-bit byte offset
		if (result.id == TypeId::Ptr) {
			if (const auto offset = typeInfo(right.type); offset.id != TypeId::I64) {
				inst.b = emitCast(right.ref, offset.isSigned ? 0 : 1, TypeId::I64);
			}
		}
		break;
	case RSH:
		inst.flags = result.isSigned ? 0 : 1; // 1: logical
		break;
	case DIV:
	case MOD:
		if (!result.isFloat) {
			// an integer division is checked until the conversion proves its divisor safe: it carries the cleanup list
			// of the destructors that are live here (13 §5.10)
			inst.flags = static_cast<uint8_t>((result.isSigned ? 0 : 1) | 2);
			inst.c = cleanupList();
		}
		break;
	case BAND:
	case BOR:
	case BXOR:
		// val<bool>'s `&`, `|` and `^` combine two values of a 0/1 domain: NIR has no bitwise operation on `bool`
		if (resultType == Type::b) {
			inst.op = static_cast<uint16_t>(op == BAND ? NOp::And : op == BOR ? NOp::Or : NOp::Cmp);
			inst.flags = op == BXOR ? 1 /* ne */ : 0;
		}
		break;
	default:
		if (operation.kind == BinaryOperation::Special) {
			throw RuntimeException(fmt::format("NIR trace: {} is not a binary operation", toString(op)));
		}
		break;
	}
	return inst;
}

TypedValueRef& NirTracer::traceBinaryOp(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	const OperandConstants constants {nir::isConstRef(left.ref) ? left.ref : nir::NONE,
	                                  nir::isConstRef(right.ref) ? right.ref : nir::NONE};
	return traceOperation(
	    [&]() __attribute__((always_inline)) {
		    // paths may have different constants, which their merge takes care of
		    return operandsOf(op, constants.a == nir::NONE ? left : TypedValueRef(nir::CONST_BIT, left.type),
		                      constants.b == nir::NONE ? right : TypedValueRef(nir::CONST_BIT, right.type));
	    },
	    [&](const Snapshot& tag) -> TypedValueRef& {
		    const auto first = state->trace.nextId();
		    const auto inst = binaryInst(op, resultType, left, right);
		    const auto type = op == STORE ? Type::v : resultType;
		    if (state->trace.nextId() != first) [[unlikely]] {
			    return finish(first, tag, state->trace.append(inst), type); // a conversion and the operation
		    }
		    return record(tag, inst, type);
	    },
	    constants);
}

TypedValueRef& NirTracer::traceUnaryOp(Op op, Type resultType, TypedValueRef input) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation(
	    [&] { return operandsOf(op, input); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    const auto first = state->trace.nextId();
		    nir::Ref id = 0;
		    switch (op) {
		    case NOT:
			    return record(tag, instruction(NOp::Not, TypeId::Bool, input.ref), resultType);
		    case NEGATE: {
			    auto t = typeInfo(resultType);
			    id = emit(t.isFloat ? NOp::FNeg : NOp::BNot, t.id, 0, input.ref);
			    break;
		    }
		    case CAST:
			    id = emitConversion(input, resultType);
			    break;
		    case LOAD:
			    return record(tag, instruction(NOp::Load, typeInfo(resultType).id, input.ref), resultType);
		    default:
			    throw RuntimeException(fmt::format("NIR trace: {} is not a unary operation", toString(op)));
		    }
		    return finish(first, tag, id, resultType);
	    });
}

void NirTracer::traceLoopAttributes(const LoopAttributes& attributes) {
	const auto word = attributes.word();
	if (word == 0) {
		return; // nothing said
	}
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	// An operation like any other: a path that reaches it again merges here, and a replay finds it where it was
	// recorded. Which loop it is in is the conversion's to say (13 §4.3.1).
	traceOperation([&] { return mixOperand(static_cast<uint32_t>(NOp::LoopAttributes), word); },
	               [&](Snapshot& tag) -> TypedValueRef& {
		               return record(tag, instruction(NOp::LoopAttributes, TypeId::Void, word), Type::v);
	               });
}

TypedValueRef& NirTracer::traceTernaryOp(Op op, Type resultType, TypedValueRef a, TypedValueRef b, TypedValueRef c) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation(
	    [&] { return operandsOf(op, a, b, c); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    if (op != SELECT) {
			    throw RuntimeException(fmt::format("NIR trace: {} is not a ternary operation", toString(op)));
		    }
		    return record(tag, instruction(NOp::Select, typeInfo(resultType).id, a.ref, b.ref, c.ref), resultType);
	    });
}

void NirTracer::traceReturnOperation(Type resultType, TypedValueRef ref) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	if (parent_ != nullptr) {
		throw RuntimeException("Invalid region()" + describeCurrentFunction() +
		                       ": a region body returns void and cannot return from the enclosing "
		                       "function; assign to a val<T> captured by reference instead.");
	}
	if (state->explorer.mode() == PathExplorer::Mode::Continue) {
		pause(); // a pass that went on after a merge reached the end of the function
		return;
	}
	if (isFollowing()) {
		follow();
		return;
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	const auto first = trace.nextId();
	emit(NOp::Ret, TypeId::Void, 0, ref.type == Type::v ? nir::NONE : ref.ref);
	// the type of what is returned is kept on the record, for the signature
	trace.markOperation(first, &tag, TypedValueRef(0, ref.type == Type::v ? resultType : ref.type));
	noteSource(first);
	if (ref.type == Type::v) {
		trace.meta[first].type = Type::v;
	}
	trace.returns.push_back(first);
}

void NirTracer::traceAssignment(TypedValueRef target, TypedValueRef source, Type) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	const auto operands = [&] {
		return operandsOf(ASSIGN, target, source);
	};
	if (isFollowing()) {
		follow(operands);
		return;
	}
	++session_->stats_.copiesAssign;
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	// A tag match does not by itself prove this assignment re-enters a loop or an if/else merge: the same call-stack
	// shape can be reached while assigning a different target (two sibling arguments of one call, two slots of an
	// array assigned in one loop, #382). Only an assignment of the same target at the same tag is a re-entry.
	if (const auto existing = operationWith(tag); existing != nir::NONE) {
		const auto& record = trace.recs[existing];
		if (record.op != static_cast<uint16_t>(NOp::Assign) || record.a != target.ref) {
			const auto first = trace.nextId();
			emit(NOp::Assign, TypeId::Void, 0, target.ref, source.ref);
			trace.markOperation(first, &tag, TypedValueRef(0, Type::v));
			noteSource(first);
			return;
		}
		if (trace.meta[existing].block != trace.currentBlock()) {
			checkOperands(existing, operands());
		}
		trace.checkTag(tag); // merges
		if (continueAfterMerge()) {
			follow(operands);
		}
		return;
	}
	noteSource(trace.recordOperation(instruction(NOp::Assign, TypeId::Void, target.ref, source.ref), tag, Type::v,
	                                 operands()));
}

TypedValueRef& NirTracer::traceExtOp(uint16_t opcode, uint8_t resultType, std::span<const TypedValueRef> inputs,
                                     std::span<const uint32_t> immediates, uint8_t flags) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const auto* info = ext::ExtensionRegistry::instance().op(opcode);
	if (info == nullptr) {
		throw RuntimeException(fmt::format("NIR trace: extension operation {} is not registered", opcode));
	}
	// the type of the `val` that receives the result
	const bool extensionResult = nir::isExtension(static_cast<TypeId>(resultType));
	if (extensionResult && ext::ExtensionRegistry::instance().type(resultType) == nullptr) {
		throw RuntimeException(fmt::format("NIR trace: the result type of '{}' is not registered", info->name));
	}
	Type valType = extensionResult ? extensionType(resultType) : Type::v;
	bool known = extensionResult || resultType == static_cast<uint8_t>(TypeId::Void);
	for (auto t : {Type::b, Type::i8, Type::i16, Type::i32, Type::i64, Type::ui8, Type::ui16, Type::ui32, Type::ui64,
	               Type::f32, Type::f64, Type::ptr}) {
		if (known) {
			break;
		}
		if (static_cast<uint8_t>(typeInfo(t).id) == resultType) {
			valType = t;
			known = true;
			break; // signed before unsigned: the TypeId does not say, and the caller knows its C++ type
		}
	}
	if (!known) {
		throw RuntimeException(fmt::format("NIR trace: '{}' has no result type {}", info->name, resultType));
	}
	return traceOperation(
	    [&] { return operandsOf(inputs, nullptr, opcode); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    auto& trace = state->trace;
		    const auto first = trace.nextId();
		    // each field takes the next input or immediate, a list field all that are left as the words of its payload
		    size_t nextInput = 0, nextImmediate = 0;
		    const auto input = [&] {
			    if (nextInput >= inputs.size()) {
				    throw RuntimeException(fmt::format("NIR trace: '{}' is missing operands", info->name));
			    }
			    return inputs[nextInput++].ref;
		    };
		    const auto immediate = [&] {
			    if (nextImmediate >= immediates.size()) {
				    throw RuntimeException(fmt::format("NIR trace: '{}' is missing an immediate", info->name));
			    }
			    return immediates[nextImmediate++];
		    };
		    uint32_t fields[3] = {0, 0, 0};
		    const ext::FieldKind kinds[3] = {info->shape.a, info->shape.b, info->shape.c};
		    for (int f = 0; f < 3; ++f) {
			    switch (kinds[f]) {
			    case ext::FieldKind::Unused:
				    break;
			    case ext::FieldKind::Value:
			    case ext::FieldKind::Const:
				    fields[f] = input();
				    break;
			    case ext::FieldKind::Imm:
				    fields[f] = immediate();
				    break;
			    case ext::FieldKind::List: {
				    const auto& prefix = info->shape.prefix;
				    const auto& group = info->shape.group;
				    std::vector<uint32_t> words {0};
				    while (nextInput < inputs.size() || nextImmediate < immediates.size()) {
					    const size_t at = words.size() - 1;
					    const bool isImmediate =
					        at < prefix.size()
					            ? prefix[at] == ext::WordKind::Imm
					            : !group.empty() && group[(at - prefix.size()) % group.size()] == ext::WordKind::Imm;
					    words.push_back(isImmediate ? immediate() : input());
				    }
				    words[0] = static_cast<uint32_t>(words.size() - 1);
				    fields[f] = trace.module().addExtra(words);
				    break;
			    }
			    }
		    }
		    if (nextInput != inputs.size() || nextImmediate != immediates.size()) {
			    throw RuntimeException(fmt::format("NIR trace: '{}' got more operands than its shape has", info->name));
		    }
		    const auto id =
		        emit(static_cast<NOp>(opcode), static_cast<TypeId>(resultType), flags, fields[0], fields[1], fields[2]);
		    return finish(first, tag, id, valType);
	    });
}

TypedValueRef NirTracer::extensionConstant(uint8_t type, std::span<const std::byte> bytes) {
	if (paused_) {
		return dummyRef_;
	}
	const auto* info = ext::ExtensionRegistry::instance().type(type);
	if (info == nullptr || bytes.size() != info->size) {
		throw RuntimeException(
		    fmt::format("NIR trace: {} bytes are not a constant of the type {}", bytes.size(), type));
	}
	const auto ref = state->trace.module().consts.internBytes(static_cast<TypeId>(type), nir::Provenance::Literal,
	                                                          bytes, std::min<uint32_t>(info->align, 16));
	return {ref, extensionType(type)};
}

std::span<const std::byte> NirTracer::bytesOfConstant(const TypedValueRef& ref) const {
	if (paused_ || !nir::isConstRef(ref.ref)) {
		return {};
	}
	const auto& constants = state->trace.module().consts;
	const auto& constant = constants.at(nir::constIndexOf(ref.ref));
	const auto* info = ext::ExtensionRegistry::instance().type(constant.type);
	return info == nullptr ? std::span<const std::byte> {} : constants.wideBytes(constant, info->size);
}

TypedValueRef& NirTracer::traceData(std::span<const std::byte> bytes, size_t align) {
	return traceOperation([] { return 0u; },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      auto& trace = state->trace;
		                      const auto first = trace.nextId();
		                      const auto index = trace.module().internData(bytes, static_cast<uint32_t>(align));
		                      const auto id = emit(NOp::DataAddr, TypeId::Ptr, 0, index);
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

TypedValueRef& NirTracer::traceBinding(std::string_view name, size_t size, size_t align) {
	return traceOperation([] { return 0u; },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      auto& trace = state->trace;
		                      auto& session = *session_->sessionState_;
		                      const auto first = trace.nextId();
		                      auto it = session.bindingIndex.find(std::string(name));
		                      if (it == session.bindingIndex.end()) {
			                      const auto index = trace.module().addBinding(
			                          trace.module().internName(name), TypeId::Void, static_cast<uint32_t>(size),
			                          static_cast<uint32_t>(align));
			                      it = session.bindingIndex.emplace(std::string(name), index).first;
		                      }
		                      const auto id = emit(NOp::BindAddr, TypeId::Ptr, 0, it->second);
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

TypedValueRef& NirTracer::traceRuntimeBinding(const runtime_binding::Entry& entry) {
	// The handle must be the registration of this module's snapshot, not a registry that happens to use the same
	// name, type and address: the check runs even while the trace is paused, so a foreign handle fails on the first
	// pass.
	const auto* bindings = session_->sessionState_->runtimeBindings;
	const runtime_binding::Entry* found = nullptr;
	if (bindings != nullptr) {
		const auto it = bindings->entries().find(entry.identity);
		found = it == bindings->entries().end() ? nullptr : it->second.get();
	}
	if (found != &entry) {
		throw std::invalid_argument("The runtime binding '" + entry.identity +
		                            "' does not belong to the runtime bindings of the module being traced "
		                            "(ModuleOptions::setRuntimeBindings)");
	}
	return traceBinding(entry.identity, entry.size, entry.align);
}

} // namespace nautilus::tracing::nirtrace
