#pragma once

#include "nautilus/function.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_memcpy.hpp"
#include "nautilus/val_ptr.hpp"
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

/// What a plugin builds the `val<T>` of an extension type with (docs/plans/nautilus-0.4/04-extensions.md §3.2, §4): the
/// storage of a value (`ExtensionValue`) and the functions that record an operation on one (`extensionValue`,
/// `extensionCall`). `builtin.i128` and `simd.vec` are written with them.
///
/// In a trace an operation is one instruction of its opcode, and its value is an SSA value of the extension type.
/// Outside a trace the native fallback that the operation is registered with is called on the values themselves, a
/// function of the pointer convention `void f(Data* result, const Data* a, int64_t b, …)`.

namespace nautilus::ext {

/// A registered extension operation and its fallback.
template <class R, class... P>
struct Operation {
	uint16_t opcode;
	R (*fallback)(P...);
};
template <class R, class... P>
Operation(uint16_t, R (*)(P...)) -> Operation<R, P...>;

namespace detail {

#ifdef ENABLE_TRACING
/// A new stack slot of the function being traced.
template <class Data>
tracing::TypedValueRef newSlot() {
	return tracing::traceAlloca(sizeof(Data), alignof(Data));
}
#endif

} // namespace detail

/// Selects the constructor of ExtensionValue that takes a value over instead of copying it.
struct Adopt {};

/// The value of a `val<T>` whose T is an extension type with the in-memory representation `Data`.
template <class Data>
class ExtensionValue {
	static_assert(std::is_trivially_copyable_v<Data>);

public:
	using data_type = Data;

#ifdef ENABLE_TRACING
	explicit ExtensionValue(const Data& data) : state(tracing::TypedValueRef()), value(data) {
	}
	/// A value of a trace.
	explicit ExtensionValue(const tracing::TypedValueRef& ref) : state(ref) {
	}
	ExtensionValue(const ExtensionValue& other)
	    : state(tracing::holdCopy(other.state), other.state.type), value(other.value) {
	}
	/// Copies, as the other val types do: the source can be assigned again, which must not change this value.
	ExtensionValue(ExtensionValue&& other)
	    : state(tracing::holdCopy(other.state), other.state.type), value(other.value) {
	}
	/// Takes over @p temporary, the result of an operation, without recording a copy. The two share a reference, so
	/// nothing may be assigned to @p temporary after this: it has to be about to go out of scope.
	ExtensionValue(Adopt, ExtensionValue&& temporary)
	    : state(static_cast<tracing::TypedValueRef>(temporary.state)), value(temporary.value) {
	}
#else
	explicit ExtensionValue(const Data& data) : value(data) {
	}
	ExtensionValue(const ExtensionValue&) = default;
	ExtensionValue(ExtensionValue&&) noexcept = default;
	ExtensionValue(Adopt, ExtensionValue&& temporary) : value(temporary.value) {
	}
#endif

	ExtensionValue& operator=(const ExtensionValue& other) {
#ifdef ENABLE_TRACING
		if (tracing::skipsOperand()) [[unlikely]] {
			return *this;
		}
		if (tracing::inTracer()) {
			tracing::traceAssignment(state, other.state, state.type);
		}
#endif
		value = other.value;
		return *this;
	}

	/// The address of the value in memory: a copy in a new stack slot when tracing, this object's own storage otherwise
	/// (valid as long as the object is).
	[[nodiscard]] val<Data*> address() const {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			const auto slot = detail::newSlot<Data>();
			tracing::traceBinaryOp(tracing::STORE, Type::v, slot, state);
			return val<Data*>(tracing::TypedValueRef(slot));
		}
#endif
		return val<Data*>(const_cast<Data*>(&value));
	}

	/// The value of type @p typeId at @p pointer, which has to be aligned as `Data` is.
	static ExtensionValue at(uint8_t typeId, const val<Data*>& pointer) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			return ExtensionValue(tracing::traceUnaryOp(tracing::LOAD, extensionType(typeId), pointer.state));
		}
