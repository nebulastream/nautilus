
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/common/FunctionAttributes.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/logging.hpp"
#include "nautilus/tracing/Operations.hpp"
#include "nautilus/tracing/Types.hpp"
#include <cstddef>
#include <fmt/format.h>
#include <iostream>

namespace nautilus::tracing {

namespace detail {
namespace {
/// Out of line and called last, so that the common case of `acquireValRef` saves no registers.
__attribute__((noinline)) void acquireSlow(ValueRef ref) noexcept {
	if (auto* alive = aliveFast) {
		alive->increment(ref);
	} else if (activeTracer != nullptr && !pausedFast) {
		activeTracer->allocateValRef(ref);
	}
}
} // namespace

void acquireValRef(ValueRef ref) noexcept {
	if (auto* alive = aliveFast; alive == nullptr || !alive->tryIncrement(ref)) [[unlikely]] {
		acquireSlow(ref);
	}
}

void releaseValRef(ValueRef ref) noexcept {
	if (auto* alive = aliveFast) {
		if (alive->tryDecrement(ref)) {
			return;
		}
	}
	if (activeTracer != nullptr && !pausedFast) {
		activeTracer->freeValRef(ref); // a value of an enclosing region
	}
}

void recordAssignment(TypedValueRef target, TypedValueRef source, Type resultType) {
	activeTracer->traceAssignment(target, source, resultType);
}
TypedValueRef recordCopy(TypedValueRef ref) {
	return activeTracer->traceCopy(ref);
}
namespace {
CountedRef counted(ValueRef ref) {
	if (ref != 0) {
		acquireValRef(ref);
	}
	return {ref};
}
} // namespace
CountedRef recordHeldCopy(TypedValueRef ref) {
	return counted(activeTracer->traceCopy(ref).ref);
}
CountedRef recordHeldConstant(Type type, const ConstantLiteral& value) {
	return counted(activeTracer->traceConstant(type, value).ref);
}
CountedRef recordShortCircuit(TypedValueRef left) {
	return counted(activeTracer->traceShortCircuit(left).ref);
}
} // namespace detail

// --- Guarded wrappers: may be called where no tracer is active.

TypedValueRef& traceExtOp(uint16_t opcode, uint8_t resultType, std::span<const TypedValueRef> inputs,
                          std::span<const uint32_t> immediates, uint8_t flags) {
	if (!detail::activeTracer) {
		throw RuntimeException("traceExtOp outside of a trace");
	}
	return detail::activeTracer->traceExtOp(opcode, resultType, inputs, immediates, flags);
}

TypedValueRef extensionConstant(uint8_t type, std::span<const std::byte> bytes) {
	if (!detail::activeTracer) {
		throw RuntimeException("extensionConstant outside of a trace");
	}
	return detail::activeTracer->extensionConstant(type, bytes);
}

TypedValueRef& traceData(std::span<const std::byte> bytes, size_t align) {
	if (!detail::activeTracer) {
		throw RuntimeException("traceData outside of a trace");
	}
	return detail::activeTracer->traceData(bytes, align);
}

TypedValueRef& traceBinding(std::string_view name, size_t size, size_t align) {
	if (!detail::activeTracer) {
		throw RuntimeException("traceBinding outside of a trace");
	}
	return detail::activeTracer->traceBinding(name, size, align);
}

TypedValueRef& traceRuntimeBinding(const runtime_binding::Entry& entry) {
	if (!detail::activeTracer) {
		throw RuntimeException("traceRuntimeBinding outside of a trace");
	}
	return detail::activeTracer->traceRuntimeBinding(entry);
}

void noteExplicitCopy() {
	if (detail::activeTracer) {
		detail::activeTracer->noteExplicitCopy();
	}
}

void pushStaticVal(void* ptr, size_t size) {
	if (detail::activeTracer) {
		detail::activeTracer->pushStaticVal(ptr, size);
	}
}

void popStaticVal() {
	if (detail::activeTracer) {
		detail::activeTracer->popStaticVal();
	}
}

// --- Unguarded wrappers: only called from within SHOULD_TRACE() blocks,
//     where detail::activeTracer is guaranteed non-null.

void traceReturnOperation(Type type, TypedValueRef ref) {
	detail::activeTracer->traceReturnOperation(type, ref);
}

TypedValueRef& registerFunctionArgument(Type type, size_t index) {
	return detail::activeTracer->registerFunctionArgument(type, index);
}

TypedValueRef& traceConstant(Type type, const ConstantLiteral& value) {
	return detail::activeTracer->traceConstant(type, value);
}

TypedValueRef constantOperand(Type type, uint64_t bits) {
	return detail::activeTracer->constantOperand(type, bits);
}

#ifdef ENABLE_IMPLICIT_TRACING
bool traceBool(TypedValueRef value, double probability) {
	return detail::activeTracer->traceBool(value, probability);
}
#endif

TypedValueRef& traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right, double probability) {
	return detail::activeTracer->traceShortCircuitEnd(op, marker, right, probability);
}

