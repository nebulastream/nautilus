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
/// An operation has three ways to run, all with the native fallback the operation is registered with, a function of the
/// pointer convention `void f(Data* result, const Data* a, int64_t b, …)`:
///  - outside a trace the fallback is called on the values themselves;
///  - a tracer that records extension types (`tracing::tracesExtensionTypes`, the default one) records one instruction
///    of the operation's opcode, and its value is an SSA value of the extension type;
///  - for the 0.3 tracer, whose IR has only core types, every value has a stack slot, and the fallback is a traced
///  call.

namespace nautilus::ext {

/// A registered extension operation and its fallback.
template <class R, class... P>
struct Operation {
	uint16_t opcode;
	R (*fallback)(P...);
	/// What a traced call of the fallback states; nothing about memory by default, since its operands are in slots.
	FunctionAttributes attributes {ModRefInfo::ModRef, true, true};
};
template <class R, class... P>
Operation(uint16_t, R (*)(P...)) -> Operation<R, P...>;

namespace detail {

#ifdef ENABLE_TRACING
inline bool tracesOperations() {
	return tracing::inTracer() && tracing::tracesExtensionTypes();
}

/// A new stack slot of the function being traced.
template <class Data>
tracing::TypedValueRef newSlot() {
	return tracing::traceAlloca(sizeof(Data), alignof(Data));
}

template <class Data>
void copySlot(const tracing::TypedValueRef& to, const tracing::TypedValueRef& from) {
	nautilus::memcpy(val<void*>(to), val<void*>(from), val<size_t>(sizeof(Data)));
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
	/// A value of a trace: one of the extension type, or the address of its slot for the 0.3 tracer.
	explicit ExtensionValue(const tracing::TypedValueRef& ref) : state(ref) {
	}
	ExtensionValue(const ExtensionValue& other) : state(copyOf(other)), value(other.value) {
	}
	/// Copies, as the other val types do: the source can be assigned again, which must not change this value.
	ExtensionValue(ExtensionValue&& other) : state(copyOf(other)), value(other.value) {
	}
	/// Takes over @p temporary, the result of an operation, without recording a copy. The two share a reference, so
	/// nothing may be assigned to @p temporary after this: it has to be about to go out of scope.
	ExtensionValue(Adopt, ExtensionValue&& temporary)
	    : state(static_cast<const tracing::TypedValueRef&>(temporary.state)), value(temporary.value) {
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
		if (detail::tracesOperations()) {
			tracing::traceAssignment(state, other.state, static_cast<const tracing::TypedValueRef&>(state).type);
		} else if (tracing::inTracer()) {
			detail::copySlot<Data>(state, other.state);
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
			const val<Data*> pointer {tracing::TypedValueRef(slot)};
			if (detail::tracesOperations()) {
				tracing::traceBinaryOp(tracing::STORE, Type::v, slot, state);
			} else {
				detail::copySlot<Data>(slot, state);
			}
			return pointer;
		}
#endif
		return val<Data*>(const_cast<Data*>(&value));
	}

	/// The value of type @p typeId at @p pointer, which has to be aligned as `Data` is.
	static ExtensionValue at(uint8_t typeId, const val<Data*>& pointer) {
#ifdef ENABLE_TRACING
		if (detail::tracesOperations()) {
			return ExtensionValue(tracing::traceUnaryOp(tracing::LOAD, extensionType(typeId), pointer.state));
		}
		if (tracing::inTracer()) {
			const auto slot = detail::newSlot<Data>();
			ExtensionValue result(slot);
			detail::copySlot<Data>(slot, pointer.state);
			return result;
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

#ifdef ENABLE_TRACING
private:
	static tracing::TypedValueRefHolder copyOf(const ExtensionValue& other) {
		if (tracing::inTracer() && !tracing::tracesExtensionTypes()) {
			const auto slot = detail::newSlot<Data>();
			detail::copySlot<Data>(slot, other.state);
			return tracing::TypedValueRefHolder(slot);
		}
		return tracing::TypedValueRefHolder(tracing::traceCopy(other.state));
	}
#endif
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
val<P> slotArgument(const ExtensionValue<Data>& operand) {
	return val<P>(static_cast<const tracing::TypedValueRef&>(operand.state));
}
template <class P, class T>
const val<T>& slotArgument(const val<T>& operand) {
	return operand;
}
#endif

#ifdef ENABLE_TRACING
template <class P, class Data>
val<P> addressArgument(const ExtensionValue<Data>& operand) {
	return val<P>(static_cast<const tracing::TypedValueRef&>(operand.address().state));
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
	if (detail::tracesOperations()) {
		return ExtensionValue<Data>(tracing::traceExtOp(operation.opcode, typeId, {operands.state...}));
	}
	if (tracing::inTracer()) {
		const auto slot = detail::newSlot<Data>();
		ExtensionValue<Data> result(slot);
		invoke(operation.attributes, operation.fallback, detail::slotArgument<First>(result),
		       detail::slotArgument<P>(operands)...);
		return result;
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
		const ExtensionValue<Data> slot(detail::newSlot<Data>());
		if (detail::tracesOperations()) {
			invoke(attributes, function, detail::slotArgument<First>(slot), detail::addressArgument<P>(operands)...);
			return ExtensionValue<Data>(tracing::traceUnaryOp(tracing::LOAD, extensionType(typeId), slot.state));
		}
		invoke(attributes, function, detail::slotArgument<First>(slot), detail::slotArgument<P>(operands)...);
		return slot;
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
		if (detail::tracesOperations()) {
			tracing::traceExtOp(operation.opcode, 0, {operands.state...});
			return;
		}
		if (tracing::inTracer()) {
			invoke(operation.attributes, operation.fallback, detail::slotArgument<P>(operands)...);
			return;
		}
#endif
		operation.fallback(detail::rawArgument<P>(operands)...);
	} else {
#ifdef ENABLE_TRACING
		if (detail::tracesOperations()) {
			// the operation's result type has no signedness; the `val` has
			constexpr auto type = tracing::TypeResolver<R>::to_type();
			tracing::TypedValueRef ref =
			    tracing::traceExtOp(operation.opcode, extensionResultType(type), {operands.state...});
			ref.type = type;
			return val<R>(ref);
		}
		if (tracing::inTracer()) {
			return val<R>(invoke(operation.attributes, operation.fallback, detail::slotArgument<P>(operands)...));
		}
#endif
		return val<R>(operation.fallback(detail::rawArgument<P>(operands)...));
	}
}

} // namespace nautilus::ext
