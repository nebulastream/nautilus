#pragma once

#include "nautilus/tracing/Types.hpp"

#ifdef ENABLE_TRACING
#include "nautilus/tracing/TypedValueRef.hpp"
#endif

namespace nautilus {

/// Opaque identity of a `val<T>` type: every distinct T has another one.
using TypeId = const void*;

namespace detail {
/// Each instantiation has an address of its own, the same in every translation unit.
template <typename T>
inline const char type_id_tag = 0;
} // namespace detail

/// Returns the unique TypeId for a given type T.
template <typename T>
constexpr TypeId typeIdOf() {
	return &detail::type_id_tag<T>;
}

/// The questions that every `val<T>` answers about its type. @p Val derives from this class and has `getType()`, and
/// `state` if it does not define `getState()` itself.
///
/// It has neither data nor virtual functions, so it takes no space in the val. It is a template for that reason too:
/// two vals in one object could not share the address of a common empty base class. To treat vals of several types
/// alike at run time, see any_val.hpp.
template <typename Val>
class val_queries {
public:
	/// Returns the unique TypeId for the concrete val<T> type.
	[[nodiscard]] static constexpr TypeId getTypeId() {
		return typeIdOf<Val>();
	}

	/// Checks if this value has the given runtime type.
	[[nodiscard]] constexpr bool isType(Type t) const {
		return self().getType() == t;
	}

	/// Returns true if this value is a boolean.
	[[nodiscard]] constexpr bool isBool() const {
		return isType(Type::b);
	}

	/// Returns true if this value is a signed or unsigned integer.
	[[nodiscard]] constexpr bool isInteger() const {
		return nautilus::isInteger(self().getType());
	}

	/// Returns true if this value is a floating-point type (f32 or f64).
	[[nodiscard]] constexpr bool isFloat() const {
		return nautilus::isFloat(self().getType());
	}

	/// Returns true if this value is a pointer type.
	[[nodiscard]] constexpr bool isPointer() const {
		return isType(Type::ptr);
	}

	/// Returns the bit width of this value's type (-1 for void).
	[[nodiscard]] constexpr int8_t getBitWidth() const {
		return nautilus::getBitWith(self().getType());
	}

#ifdef ENABLE_TRACING
	/// Returns the tracing state reference for this value.
	[[nodiscard]] tracing::TypedValueRef getState() const {
		return self().state;
	}
#endif

private:
	constexpr const Val& self() const {
		return static_cast<const Val&>(*this);
	}
};

} // namespace nautilus