#else
		(void) typeId;
#endif
		return ExtensionValue(*nautilus::details::RawValueResolver<Data*>::getRawValue(pointer));
	}

#ifdef ENABLE_TRACING
	tracing::TypedValueRefHolder state;
#endif
	Data value;
};

namespace detail {

/// The parameter of a fallback for an operand: the address of an extension value, the raw value of a core one.
template <class P, class Data>
P rawArgument(const ExtensionValue<Data>& operand) {
	return static_cast<P>(const_cast<void*>(static_cast<const void*>(&operand.value)));
}
template <class P, class T>
P rawArgument(const val<T>& operand) {
	return nautilus::details::RawValueResolver<T>::getRawValue(operand);
}

#ifdef ENABLE_TRACING
template <class P, class Data>
val<P> addressArgument(const ExtensionValue<Data>& operand) {
	return val<P>(static_cast<tracing::TypedValueRef>(operand.address().state));
}
template <class P, class T>
const val<T>& addressArgument(const val<T>& operand) {
	return operand;
}
#endif

} // namespace detail

/// The value of type @p typeId that @p operation computes from the operands, each an `ExtensionValue` or a `val` of a
/// core type.
template <class Data, class First, class... P, class... Operands>
ExtensionValue<Data> extensionValue(uint8_t typeId, const Operation<void, First, P...>& operation,
                                    const Operands&... operands) {
	static_assert(std::is_pointer_v<First> && sizeof...(P) == sizeof...(Operands));
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		return ExtensionValue<Data>(tracing::traceExtOp(operation.opcode, typeId, {operands.state...}));
	}
#else
	(void) typeId;
#endif
	Data data {}; // (the fallback may write a part only: `Data` can have room for more lanes than the type)
	operation.fallback(static_cast<First>(static_cast<void*>(&data)), detail::rawArgument<P>(operands)...);
	return ExtensionValue<Data>(data);
}

/// The value of type @p typeId that a call of @p function computes, a function of the pointer convention that is not an
/// extension operation: one that may throw (13-nir-spec.md §5.11). The operands go through stack slots.
template <class Data, class First, class... P, class... Operands>
ExtensionValue<Data> extensionInvoke(uint8_t typeId, const FunctionAttributes& attributes,
                                     void (*function)(First, P...), const Operands&... operands) {
	static_assert(std::is_pointer_v<First> && sizeof...(P) == sizeof...(Operands));
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		const auto slot = detail::newSlot<Data>();
		invoke(attributes, function, val<First>(tracing::TypedValueRef(slot)), detail::addressArgument<P>(operands)...);
		return ExtensionValue<Data>(tracing::traceUnaryOp(tracing::LOAD, extensionType(typeId), slot));
	}
#else
	(void) typeId;
	(void) attributes;
#endif
	Data data {};
	function(static_cast<First>(static_cast<void*>(&data)), detail::rawArgument<P>(operands)...);
	return ExtensionValue<Data>(data);
}

/// An operation with a result of a core type, or with none.
template <class R, class... P, class... Operands>
auto extensionCall(const Operation<R, P...>& operation, const Operands&... operands) {
	static_assert(sizeof...(P) == sizeof...(Operands));
	if constexpr (std::is_void_v<R>) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			tracing::traceExtOp(operation.opcode, 0, {operands.state...});
			return;
		}
#endif
		operation.fallback(detail::rawArgument<P>(operands)...);
	} else {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			// the operation's result type has no signedness; the `val` has
			constexpr auto type = tracing::TypeResolver<R>::to_type();
			tracing::TypedValueRef ref =
			    tracing::traceExtOp(operation.opcode, extensionResultType(type), {operands.state...});
			ref.type = type;
			return val<R>(ref);
		}
#endif
		return val<R>(operation.fallback(detail::rawArgument<P>(operands)...));
	}
}

} // namespace nautilus::ext