TypedValueRef& traceBinaryOp(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	return detail::activeTracer->traceBinaryOp(op, resultType, left, right);
}

TypedValueRef& traceUnaryOp(Op op, Type resultType, TypedValueRef input) {
	return detail::activeTracer->traceUnaryOp(op, resultType, input);
}

TypedValueRef& traceTernaryOp(Op op, Type resultType, TypedValueRef first, TypedValueRef second, TypedValueRef third) {
	return detail::activeTracer->traceTernaryOp(op, resultType, first, second, third);
}

TypedValueRef& traceCall(void* fptn, Type resultType, const std::vector<tracing::TypedValueRef>& arguments,
                         FunctionAttributes fnAttrs) {
	return detail::activeTracer->traceCall(fptn, resultType, arguments, fnAttrs);
}

TypedValueRef& traceCallWithExceptionHandling(void* fptn, Type resultType,
                                              const std::vector<tracing::TypedValueRef>& arguments,
                                              FunctionAttributes fnAttrs, void* captureFunc) {
	return detail::activeTracer->traceCallWithExceptionHandling(fptn, resultType, arguments, fnAttrs, captureFunc);
}

TypedValueRef& traceImportedCall(std::string_view moduleName, std::string_view functionName, Type resultType,
                                 const std::vector<tracing::TypedValueRef>& arguments, FunctionAttributes fnAttrs) {
	return detail::activeTracer->traceImportedCall(moduleName, functionName, resultType, arguments, fnAttrs);
}

void registerDestructor(const TypedValueRef& address, void* destructor) {
	detail::activeTracer->registerDestructor(address, destructor);
}

void unregisterDestructor(const TypedValueRef& address) {
	detail::activeTracer->unregisterDestructor(address);
}

void transferDestructor(const TypedValueRef& from, const TypedValueRef& to) {
	detail::activeTracer->transferDestructor(from, to);
}

TypedValueRef& traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
                                 const std::vector<tracing::TypedValueRef>& arguments, FunctionAttributes fnAttrs,
                                 void* captureFunc) {
	return detail::activeTracer->traceIndirectCall(fnPtrRef, resultType, arguments, fnAttrs, captureFunc);
}

TypedValueRef& traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
                                                      const std::vector<tracing::TypedValueRef>& arguments,
                                                      FunctionAttributes fnAttrs, void* captureFunc) {
	return detail::activeTracer->traceIndirectCallWithExceptionHandling(fnPtrRef, resultType, arguments, fnAttrs,
	                                                                    captureFunc);
}

TypedValueRef& traceNautilusCall(const NautilusFunctionDefinition* definition, const std::function<void()>& fwrapper,
                                 Type resultType, const std::vector<tracing::TypedValueRef>& arguments,
                                 FunctionAttributes fnAttrs) {
	return detail::activeTracer->traceNautilusCall(definition, fwrapper, resultType, arguments, fnAttrs);
}

TypedValueRef& traceNautilusCallWithExceptionHandling(const NautilusFunctionDefinition* definition,
                                                      const std::function<void()>& fwrapper, Type resultType,
                                                      const std::vector<tracing::TypedValueRef>& arguments,
                                                      FunctionAttributes fnAttrs) {
	return detail::activeTracer->traceNautilusCallWithExceptionHandling(definition, fwrapper, resultType, arguments,
	                                                                    fnAttrs);
}

TypedValueRef& traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
                                        const std::function<void()>& fwrapper) {
	return detail::activeTracer->traceNautilusFunctionPtr(definition, fwrapper);
}

TypedValueRef& traceAlloca(size_t size, size_t align) {
	return detail::activeTracer->traceAlloca(size, align);
}

std::ostream& operator<<(std::ostream& os, const Op& op) {
	os << toString(op);
	return os;
}

} // namespace nautilus::tracing

namespace nautilus {
std::ostream& operator<<(std::ostream& os, const Type& type) {
	os << toString(type);
	return os;
}
} // namespace nautilus

namespace fmt {
template <>
struct formatter<nautilus::ConstantLiteral> : formatter<std::string_view> {
	auto format(nautilus::ConstantLiteral c, format_context& ctx) const -> format_context::iterator;
};
} // namespace fmt

auto fmt::formatter<nautilus::ConstantLiteral>::format(nautilus::ConstantLiteral lit, format_context& ctx) const
    -> format_context::iterator {
	auto out = ctx.out();
	std::visit(
	    [&](auto&& value) {
		    using T = std::decay_t<decltype(value)>;
		    if constexpr (!std::is_pointer_v<T>) {
			    fmt::format_to(out, "{}\t", value);
		    } else {
			    fmt::format_to(out, "*\t");
		    }
	    },
	    lit);
	return out;
}
