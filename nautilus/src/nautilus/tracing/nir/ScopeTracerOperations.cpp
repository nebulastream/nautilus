#include "nautilus/tracing/nir/ScopeTracerParts.hpp"

// What the two tracers share: the records of the operations, except calls and the short-circuit operators.

namespace nautilus::tracing::nirtrace {

// ---- recording ---------------------------------------------------------------------------------------------------

nir::Ref ScopeTracer::emitConversion(const TypedValueRef& source, Type target) {
	auto from = typeInfo(source.type);
	auto to = typeInfo(target);
	const nir::Ref value = source.ref;
	using enum nir::CastKind;
	auto isInt = [](TypeId t) {
		return nir::isInteger(t);
	};
	auto width = [](TypeId t) {
		return nir::sizeOf(t);
	};
	auto& module = scope_->trace.module();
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
		return emit(NOp::Cmp, TypeId::Bool, nir::CMP_NE, value, zero);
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

nir::Inst ScopeTracer::specialBinaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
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
		inst.flags |= nir::isInteger(operand.id) && !operand.isSigned ? nir::CMP_UNSIGNED : 0;
		break;
	}
	case ADD:
	case SUB:
		// pointer arithmetic takes a 64-bit byte offset
		if (result.id == TypeId::Ptr) {
			if (const auto offset = typeInfo(right.type); offset.id != TypeId::I64) {
				inst.b = emitCast(right.ref, offset.isSigned ? nir::CastKind::Sext : nir::CastKind::Zext, TypeId::I64);
			}
		}
		break;
	case RSH:
		inst.flags = result.isSigned ? 0 : nir::UNSIGNED_BIT;
		break;
	case DIV:
	case MOD:
		if (!result.isFloat) {
			// an integer division is checked until the conversion proves its divisor safe: it carries the cleanup list
			// of the destructors that are live here (13 §5.10)
			inst.flags = static_cast<uint8_t>((result.isSigned ? 0 : nir::UNSIGNED_BIT) | nir::CHECKED_BIT);
			inst.c = cleanupList();
		}
		break;
	case BAND:
	case BOR:
	case BXOR:
		// val<bool>'s `&`, `|` and `^` combine two values of a 0/1 domain: NIR has no bitwise operation on `bool`
		if (resultType == Type::b) {
			inst.op = static_cast<uint16_t>(op == BAND ? NOp::And : op == BOR ? NOp::Or : NOp::Cmp);
			inst.flags = op == BXOR ? nir::CMP_NE : 0;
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

// ---- the traced operations ---------------------------------------------------------------------------------------

TypedValueRef& ScopeTracer::registerFunctionArgument(Type type, size_t index) {
	if (paused_) {
		return skipPaused();
	}
	if (parent_ != nullptr) {
		throw RuntimeException("Invalid region()" + session_->describeCurrentFunction() +
		                       ": a region body has no arguments of its own.");
	}
	auto& trace = scope_->trace;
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

nir::Ref ScopeTracer::emitPointer(const ConstantLiteral& value) {
	// a traced pointer is never a constant: it is a ptr.const of a pointers entry (01 §6)
	auto address = std::get<void*>(value);
	if (address == nullptr) {
		return emit(NOp::PtrConst, TypeId::Ptr, 0, nir::NONE);
	}
	return emit(
	    NOp::PtrConst, TypeId::Ptr, 0,
	    pointerEntry(nir::PointerKind::TracedAddress, address, static_cast<uint8_t>(nir::Provenance::RawProcessValue)));
}

TypedValueRef& ScopeTracer::recordConstant(const Snapshot& tag, Type type, const ConstantLiteral& value) {
	const auto info = typeInfo(type);
	if (info.id == TypeId::Ptr) {
		const auto first = scope_->trace.nextId();
		return finish(first, tag, emitPointer(value), type);
	}
	const auto constant = scope_->trace.module().consts.intern(info.id, nir::Provenance::Literal, literalBits(value));
	return record(tag, instruction(NOp::Var, info.id, constant), type);
}

// Out of line, so that a pass that follows the recording saves no registers for it.
__attribute__((noinline)) TypedValueRef ScopeTracer::internConstant(Type type, uint64_t bits) {
	return {scope_->trace.module().consts.intern(typeInfo(type).id, nir::Provenance::Literal, bits), type};
}

uint32_t ScopeTracer::recordReturnOperation(const Snapshot& tag, Type resultType, TypedValueRef ref) {
	auto& trace = scope_->trace;
	const auto first = trace.nextId();
	emit(NOp::Ret, TypeId::Void, 0, ref.type == Type::v ? nir::NONE : ref.ref);
	// the type of what is returned is kept on the record, for the signature
	trace.markOperation(first, &tag, TypedValueRef(0, ref.type == Type::v ? resultType : ref.type));
	if (ref.type == Type::v) {
		trace.meta[first].type = Type::v;
	}
	trace.returns.push_back(first);
	return first;
}

// ---- extensions, data and bindings ------------------------------------------------------------------------------

namespace {

/// The type of the `val` that receives a result of the type @p id of the core or of an extension. The TypeId does not
/// say whether an integer is signed: then it is the signed one, and the caller knows its C++ type.
Type valTypeOf(uint8_t id, const char* operation) {
	if (id == static_cast<uint8_t>(TypeId::Void)) {
		return Type::v;
	}
	if (nir::isExtension(static_cast<TypeId>(id))) {
		if (ext::ExtensionRegistry::instance().type(id) == nullptr) {
			throw RuntimeException(fmt::format("NIR trace: the result type of '{}' is not registered", operation));
		}
		return extensionType(id);
	}
	for (auto type : {Type::b, Type::i8, Type::i16, Type::i32, Type::i64, Type::f32, Type::f64, Type::ptr}) {
		if (static_cast<uint8_t>(typeInfo(type).id) == id) {
			return type;
		}
	}
	throw RuntimeException(fmt::format("NIR trace: '{}' has no result type {}", operation, id));
}

/// The fields of an extension operation: each takes the next input or immediate, a list field all that are left as the
/// words of its payload.
__attribute__((always_inline)) inline std::array<uint32_t, 3> extensionFields(const ext::ExtOpInfo& info,
                                                                              std::span<const TypedValueRef> inputs,
                                                                              std::span<const uint32_t> immediates,
                                                                              nir::Module& module) {
	size_t nextInput = 0, nextImmediate = 0;
	const auto input = [&] {
		if (nextInput >= inputs.size()) {
			throw RuntimeException(fmt::format("NIR trace: '{}' is missing operands", info.name));
		}
		return inputs[nextInput++].ref;
	};
	const auto immediate = [&] {
		if (nextImmediate >= immediates.size()) {
			throw RuntimeException(fmt::format("NIR trace: '{}' is missing an immediate", info.name));
		}
		return immediates[nextImmediate++];
	};
	const auto list = [&] {
		const auto& prefix = info.shape.prefix;
		const auto& group = info.shape.group;
		std::vector<uint32_t> words {0};
		while (nextInput < inputs.size() || nextImmediate < immediates.size()) {
			const size_t at = words.size() - 1;
			const bool isImmediate =
			    at < prefix.size() ? prefix[at] == ext::WordKind::Imm
			                       : !group.empty() && group[(at - prefix.size()) % group.size()] == ext::WordKind::Imm;
			words.push_back(isImmediate ? immediate() : input());
		}
		words[0] = static_cast<uint32_t>(words.size() - 1);
		return module.addExtra(words);
	};
	std::array<uint32_t, 3> fields {};
	const ext::FieldKind kinds[] = {info.shape.a, info.shape.b, info.shape.c};
	for (size_t f = 0; f < fields.size(); ++f) {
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
		case ext::FieldKind::List:
			fields[f] = list();
			break;
		}
	}
	if (nextInput != inputs.size() || nextImmediate != immediates.size()) {
		throw RuntimeException(fmt::format("NIR trace: '{}' got more operands than its shape has", info.name));
	}
	return fields;
}

} // namespace

TypedValueRef& ScopeTracer::recordExtOp(const Snapshot& tag, const ext::ExtOpInfo& info, uint16_t opcode,
                                        uint8_t resultType, std::span<const TypedValueRef> inputs,
                                        std::span<const uint32_t> immediates, uint8_t flags) {
	const auto first = scope_->trace.nextId();
	const auto [a, b, c] = extensionFields(info, inputs, immediates, scope_->trace.module());
	const auto id = emit(static_cast<NOp>(opcode), static_cast<TypeId>(resultType), flags, a, b, c);
	return finish(first, tag, id, valTypeOf(resultType, info.name.c_str()));
}

TypedValueRef& ScopeTracer::recordBinding(const Snapshot& tag, std::string_view name, size_t size, size_t align) {
	auto& trace = scope_->trace;
	auto& session = *session_;
	const auto first = trace.nextId();
	auto it = session.bindingIndex.find(std::string(name));
	if (it == session.bindingIndex.end()) {
		const auto index = trace.module().addBinding(trace.module().internName(name), TypeId::Void,
		                                             static_cast<uint32_t>(size), static_cast<uint32_t>(align));
		it = session.bindingIndex.emplace(std::string(name), index).first;
	}
	const auto id = emit(NOp::BindAddr, TypeId::Ptr, 0, it->second);
	return finish(first, tag, id, Type::ptr);
}

TypedValueRef ScopeTracer::extensionConstant(uint8_t type, std::span<const std::byte> bytes) {
	if (paused_) {
		return dummyRef_;
	}
	const auto* info = ext::ExtensionRegistry::instance().type(type);
	if (info == nullptr || bytes.size() != info->size) {
		throw RuntimeException(
		    fmt::format("NIR trace: {} bytes are not a constant of the type {}", bytes.size(), type));
	}
	const auto ref = scope_->trace.module().consts.internBytes(static_cast<TypeId>(type), nir::Provenance::Literal,
	                                                           bytes, std::min<uint32_t>(info->align, 16));
	return {ref, extensionType(type)};
}

std::span<const std::byte> ScopeTracer::bytesOfConstant(const TypedValueRef& ref) const {
	if (paused_ || !nir::isConstRef(ref.ref)) {
		return {};
	}
	const auto& constants = scope_->trace.module().consts;
	const auto& constant = constants.at(nir::constIndexOf(ref.ref));
	const auto* info = ext::ExtensionRegistry::instance().type(constant.type);
	return info == nullptr ? std::span<const std::byte> {} : constants.wideBytes(constant, info->size);
}

} // namespace nautilus::tracing::nirtrace
