#pragma once

#include "nautilus/tracing/nir/ScopeTracerParts.hpp"
#include "nautilus/tracing/nir/TracedOperations.hpp"

// The operations that both tracers trace alike. Only for the files that define a tracer.

namespace nautilus::tracing::nirtrace {

/// What `checkOperands` compares of the function that is called: its name and where it is made. Not its address or its
/// index: one that is a local variable is somewhere else on the stack when `checkPaths` runs the code again.
inline uint64_t identityOf(const NautilusFunctionDefinition& definition) {
	const auto& place = definition.location();
	return hashOf(definition.name()) ^ (static_cast<uint64_t>(place.line) << 32 | place.column) ^
	       reinterpret_cast<uintptr_t>(place.function);
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceAlloca(size_t size, size_t align) {
	return tracer().traceOperation(
	    [&] { return mixOperand(mixOperand(static_cast<uint32_t>(NOp::Alloca), size), align); },
	    [&, size, align](const Snapshot& tag) -> TypedValueRef& {
		    auto& trace = scope_->trace;
		    const auto first = trace.nextId();
		    const auto index = static_cast<uint32_t>(trace.allocas.size());
		    trace.allocas.push_back({static_cast<uint32_t>(size), static_cast<uint32_t>(align)});
		    const auto id = emit(NOp::Alloca, TypeId::Ptr, 0, index);
		    return finish(first, tag, id, Type::ptr);
	    });
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceBinaryOp(Op op, Type resultType, TypedValueRef left,
                                                       TypedValueRef right) {
	const OperandConstants constants {nir::isConstRef(left.ref) ? left.ref : nir::NONE,
	                                  nir::isConstRef(right.ref) ? right.ref : nir::NONE};
	return tracer().traceOperation(
	    [&]() __attribute__((always_inline)) {
		    // paths may have different constants, which their merge takes care of
		    return operandsOf(op, constants.a == nir::NONE ? left : TypedValueRef(nir::CONST_BIT, left.type),
		                      constants.b == nir::NONE ? right : TypedValueRef(nir::CONST_BIT, right.type));
	    },
	    [&](const Snapshot& tag) __attribute__((always_inline)) -> TypedValueRef& {
		    const auto first = scope_->trace.nextId();
		    const auto inst = binaryInst(op, resultType, left, right);
		    const auto type = op == STORE ? Type::v : resultType;
		    if (scope_->trace.nextId() != first) [[unlikely]] {
			    return finish(first, tag, scope_->trace.append(inst), type); // a conversion and the operation
		    }
		    return record(tag, inst, type);
	    },
	    constants);
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceUnaryOp(Op op, Type resultType, TypedValueRef input) {
	return tracer().traceOperation(
	    [&] { return operandsOf(op, input); },
	    [&](const Snapshot& tag) -> TypedValueRef& {
		    const auto first = scope_->trace.nextId();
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

template <class Tracer>
void TracedOperations<Tracer>::traceLoopAttributes(const LoopAttributes& attributes) {
	const auto word = attributes.word();
	if (word == 0) {
		return; // nothing said
	}
	// An operation like any other: a path that reaches it again merges here, and a replay finds it where it was
	// recorded. Which loop it is in is the conversion's to say (13 §4.3.1).
	tracer().traceOperation([&] { return mixOperand(static_cast<uint32_t>(NOp::LoopAttributes), word); },
	                        [&](const Snapshot& tag) -> TypedValueRef& {
		                        return record(tag, instruction(NOp::LoopAttributes, TypeId::Void, word), Type::v);
	                        });
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceTernaryOp(Op op, Type resultType, TypedValueRef a, TypedValueRef b,
                                                        TypedValueRef c) {
	return tracer().traceOperation(
	    [&] { return operandsOf(op, a, b, c); },
	    [&](const Snapshot& tag) -> TypedValueRef& {
		    if (op != SELECT) {
			    throw RuntimeException(fmt::format("NIR trace: {} is not a ternary operation", toString(op)));
		    }
		    return record(tag, instruction(NOp::Select, typeInfo(resultType).id, a.ref, b.ref, c.ref), resultType);
	    });
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceExtOp(uint16_t opcode, uint8_t resultType,
                                                    std::span<const TypedValueRef> inputs,
                                                    std::span<const uint32_t> immediates, uint8_t flags) {
	if (paused_) {
		return skipPaused();
	}
	const auto* info = ext::ExtensionRegistry::instance().op(opcode);
	if (info == nullptr) {
		throw RuntimeException(fmt::format("NIR trace: extension operation {} is not registered", opcode));
	}
	return tracer().traceOperation(
	    [&] {
		    auto hash = operandsOf(inputs, nullptr, opcode);
		    for (const auto word : immediates) {
			    hash = mixOperand(hash, word);
		    }
		    return hash;
	    },
	    [&](const Snapshot& tag) -> TypedValueRef& {
		    return recordExtOp(tag, *info, opcode, resultType, inputs, immediates, flags);
	    });
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceData(std::span<const std::byte> bytes, size_t align) {
	return tracer().traceOperation(
	    [&] { return mixOperand(align, hashOf({reinterpret_cast<const char*>(bytes.data()), bytes.size()})); },
	    [&](const Snapshot& tag) -> TypedValueRef& {
		    auto& trace = scope_->trace;
		    const auto first = trace.nextId();
		    const auto index = trace.module().internData(bytes, static_cast<uint32_t>(align));
		    const auto id = emit(NOp::DataAddr, TypeId::Ptr, 0, index);
		    return finish(first, tag, id, Type::ptr);
	    });
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceBinding(std::string_view name, size_t size, size_t align) {
	return tracer().traceOperation(
	    [&] { return mixOperand(static_cast<uint32_t>(NOp::BindAddr), hashOf(name)); },
	    [&](const Snapshot& tag) -> TypedValueRef& { return recordBinding(tag, name, size, align); });
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceRuntimeBinding(const runtime_binding::Entry& entry) {
	// The handle must be the registration of this module's snapshot, not a registry that happens to use the same
	// name, type and address: the check runs even while the trace is paused, so a foreign handle fails on the first
	// pass.
	const auto* bindings = session_->runtimeBindings;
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

template <class Tracer>
inline TypedValueRef&
TracedOperations<Tracer>::traceNativeCall(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
                                          FunctionAttributes fnAttrs, const CallUnwinding& unwinding) {
	return tracer().traceOperation([&] { return operandsOf(arguments, fptn); },
	                               [&](const Snapshot& tag) -> TypedValueRef& {
		                               const auto first = scope_->trace.nextId();
		                               const auto callee = externalCallee(fptn, resultType, arguments, fnAttrs);
		                               return recordCall(first, tag, callee, resultType, arguments, unwinding);
	                               });
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceCall(void* fptn, Type resultType,
                                                   const std::vector<TypedValueRef>& arguments,
                                                   FunctionAttributes fnAttrs) {
	return traceNativeCall(fptn, resultType, arguments, fnAttrs, {});
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceCallWithExceptionHandling(void* fptn, Type resultType,
                                                                        const std::vector<TypedValueRef>& arguments,
                                                                        FunctionAttributes fnAttrs, void* captureFunc) {
	return traceNativeCall(fptn, resultType, arguments, fnAttrs, {!fnAttrs.noUnwind, true, captureFunc});
}

template <class Tracer>
inline TypedValueRef& TracedOperations<Tracer>::traceNativePointerCall(const TypedValueRef& fnPtrRef, Type resultType,
                                                                       const std::vector<TypedValueRef>& arguments,
                                                                       FunctionAttributes fnAttrs,
                                                                       const CallUnwinding& unwinding) {
	return tracer().traceOperation([&] { return operandsOf(arguments, nullptr, fnPtrRef.ref); },
	                               [&](const Snapshot& tag) -> TypedValueRef& {
		                               return recordIndirectCall(tag, fnPtrRef, resultType, arguments, fnAttrs,
		                                                         unwinding);
	                               });
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
                                                           const std::vector<TypedValueRef>& arguments,
                                                           FunctionAttributes fnAttrs, void*) {
	return traceNativePointerCall(fnPtrRef, resultType, arguments, fnAttrs, {});
}

template <class Tracer>
TypedValueRef&
TracedOperations<Tracer>::traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
                                                                 const std::vector<TypedValueRef>& arguments,
                                                                 FunctionAttributes fnAttrs, void* captureFunc) {
	return traceNativePointerCall(fnPtrRef, resultType, arguments, fnAttrs, {!fnAttrs.noUnwind, true, captureFunc});
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceImportedCall(std::string_view moduleName, std::string_view functionName,
                                                           Type resultType, const std::vector<TypedValueRef>& arguments,
                                                           FunctionAttributes fnAttrs) {
	return tracer().traceOperation(
	    [&] { return mixOperand(mixOperand(operandsOf(arguments), hashOf(moduleName)), hashOf(functionName)); },
	    [&](const Snapshot& tag) -> TypedValueRef& {
		    const auto first = scope_->trace.nextId();
		    const auto callee = importedCallee(moduleName, functionName, resultType, arguments, fnAttrs);
		    // no capture thunk: the engine bridges exceptions between Nautilus frames itself (13 §5.7)
		    return recordCall(first, tag, callee, resultType, arguments, {.mayThrow = !fnAttrs.noUnwind});
	    });
}

template <class Tracer>
inline TypedValueRef& TracedOperations<Tracer>::traceInternalCall(const NautilusFunctionDefinition* definition,
                                                                  const std::function<void()>& fwrapper,
                                                                  Type resultType,
                                                                  const std::vector<TypedValueRef>& arguments,
                                                                  FunctionAttributes fnAttrs, bool mayThrow) {
	return tracer().traceOperation(
	    [&] { return mixOperand(operandsOf(arguments), identityOf(*definition)); },
	    [&](const Snapshot& tag) -> TypedValueRef& {
		    const auto function = nautilusFunctionIndex(definition, fwrapper, fnAttrs, false);
		    const auto first = scope_->trace.nextId();
		    return recordCall(first, tag, internalCallee(function), resultType, arguments, {.mayThrow = mayThrow});
	    });
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceNautilusCall(const NautilusFunctionDefinition* definition,
                                                           const std::function<void()>& fwrapper, Type resultType,
                                                           const std::vector<TypedValueRef>& arguments,
                                                           FunctionAttributes fnAttrs) {
	return traceInternalCall(definition, fwrapper, resultType, arguments, fnAttrs, false);
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceNautilusCallWithExceptionHandling(
    const NautilusFunctionDefinition* definition, const std::function<void()>& fwrapper, Type resultType,
    const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) {
	return traceInternalCall(definition, fwrapper, resultType, arguments, fnAttrs, !fnAttrs.noUnwind);
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
                                                                  const std::function<void()>& fwrapper) {
	return tracer().traceOperation(
	    [&] { return mixOperand(static_cast<uint32_t>(NOp::FuncAddr), identityOf(*definition)); },
	    [&](const Snapshot& tag) -> TypedValueRef& {
		    const auto function = nautilusFunctionIndex(definition, fwrapper, {}, true);
		    const auto first = scope_->trace.nextId();
		    const auto id = emit(NOp::FuncAddr, TypeId::Ptr, 0, internalCallee(function));
		    return finish(first, tag, id, Type::ptr);
	    });
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceShortCircuit(TypedValueRef left) {
	if (paused_) {
		return skipPaused();
	}
	if (!session_->options.shortCircuit) {
		// the operator is the `and` or `or` of both operands, and the left one needs no mark
		result_ = left;
		return result_;
	}
	// A snapshot, like any operation: a path that reaches the operator again merges here, in front of the branch.
	auto& result = tracer().traceOperation([&] { return operandsOf(ASSIGN, left); },
	                                       [&](const Snapshot& tag) -> TypedValueRef& {
		                                       const auto first = scope_->trace.nextId();
		                                       const auto id = emit(NOp::Var, TypeId::Bool, 0, left.ref);
		                                       return finish(first, tag, id, Type::b);
	                                       });
	tracer().enteredShortCircuit();
	return result;
}

template <class Tracer>
TypedValueRef& TracedOperations<Tracer>::traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right,
                                                              double probability) {
	if (paused_) {
		return skipPaused();
	}
	if (!session_->options.shortCircuit) {
		return tracer().traceBinaryOp(op, Type::b, marker, right);
	}
	return recordShortCircuitEnd(op, marker, right, probability);
}

} // namespace nautilus::tracing::nirtrace
