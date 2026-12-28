#pragma once

#include "nautilus/val_concepts.hpp"
#include "nautilus/val_queries.hpp"
#include <cassert>
#include <concepts>
#include <memory>
#include <type_traits>
#include <utility>

/// Vals of several types behind one: `val_view` refers to any `val<T>`, `any_val` owns one. The type is recovered as in
/// LLVM:
///
/// ```cpp
/// std::vector<any_val> row;
/// row.emplace_back(std::in_place_type<val<int32_t>>, 3);
/// row.emplace_back(std::in_place_type<val<double>>, 0.5);
///
/// if (isa<val<int32_t>>(row[0])) { ... }
/// if (auto* number = dyn_cast<val<double>>(row[1])) { *number += 1; } // null if it is of another type
/// auto& integer = cast<val<int32_t>>(row[0]);                         // asserts the type
/// ```
///
/// A `val<T>` itself carries nothing for this: both of these hold a pointer to the functions of its type.

namespace nautilus {

namespace detail {

/// What can be done with a val of an unknown type.
struct ValOperations {
	TypeId typeId;
	Type (*getType)(const void* value);
#ifdef ENABLE_TRACING
	tracing::TypedValueRef (*getState)(const void* value);
#endif
	void (*destroy)(void* value) noexcept;
};

template <typename Val>
inline constexpr ValOperations valOperations {
    typeIdOf<Val>(),
    [](const void* value) -> Type { return static_cast<const Val*>(value)->getType(); },
#ifdef ENABLE_TRACING
    [](const void* value) -> tracing::TypedValueRef { return static_cast<const Val*>(value)->getState(); },
#endif
    [](void* value) noexcept { delete static_cast<Val*>(value); },
};

template <typename Val>
concept erasable_val = is_val_type<Val> && std::derived_from<Val, val_queries<Val>>;

} // namespace detail

/// A reference to a val of any type, to read it: two pointers, passed by value. The val has to outlive it.
class val_view : public val_queries<val_view> {
public:
	template <detail::erasable_val Val>
	val_view(const Val& value) noexcept : value(std::addressof(value)), operations(&detail::valOperations<Val>) {
	}

	/// The TypeId of the val.
	[[nodiscard]] TypeId getTypeId() const {
		return operations->typeId;
	}

	[[nodiscard]] Type getType() const {
		return operations->getType(value);
	}

#ifdef ENABLE_TRACING
	[[nodiscard]] tracing::TypedValueRef getState() const {
		return operations->getState(value);
	}
#endif

private:
	friend class any_val;
	template <typename Val>
	friend const Val& cast(val_view view);

	val_view(const void* value, const detail::ValOperations* operations) noexcept
	    : value(value), operations(operations) {
	}

	const void* value;
	const detail::ValOperations* operations;
};

/// Owns a val of any type, on the heap. It moves without touching the val, so moving it records nothing in a trace; it
/// is empty afterwards.
class any_val : public val_queries<any_val> {
public:
	/// Constructs a @p Val from @p arguments.
	template <detail::erasable_val Val, typename... Arguments>
	    requires std::constructible_from<Val, Arguments...>
	explicit any_val(std::in_place_type_t<Val>, Arguments&&... arguments)
	    : value(new Val(std::forward<Arguments>(arguments)...)), operations(&detail::valOperations<Val>) {
	}

	/// Owns a copy of @p value.
	template <detail::erasable_val Val>
	explicit any_val(const Val& value) : any_val(std::in_place_type<Val>, value) {
	}

	any_val(any_val&& other) noexcept : value(std::exchange(other.value, nullptr)), operations(other.operations) {
	}

	any_val& operator=(any_val&& other) noexcept {
		any_val old(std::move(other));
		std::swap(value, old.value);
		std::swap(operations, old.operations);
		return *this;
	}

	~any_val() {
		if (value != nullptr) {
			operations->destroy(value);
		}
	}

	[[nodiscard]] bool hasValue() const {
		return value != nullptr;
	}

	operator val_view() const {
		assert(hasValue() && "the val was moved to another any_val");
		return {value, operations};
	}

	[[nodiscard]] TypeId getTypeId() const {
		return val_view(*this).getTypeId();
	}

	[[nodiscard]] Type getType() const {
		return val_view(*this).getType();
	}

#ifdef ENABLE_TRACING
	[[nodiscard]] tracing::TypedValueRef getState() const {
		return val_view(*this).getState();
	}
#endif

private:
	void* value;
	const detail::ValOperations* operations;
};

/// Whether @p view is of a @p Val. Every distinct `val<T>` is told apart, also those of one Type like `val<int32_t*>`
/// and `val<double*>`.
template <typename Val>
[[nodiscard]] bool isa(val_view view) {
	return view.getTypeId() == typeIdOf<Val>();
}

/// The val behind @p view, which has to be a @p Val: a debug build asserts it.
template <typename Val>
[[nodiscard]] const Val& cast(val_view view) {
	assert(isa<Val>(view) && "cast<> type mismatch");
	return *static_cast<const Val*>(view.value);
}

/// The val that @p value owns, to change it too.
template <typename Val>
[[nodiscard]] Val& cast(any_val& value) {
	return const_cast<Val&>(cast<Val>(static_cast<val_view>(value)));
}

/// The val behind @p view, or null if it is not a @p Val.
template <typename Val>
[[nodiscard]] const Val* dyn_cast(val_view view) {
	return isa<Val>(view) ? &cast<Val>(view) : nullptr;
}

template <typename Val>
[[nodiscard]] Val* dyn_cast(any_val& value) {
	return isa<Val>(value) ? &cast<Val>(value) : nullptr;
}

} // namespace nautilus
