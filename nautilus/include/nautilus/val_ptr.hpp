
#pragma once

#include "nautilus/static.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/tracing/TypedValueRef.hpp"
#include "nautilus/tracing/Types.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_base.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_enum.hpp"
#include <cstdint>
#include <type_traits>
#include <utility>

namespace nautilus {

namespace details {

/// Whether `element OP operand` converts the operand to the type of the element and computes in it (for the operand of
/// a `val<Element&>`, a value of type @p Operand or a val of it). Otherwise the operand has to keep its type: converted
/// to the element's, 1.5 would become 1 and 300 would become 44. Operands that are not arithmetic values (pointers,
/// classes with a conversion operator) are always converted.
template <typename Element, typename Operand>
consteval bool converts_to_element() {
	using Raw = literal_raw_t<Operand>;
	if constexpr (!std::is_arithmetic_v<Element> || !(std::is_arithmetic_v<Raw> || std::is_enum_v<Raw>) ) {
		return true;
	} else {
		return std::is_same_v<Raw, Element> ||
		       std::is_same_v<decltype(std::declval<Element>() + +std::declval<Raw>()), Element>;
	}
}

/// The arithmetic value of an operand that keeps its type: the one a static_val holds, or the promoted one of an enum.
template <typename Operand>
constexpr auto element_operand(const Operand& operand) {
	using Raw = literal_raw_t<Operand>;
	if constexpr (std::is_enum_v<Raw>) {
		return +operand;
	} else {
		return static_cast<Raw>(operand);
	}
}

/// The pointer cast of Nautilus' own temporaries: the result shares the reference of @p pointer, so neither of them may
/// be assigned to while the result is alive. The conversion operators of val<T*> copy it instead.
template <typename To, typename From>
val<To> aliasingPointerCast(const val<From>& pointer) {
	const auto raw = (To) RawValueResolver<From>::getRawValue(pointer);
#ifdef ENABLE_TRACING
	return val<To>(raw, pointer.state);
#else
	return val<To>(raw);
#endif
}

} // namespace details

template <is_nautilus_ref ValueType>
class val<ValueType> : public val_base {
public:
	using baseType = std::remove_cvref_t<ValueType>;
	using ref_less_type = std::remove_reference_t<ValueType>;
	using ptrType = ref_less_type*;

	[[nodiscard]] Type getType() const override {
		return tracing::TypeResolver<baseType>::to_type();
	}

	[[nodiscard]] TypeId getTypeId() const override {
		return typeIdOf<val<ValueType>>();
	}

#ifdef ENABLE_TRACING
	[[nodiscard]] tracing::TypedValueRef getState() const override {
		return state;
	}

	const tracing::TypedValueRefHolder state;
#endif
#ifdef ENABLE_TRACING
	val(ValueType ref) : state(tracing::TypedValueRef()), ptr(&ref) {
	}
	val(ValueType ref, tracing::TypedValueRef TypedValueRef) : state(TypedValueRef), ptr(&ref) {
	}
	// A pointer the caller may still assign to is copied: sharing its reference would make this one follow that
	// assignment. A pointer passed as an rvalue is adopted instead, reference and all. Nautilus only does that with
	// a pointer it computed for this reference and drops right away (see operator[] and get()), since a moved-from
	// val may be assigned to again.
	val(const val<ptrType>& ptr, tracing::TypedValueRef ref) : state(ref), ptr(ptr) {
	}
	val(val<ptrType>&& ptr, tracing::TypedValueRef ref)
	    : state(ref), ptr(details::RawValueResolver<ptrType>::getRawValue(ptr), ptr.state) {
	}
#else
	val(ValueType ref) : ptr(&ref) {
	}
	val(const val<ptrType>& ptr) : ptr(ptr) {
	}
	val(val<ptrType>&& ptr) : ptr(details::RawValueResolver<ptrType>::getRawValue(ptr)) {
	}
#endif
	operator val<baseType>() const {
		// load
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto& ref = tracing::traceUnaryOp(tracing::LOAD, tracing::TypeResolver<ValueType>::to_type(), ptr.state);
			return val<baseType>(ref);
		}
#endif
		auto rawPtr =
		    details::RawValueResolver<typename std::remove_cvref_t<decltype((ptr))>::raw_type>::getRawValue(ptr);
		return val<baseType>(*rawPtr);
	}

	/// The element, arithmetic or an enum, converted to another arithmetic type, `val<float>(ints[i])`: a load and a
	/// cast.
	template <class T>
	    requires(std::is_arithmetic_v<T> && (std::is_arithmetic_v<baseType> || std::is_enum_v<baseType>) &&
	             !std::is_same_v<T, baseType>)
	explicit operator val<T>() const {
		return static_cast<val<T>>(static_cast<val<baseType>>(*this));
	}

	val(const val&) = default;
	val(val&&) = default;

	/// `a[i] = b[i]` copies the element, as for a C++ reference: it does not make this one refer to the other.
	void operator=(const val& other) {
		*this = static_cast<val<baseType>>(other);
	}

	/// Stores @p value. Taken by reference: storing reads the value, it never needs a copy of it.
	void operator=(const val<baseType>& value) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			tracing::traceBinaryOp(tracing::STORE, Type::v, ptr.state, value.state);
			return;
		}
#endif
		auto rawPtr =
		    details::RawValueResolver<typename std::remove_cvref_t<decltype((ptr))>::raw_type>::getRawValue(ptr);
		*rawPtr = details::RawValueResolver<baseType>::getRawValue(value);
	}

	template <class T>
	    requires std::is_convertible_v<T, baseType>
	void operator=(val<T> other) {
		*this = val<baseType> {other};
	}

	template <class T>
	    requires std::is_convertible_v<T, baseType>
	void operator=(T other) {
		if constexpr (tracing::same_nautilus_type<T, baseType>::value) {
			*this = val<baseType> {other};
		} else {
			*this = val<baseType> {val<T> {other}};
		}
	}

	// The operators convert as those of C++: `ints[i] /= 1.5` divides doubles and converts the quotient, and
	// `bytes[i] < 300` compares ints. An operand is converted to baseType first only where that is what C++ does
	// (see converts_to_element). The val<T> operands below are taken by const reference, so an operand that is already
	// a val is not copied. A val<U&> operand is still taken by value.
#define BINARY_AND_ASSIGN_OPERATOR(OP)                                                                                 \
	template <class T>                                                                                                 \
	    requires std::is_convertible_v<T, baseType>                                                                    \
	void operator OP## = (T other) noexcept {                                                                          \
		if constexpr (details::converts_to_element<baseType, T>()) {                                                   \
			*this OP## = val<baseType>(other);                                                                         \
		} else {                                                                                                       \
			*this = *this OP other;                                                                                    \
		}                                                                                                              \
	}                                                                                                                  \
	template <class T>                                                                                                 \
	    requires(std::is_convertible_v<T, baseType> && !std::is_reference_v<T>)                                        \
	void operator OP## = (const val<T>& other) noexcept {                                                              \
		if constexpr (!std::is_same_v<T, baseType> && details::converts_to_element<baseType, T>()) {                   \
			*this = *this OP val<baseType> {other};                                                                    \
		} else {                                                                                                       \
			*this = *this OP other;                                                                                    \
		}                                                                                                              \
	}                                                                                                                  \
	template <class T>                                                                                                 \
	    requires(std::is_convertible_v<T, baseType> && std::is_reference_v<T>)                                         \
	void operator OP## = (val<T> other) noexcept {                                                                     \
		*this OP## = val<std::remove_cvref_t<T>> {other};                                                              \
	}                                                                                                                  \
                                                                                                                       \
	template <class T>                                                                                                 \
	    requires std::is_convertible_v<T, baseType>                                                                    \
	auto operator OP(T other) {                                                                                        \
		if constexpr (details::converts_to_element<baseType, T>()) {                                                   \
			return *this OP val<baseType>(other);                                                                      \
		} else {                                                                                                       \
			val<baseType> ourVal {*this};                                                                              \
			return ourVal OP details::element_operand(other);                                                          \
		}                                                                                                              \
	}                                                                                                                  \
	template <class T>                                                                                                 \
	    requires(std::is_convertible_v<T, baseType> && !std::is_reference_v<T>)                                        \
	auto operator OP(const val<T>& other) {                                                                            \
		val<baseType> ourVal {*this};                                                                                  \
		return ourVal OP other;                                                                                        \
	}                                                                                                                  \
	template <class T>                                                                                                 \
	    requires(std::is_convertible_v<T, baseType> && std::is_reference_v<T>)                                         \
	auto operator OP(val<T> other) {                                                                                   \
		val<baseType> ourVal {*this};                                                                                  \
		return ourVal OP other;                                                                                        \
	}

	BINARY_AND_ASSIGN_OPERATOR(+)
	BINARY_AND_ASSIGN_OPERATOR(-)
	BINARY_AND_ASSIGN_OPERATOR(*)
	BINARY_AND_ASSIGN_OPERATOR(/)
	BINARY_AND_ASSIGN_OPERATOR(%)
	BINARY_AND_ASSIGN_OPERATOR(|)
	BINARY_AND_ASSIGN_OPERATOR(&)
	BINARY_AND_ASSIGN_OPERATOR(^)

#define BINARY_COMPARISON_OPERATOR(OP)                                                                                 \
	template <class T>                                                                                                 \
	    requires std::is_convertible_v<T, baseType>                                                                    \
	val<bool> operator OP(T other) {                                                                                   \
		if constexpr (details::converts_to_element<baseType, T>()) {                                                   \
			return *this OP val<baseType>(other);                                                                      \
		} else {                                                                                                       \
			val<baseType> ourVal {*this};                                                                              \
			return ourVal OP details::element_operand(other);                                                          \
		}                                                                                                              \
	}                                                                                                                  \
	template <class T>                                                                                                 \
	    requires(std::is_convertible_v<T, baseType> && !std::is_reference_v<T>)                                        \
	val<bool> operator OP(const val<T>& other) {                                                                       \
		val<baseType> ourVal {*this};                                                                                  \
		return ourVal OP other;                                                                                        \
	}                                                                                                                  \
	template <class T>                                                                                                 \
	    requires(std::is_convertible_v<T, baseType> && std::is_reference_v<T>)                                         \
	val<bool> operator OP(val<T> other) {                                                                              \
		val<baseType> ourVal {*this};                                                                                  \
		return ourVal OP other;                                                                                        \
	}

	BINARY_COMPARISON_OPERATOR(<)
	BINARY_COMPARISON_OPERATOR(>)
	BINARY_COMPARISON_OPERATOR(<=)
	BINARY_COMPARISON_OPERATOR(>=)
	BINARY_COMPARISON_OPERATOR(==)
	BINARY_COMPARISON_OPERATOR(!=)

private:
	val<ptrType> ptr;
	friend val<ptrType>;
};

template <typename T>
struct is_static_val_type : std::false_type {};

template <typename T>
struct is_static_val_type<static_val<T>> : std::true_type {};

template <typename T>
concept is_static_val = is_static_val_type<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_integral_ref_val_type : std::false_type {};

template <typename T>
struct is_integral_ref_val_type<val<T&>> : std::bool_constant<std::is_integral_v<std::remove_cv_t<T>>> {};

template <typename T>
concept is_integral_ref_val = is_integral_ref_val_type<std::remove_cvref_t<T>>::value;

/// Types a pointer can be offset by: like the built-in operators, only integral values and unscoped enums.
template <typename T>
concept ptr_offset = is_integral<T> || is_integral_val<std::remove_cvref_t<T>> || is_static_val<T> ||
                     is_integral_ref_val<T> || details::unscoped_enum_operand<T>;

namespace details {
template <is_ptr ValueType, is_integral_val IndexType>
val<ValueType> ptrAdd(const val<ValueType>& left, const IndexType& offset);
template <is_ptr ValueType>
val<ValueType> ptrAddStatic(const val<ValueType>& left, size_t count);
} // namespace details

template <is_ptr ValuePtrType>
class base_ptr_val : public val_base {
public:
	using ValType = std::remove_pointer_t<ValuePtrType>;
	using raw_no_qualifiers = std::remove_cv_t<ValType>;
	using raw_type = ValuePtrType;
	using pointer_type = ValuePtrType;

#ifdef ENABLE_TRACING
	base_ptr_val() : state(tracing::traceConstant<void*>(nullptr)), value() {
	}
	base_ptr_val(ValuePtrType ptr) : state(tracing::traceConstant((void*) ptr)), value(ptr) {
	}
	base_ptr_val(ValuePtrType ptr, tracing::TypedValueRef tc) : state(tc), value(ptr) {
	}
	base_ptr_val(ValuePtrType ptr, tracing::TypedValueRefHolder tc) : state(std::move(tc)), value(ptr) {
	}

	base_ptr_val(tracing::TypedValueRef ref) : state(ref), value(nullptr) {
	}
#else
	base_ptr_val(ValuePtrType ptr) : value(ptr) {
	}
	base_ptr_val() : value() {
	}
#endif

	// Intentionally no implicit `operator bool()`. Converting a pointer to a native
	// bool materializes the null test into a control-flow branch (traceBool) that can
	// be split from the dereference it guards -- in particular across loop back-edges
	// where the pointer is reassigned -- leaving an unchecked load that LLVM assumes
	// non-null and miscompiles at -O3. Use explicit `== nullptr` / `!= nullptr`, which
	// stay symbolic `val<bool>` data values feeding a single condition branch.

	/// Conversion from pointer to arithmetic type (ptr→int, ptr→float).
	/// Treats the pointer value as a uintptr_t and casts to the target type.
	/// Explicit, like the reinterpret_cast it models: an implicit conversion would let pointers silently
	/// take part in integer arithmetic and comparisons.
	template <typename OtherType>
	    requires(is_arithmetic<OtherType> && !std::is_same_v<OtherType, bool>)
	explicit operator val<OtherType>() const {
		if SHOULD_TRACE () {
#ifdef ENABLE_TRACING
			auto resultRef = tracing::traceUnaryOp(tracing::CAST, tracing::TypeResolver<OtherType>::to_type(), state);
			return val<OtherType>(resultRef);
#endif
		}
		return val<OtherType>(static_cast<OtherType>(reinterpret_cast<uintptr_t>(value)));
	}

	[[nodiscard]] Type getType() const override {
		return Type::ptr;
	}

	[[nodiscard]] TypeId getTypeId() const override {
		return typeIdOf<val<ValuePtrType>>();
	}

#ifdef ENABLE_TRACING
	[[nodiscard]] tracing::TypedValueRef getState() const override {
		return state;
	}

	const tracing::TypedValueRefHolder state;
#endif

protected:
	template <typename ValueType>
	    requires std::is_pointer_v<ValueType>
	friend val<bool> inline operator==(const val<ValueType>& left, const val<ValueType>& right);
	template <typename ValueType>
	    requires std::is_pointer_v<ValueType>
	friend val<bool> inline operator==(const val<ValueType>& left, std::nullptr_t);
	template <typename ValueType>
	    requires std::is_pointer_v<ValueType>
	friend val<bool> inline operator==(std::nullptr_t, const val<ValueType>& right);
	template <typename ValueType>
	    requires std::is_pointer_v<ValueType>
	friend val<bool> inline operator<=(const val<ValueType>& left, const val<ValueType>& right);
	template <typename ValueType>
	    requires std::is_pointer_v<ValueType>
	friend val<bool> inline operator<(const val<ValueType>& left, const val<ValueType>& right);
	template <typename ValueType>
	    requires std::is_pointer_v<ValueType>
	friend val<bool> inline operator>(const val<ValueType>& left, const val<ValueType>& right);
	template <typename ValueType>
	    requires std::is_pointer_v<ValueType>
	friend val<bool> inline operator>=(const val<ValueType>& left, const val<ValueType>& right);
	template <typename ValueType>
	    requires std::is_pointer_v<ValueType>
	friend val<bool> inline operator!=(const val<ValueType>& left, const val<ValueType>& right);
	template <is_ptr ValueType, is_integral_val IndexType>
	friend val<ValueType> inline details::ptrAdd(const val<ValueType>& left, const IndexType& offset);
	template <is_ptr ValueType>
	friend val<ValueType> inline details::ptrAddStatic(const val<ValueType>& left, size_t count);

	friend details::RawValueResolver<ValuePtrType>;
	friend val<ValType>;
	ValuePtrType value;
};

template <typename T, typename F>
std::size_t field_offset(F T::* pm) {
	alignas(T) std::byte storage[sizeof(T)] {};
	T* obj = std::launder(reinterpret_cast<T*>(storage));                       // ← reinterpret_cast: not constexpr
	return reinterpret_cast<char*>(&(obj->*pm)) - reinterpret_cast<char*>(obj); // ← same
}

template <is_ptr ValuePtrType>
class val<ValuePtrType> : public base_ptr_val<ValuePtrType> {

public:
	using base_ptr_val<ValuePtrType>::base_ptr_val;
	using ValType = typename base_ptr_val<ValuePtrType>::ValType;

	template <typename F, typename T = ValType>
	    requires std::is_class_v<T>
	auto get(F T::* pm) {
		auto offset = field_offset(pm);
		const val<uint8_t*> bytePtr = details::aliasingPointerCast<uint8_t*>(*this);
		val<uint8_t*> fieldBytePtr = bytePtr + offset;
		val<F*> fieldPtr = details::aliasingPointerCast<F*>(fieldBytePtr);
#ifdef ENABLE_TRACING
		tracing::TypedValueRef fieldState = fieldPtr.state;
		return val<F&>(std::move(fieldPtr), fieldState);
#else
		return val<F&>(std::move(fieldPtr));
#endif
	}

	template <typename F, typename T = ValType>
	    requires std::is_class_v<T>
	void set(F T::* pm, const val<F>& value) {
		storeField(pm, value);
	}

	template <typename F, typename T = ValType>
	    requires std::is_class_v<T>
	void set(F T::* pm, F value) {
		storeField(pm, val<F> {value});
	}

#ifdef ENABLE_TRACING
	val(const val<ValuePtrType>& otherValue)
	    : base_ptr_val<ValuePtrType>(otherValue.value, tracing::traceCopy(otherValue.state)) {
	}
#else
	val(const val<ValuePtrType>& otherValue) : base_ptr_val<ValuePtrType>(otherValue.value) {
	}
#endif

	val<ValuePtrType>& operator=(const val<ValuePtrType>& other) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			tracing::traceAssignment(this->state, other.state, tracing::TypeResolver<ValuePtrType>::to_type());
		}
#endif
		this->value = other.value;
		return *this;
	}

	val<ValType&> operator*() const
	    requires is_arithmetic<ValType> || is_ptr<ValType> || is_enum<ValType>
	{
#ifdef ENABLE_TRACING
		return val<ValType&>(*this, this->state);
#else
		return val<ValType&>(*this);
#endif
	}

	template <ptr_offset IndexType>
	val<ValType&> operator[](IndexType&& index) const
	    requires is_arithmetic<ValType> || is_ptr<ValType> || is_enum<ValType>
	{
		auto valuePtr = (*this) + std::forward<IndexType>(index);
#ifdef ENABLE_TRACING
		return val<ValType&>(std::move(valuePtr), this->state);
#else
		return val<ValType&>(std::move(valuePtr));
#endif
	}

	template <typename OtherType>
	    requires std::is_pointer_v<OtherType>
	explicit(!std::is_convertible_v<ValuePtrType, OtherType>) operator val<OtherType>() const {
		// ptr cast
#ifdef ENABLE_TRACING
		// a copy: the result and this pointer can be assigned to independently, so they must not share a reference
		return val<OtherType>((OtherType) this->value, tracing::traceCopy(this->state));
#else
		return val<OtherType>((OtherType) this->value);
#endif
	}

	template <typename OtherType>
	    requires std::is_pointer_v<OtherType>
	explicit(!std::is_convertible_v<ValuePtrType, OtherType>) operator val<const OtherType>() const {
		// ptr cast
#ifdef ENABLE_TRACING
		// a copy: the result and this pointer can be assigned to independently, so they must not share a reference
		return val<OtherType>((OtherType) this->value, tracing::traceCopy(this->state));
#else
		return val<OtherType>((OtherType) this->value);
#endif
	}

	/// Conversion from pointer to arithmetic type (ptr→int, ptr→float).
	template <typename OtherType>
	    requires(is_arithmetic<OtherType> && !std::is_same_v<OtherType, bool>)
	explicit operator val<OtherType>() const {
		if SHOULD_TRACE () {
#ifdef ENABLE_TRACING
			auto resultRef =
			    tracing::traceUnaryOp(tracing::CAST, tracing::TypeResolver<OtherType>::to_type(), this->state);
			return val<OtherType>(resultRef);
#endif
		}
		return val<OtherType>(static_cast<OtherType>(reinterpret_cast<uintptr_t>(this->value)));
	}

	// Intentionally no implicit `operator bool()`. Converting a pointer to a native
	// bool materializes the null test into a control-flow branch (traceBool) that can
	// be split from the dereference it guards -- in particular across loop back-edges
	// where the pointer is reassigned -- leaving an unchecked load that LLVM assumes
	// non-null and miscompiles at -O3. Use explicit `== nullptr` / `!= nullptr`, which
	// stay symbolic `val<bool>` data values feeding a single condition branch.

	template <ptr_offset IndexType>
	val<ValuePtrType>& operator+=(IndexType&& offset) {
		*this = *this + std::forward<IndexType>(offset);
		return *this;
	}

	template <ptr_offset IndexType>
	val<ValuePtrType>& operator-=(IndexType&& offset) {
		*this = *this - std::forward<IndexType>(offset);
		return *this;
	}

	val<ValuePtrType>& operator++() {
		*this += static_cast<int32_t>(1);
		return *this;
	}

	val<ValuePtrType>& operator--() {
		*this -= static_cast<int32_t>(1);
		return *this;
	}

	val<ValuePtrType> operator++(int) {
		val<ValuePtrType> old = *this;
		++*this;
		return old;
	}

	val<ValuePtrType> operator--(int) {
		val<ValuePtrType> old = *this;
		--*this;
		return old;
	}

	val<ValuePtrType> operator+() const {
		return *this;
	}

private:
	/// Stores @p value into a field. Unlike the reference get() returns, the one made here dies before anything can
	/// assign to this pointer, so a field at offset 0 is addressed through this pointer's own value, not a copy.
	template <typename F, typename T>
	void storeField(F T::* pm, const val<F>& value) {
		if (field_offset(pm) != 0) {
			val<F&> field = get(pm);
			field = value;
			return;
		}
		val<F*> fieldPtr = details::aliasingPointerCast<F*>(*this);
#ifdef ENABLE_TRACING
		tracing::TypedValueRef fieldState = fieldPtr.state;
		val<F&> field(std::move(fieldPtr), fieldState);
#else
		val<F&> field(std::move(fieldPtr));
#endif
		field = value;
	}
};

template <is_void_ptr ValuePtrType>
class val<ValuePtrType> : public base_ptr_val<ValuePtrType> {
public:
	using base_ptr_val<ValuePtrType>::base_ptr_val;

#ifdef ENABLE_TRACING
	val(const val<ValuePtrType>& otherValue)
	    : base_ptr_val<ValuePtrType>(otherValue.value, tracing::traceCopy(otherValue.state)) {
	}
#else
	val(const val<ValuePtrType>& otherValue) : base_ptr_val<ValuePtrType>(otherValue.value) {
	}
#endif

	val<ValuePtrType>& operator=(const val<ValuePtrType>& other) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			tracing::traceAssignment(this->state, other.state, tracing::TypeResolver<ValuePtrType>::to_type());
		}
#endif
		this->value = other.value;
		return *this;
	}

	/// Pointer casts are implicit only where the raw pointer conversion is (T* -> const T*, T* -> void*,
	/// Derived* -> Base*); every other cast has to be spelled out, e.g. static_cast<val<U*>>(ptr).
	template <typename OtherType>
	    requires std::is_pointer_v<OtherType>
	explicit(!std::is_convertible_v<ValuePtrType, OtherType>) operator val<OtherType>() const {
		// ptr cast
#ifdef ENABLE_TRACING
		// a copy: the result and this pointer can be assigned to independently, so they must not share a reference
		return val<OtherType>((OtherType) this->value, tracing::traceCopy(this->state));
#else
		return val<OtherType>((OtherType) this->value);
#endif
	}

	/// Conversion from pointer to arithmetic type (ptr→int, ptr→float).
	template <typename OtherType>
	    requires(is_arithmetic<OtherType> && !std::is_same_v<OtherType, bool>)
	explicit operator val<OtherType>() const {
		if SHOULD_TRACE () {
#ifdef ENABLE_TRACING
			auto resultRef =
			    tracing::traceUnaryOp(tracing::CAST, tracing::TypeResolver<OtherType>::to_type(), this->state);
			return val<OtherType>(resultRef);
#endif
		}
		return val<OtherType>(static_cast<OtherType>(reinterpret_cast<uintptr_t>(this->value)));
	}

	// Intentionally no implicit `operator bool()`. Converting a pointer to a native
	// bool materializes the null test into a control-flow branch (traceBool) that can
	// be split from the dereference it guards -- in particular across loop back-edges
	// where the pointer is reassigned -- leaving an unchecked load that LLVM assumes
	// non-null and miscompiles at -O3. Use explicit `== nullptr` / `!= nullptr`, which
	// stay symbolic `val<bool>` data values feeding a single condition branch.

	val<ValuePtrType> operator+() const {
		return *this;
	}
};

namespace details {
/// Core of all pointer arithmetic with a traced offset: advances `left` by `offset` elements.
/// Both operands are read in place, so neither is copied.
template <is_ptr ValueType, is_integral_val IndexType>
val<ValueType> inline ptrAdd(const val<ValueType>& left, const IndexType& offset) {
	constexpr size_t elementSize = sizeof(std::remove_pointer_t<ValueType>);
#ifdef ENABLE_TRACING
	if constexpr (elementSize == 1) {
		// On a byte pointer the offset already is the byte offset: trace only its conversion to size_t, if any,
		// instead of a multiplication by a traced 1.
		if (tracing::inTracer() && tracing::foldsStaticConstants()) {
			auto&& offsetBytes = cast_value<const IndexType&, size_t>(offset);
			auto tc = tracing::traceBinaryOp(tracing::ADD, tracing::TypeResolver<ValueType>::to_type(), left.state,
			                                 offsetBytes.state);
			return val<ValueType>(tc);
		}
	}
#endif
	auto offsetBytes = offset * elementSize;
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		auto tc = tracing::traceBinaryOp(tracing::ADD, tracing::TypeResolver<ValueType>::to_type(), left.state,
		                                 offsetBytes.state);
		return val<ValueType>(tc);
	}
#endif
	// the offset is an unsigned byte count that wraps for a negative element count: add it as an integer, since
	// advancing a pointer by an unsigned value that wraps is undefined behavior
	auto newPtr = (ValueType) (reinterpret_cast<uint8_t*>(
	    reinterpret_cast<uintptr_t>(left.value) +
	    static_cast<uintptr_t>(
	        details::RawValueResolver<typename std::remove_cvref_t<decltype((offsetBytes))>::raw_type>::getRawValue(
	            offsetBytes))));
	return val<ValueType>(newPtr);
}

/// Pointer arithmetic with an offset C++ already knows (a raw integral, bool or static_val), given as an element
/// count converted to size_t. The byte offset is computed in C++, in size_t, so a negative count wraps exactly like
/// the traced ui64 multiplication would: `ptr + n` traces one CONST and the ADD, and `ptr + 0` a copy of `ptr`.
/// The copy is what keeps `ptr + 0` a fresh value: the result may be assigned to, and that must not reassign `ptr`.
template <is_ptr ValueType>
val<ValueType> inline ptrAddStatic(const val<ValueType>& left, size_t count) {
	const size_t offsetBytes = count * sizeof(std::remove_pointer_t<ValueType>);
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		if (!tracing::foldsStaticConstants()) {
			return ptrAdd(left, val<size_t>(count));
		}
		if (offsetBytes == 0) {
			tracing::noteExplicitCopy();
			return val<ValueType>(left.value, tracing::traceCopy(left.state));
		}
		auto offsetRef = tracing::traceConstant(offsetBytes);
		auto tc =
		    tracing::traceBinaryOp(tracing::ADD, tracing::TypeResolver<ValueType>::to_type(), left.state, offsetRef);
		return val<ValueType>(tc);
	}
#endif
	// offsetBytes wraps for a negative count; see ptrAdd
	return val<ValueType>(
	    (ValueType) reinterpret_cast<uint8_t*>(reinterpret_cast<uintptr_t>(left.value) + offsetBytes));
}

/// Element count of an offset C++ already knows, converted to size_t like the built-in pointer operators convert it
/// to ptrdiff_t (sign-extended for signed types, zero-extended for unsigned ones).
template <typename IndexType>
size_t inline staticElementCount(const IndexType& offset) {
	if constexpr (is_static_val<IndexType>) {
		return static_cast<size_t>(static_cast<typename IndexType::raw_type>(offset));
	} else {
		return static_cast<size_t>(offset);
	}
}
} // namespace details

// Pointer arithmetic follows the built-in rules: ptr + n, n + ptr, ptr - n and ptr - ptr, with n integral
// (including bool, integral vals and static_vals); arithmetic on void pointers is ill-formed.
template <is_ptr ValueType, ptr_offset IndexType>
    requires(!is_void_ptr<ValueType>)
val<ValueType> inline operator+(const val<ValueType>& left, IndexType&& offset) {
	using Index = std::remove_cvref_t<IndexType>;
	if constexpr (is_integral_val<Index>) {
		return details::ptrAdd(left, offset);
	} else if constexpr (is_integral_ref_val<Index>) {
		return details::ptrAdd(left, val<typename Index::baseType>(offset));
	} else if constexpr (details::unscoped_enum_operand<Index>) {
		return left + details::promoteEnum(offset);
	} else {
		return details::ptrAddStatic(left, details::staticElementCount(offset));
	}
}

template <is_ptr ValueType, ptr_offset IndexType>
    requires(!is_void_ptr<ValueType>)
val<ValueType> inline operator+(IndexType&& offset, const val<ValueType>& right) {
	return right + std::forward<IndexType>(offset);
}

namespace details {
/// Negated element count of a traced offset, for `ptr - offset`. For an `unsigned int` offset, `0 - offset` stays
/// `unsigned int`, so it wraps at 32 bits: `0 - 2u` is `2^32 - 2`, which ptrAdd then zero-extends, moving the pointer
/// forward by almost 2^32 elements. Such an offset is widened to size_t before the negation, as the built-in
/// `ptr - 2u` and ptrAddStatic do. Every other offset is negated as is: a signed one stays signed and is sign-extended
/// by ptrAdd, and an unsigned one at least as wide as size_t already wraps at the pointer's width.
template <is_integral_val IndexType>
auto inline negatedPtrOffset(const IndexType& offset) {
	using Promoted = decltype(+std::declval<typename IndexType::basic_type>());
	if constexpr (std::is_unsigned_v<Promoted> && sizeof(Promoted) < sizeof(size_t)) {
		return size_t {0} - cast_value<const IndexType&, size_t>(offset);
	} else {
		return 0 - offset;
	}
}
} // namespace details

template <is_ptr ValueType, ptr_offset IndexType>
    requires(!is_void_ptr<ValueType>)
val<ValueType> inline operator-(const val<ValueType>& left, IndexType&& offset) {
	using Index = std::remove_cvref_t<IndexType>;
	if constexpr (is_integral_val<Index>) {
		return details::ptrAdd(left, details::negatedPtrOffset(offset));
	} else if constexpr (is_integral_ref_val<Index>) {
		return details::ptrAdd(left, details::negatedPtrOffset(val<typename Index::baseType>(offset)));
	} else if constexpr (details::unscoped_enum_operand<Index>) {
		return left - details::promoteEnum(offset);
	} else {
		// Negated in C++ after widening to size_t, so `ptr - 2u` steps back by two elements.
		return details::ptrAddStatic(left, size_t {0} - details::staticElementCount(offset));
	}
}

/// Pointer difference in elements; both operands must point to the same type (ignoring cv-qualifiers).
template <is_ptr LeftType, is_ptr RightType>
    requires(!is_void_ptr<LeftType> && std::is_same_v<std::remove_cv_t<std::remove_pointer_t<LeftType>>,
                                                      std::remove_cv_t<std::remove_pointer_t<RightType>>>)
val<std::ptrdiff_t> inline operator-(const val<LeftType>& left, const val<RightType>& right) {
	auto byteDiff = static_cast<val<std::ptrdiff_t>>(left) - static_cast<val<std::ptrdiff_t>>(right);
	return byteDiff / static_cast<std::ptrdiff_t>(sizeof(std::remove_pointer_t<LeftType>));
}

template <typename ValueType>
    requires std::is_pointer_v<ValueType>
val<bool> inline operator==(const val<ValueType>& left, const val<ValueType>& right) {

#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		auto tc = tracing::traceBinaryOp(tracing::EQ, Type::b, left.state, right.state);
		return val<bool>(tc);
	}
#endif
	return val<bool>(left.value == right.value);
}

template <typename ValueType>
    requires std::is_pointer_v<ValueType>
val<bool> inline operator==(const val<ValueType>& left, std::nullptr_t) {
	auto nullVal = val<ValueType>(NULL);
	return left == nullVal;
}

template <typename ValueType>
    requires std::is_pointer_v<ValueType>
val<bool> inline operator==(std::nullptr_t, const val<ValueType>& right) {
	auto nullVal = val<ValueType>(NULL);
	return nullVal == right;
}

template <typename ValueType>
    requires std::is_pointer_v<ValueType>
val<bool> inline operator<=(const val<ValueType>& left, const val<ValueType>& right) {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		auto tc = tracing::traceBinaryOp(tracing::LTE, Type::b, left.state, right.state);
		return val<bool>(tc);
	}
#endif
	return val<bool>(left.value <= right.value);
}

template <typename ValueType>
    requires std::is_pointer_v<ValueType>
val<bool> inline operator<(const val<ValueType>& left, const val<ValueType>& right) {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		auto tc = tracing::traceBinaryOp(tracing::LT, Type::b, left.state, right.state);
		return val<bool>(tc);
	}
#endif
	return val<bool>(left.value < right.value);
}

template <typename ValueType>
    requires std::is_pointer_v<ValueType>
val<bool> inline operator>(const val<ValueType>& left, const val<ValueType>& right) {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		auto tc = tracing::traceBinaryOp(tracing::GT, Type::b, left.state, right.state);
		return val<bool>(tc);
	}
#endif
	return val<bool>(left.value > right.value);
}

template <typename ValueType>
    requires std::is_pointer_v<ValueType>
val<bool> inline operator>=(const val<ValueType>& left, const val<ValueType>& right) {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		auto tc = tracing::traceBinaryOp(tracing::GTE, Type::b, left.state, right.state);
		return val<bool>(tc);
	}
#endif
	return val<bool>(left.value >= right.value);
}

template <typename ValueType>
    requires std::is_pointer_v<ValueType>
val<bool> inline operator!=(const val<ValueType>& left, const val<ValueType>& right) {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		auto tc = tracing::traceBinaryOp(tracing::NEQ, Type::b, left.state, right.state);
		return val<bool>(tc);
	}
#endif
	return val<bool>(left.value != right.value);
}

template <typename ValueType>
    requires std::is_pointer_v<ValueType>
auto inline operator!=(const val<ValueType>& left, std::nullptr_t) {
	auto nullVal = val<ValueType>(NULL);
	return left != nullVal;
}

template <typename ValueType>
    requires std::is_pointer_v<ValueType>
auto inline operator!=(std::nullptr_t, const val<ValueType>& right) {
	auto nullVal = val<ValueType>(NULL);
	return nullVal != right;
}

namespace details {
/// Composite pointer type of two distinct pointer types that the built-in operators may compare
/// (e.g. T* and const T*, T* and void*, Derived* and Base*).
template <typename LeftType, typename RightType>
using composite_ptr_t = decltype(true ? std::declval<LeftType>() : std::declval<RightType>());

template <typename LeftType, typename RightType>
concept comparable_ptrs = is_ptr<LeftType> && is_ptr<RightType> && !std::is_same_v<LeftType, RightType> &&
                          requires { typename composite_ptr_t<LeftType, RightType>; };
} // namespace details

#define DEFINE_MIXED_PTR_COMPARISON(OP)                                                                                \
	template <typename LeftType, typename RightType>                                                                   \
	    requires details::comparable_ptrs<LeftType, RightType>                                                         \
	val<bool> inline operator OP(const val<LeftType>& left, const val<RightType>& right) {                             \
		using Composite = details::composite_ptr_t<LeftType, RightType>;                                               \
		return details::aliasingPointerCast<Composite>(left) OP details::aliasingPointerCast<Composite>(right);        \
	}

DEFINE_MIXED_PTR_COMPARISON(==)
DEFINE_MIXED_PTR_COMPARISON(!=)
DEFINE_MIXED_PTR_COMPARISON(<)
DEFINE_MIXED_PTR_COMPARISON(<=)
DEFINE_MIXED_PTR_COMPARISON(>)
DEFINE_MIXED_PTR_COMPARISON(>=)

#undef DEFINE_MIXED_PTR_COMPARISON

template <>
class val<bool&> : public val_base {
public:
	using baseType = std::remove_cvref_t<bool&>;
	using ref_less_type = std::remove_reference_t<bool&>;
	using ptrType = ref_less_type*;

	[[nodiscard]] Type getType() const override {
		return Type::b;
	}

	[[nodiscard]] TypeId getTypeId() const override {
		return typeIdOf<val<bool&>>();
	}

#ifdef ENABLE_TRACING
	[[nodiscard]] tracing::TypedValueRef getState() const override {
		return state;
	}

	tracing::TypedValueRefHolder state;
	val(bool ref) : state(tracing::TypedValueRef()), ptr(&ref) {
	}
	val(bool& ref, tracing::TypedValueRef TypedValueRef) : state(TypedValueRef), ptr(&ref) {
	}
	// See val<T&>: an rvalue pointer is adopted, an lvalue one copied.
	val(const val<ptrType>& ptr, tracing::TypedValueRef ref) : state(ref), ptr(ptr) {
	}
	val(val<ptrType>&& ptr, tracing::TypedValueRef ref)
	    : state(ref), ptr(details::RawValueResolver<ptrType>::getRawValue(ptr), ptr.state) {
	}
#else
	val(bool ref) : ptr(&ref) {
	}
	val(const val<ptrType>& ptr) : ptr(ptr) {
	}
	val(val<ptrType>&& ptr) : ptr(details::RawValueResolver<ptrType>::getRawValue(ptr)) {
	}
#endif

	template <class T>
	    requires std::is_convertible_v<T, baseType>
	void operator=(T other) {
		*this = val<baseType> {other};
	}

	template <class T>
	    requires std::is_convertible_v<T, baseType>
	void operator=(val<T> other) {
		*this = val<baseType> {other};
	}

	val(const val&) = default;
	val(val&&) = default;

	/// See val<T&>: copies the element.
	void operator=(const val& other) {
		*this = static_cast<val<bool>>(other);
	}

	/// Stores @p value. Taken by reference: storing reads the value, it never needs a copy of it.
	void operator=(const val<baseType>& value) {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			tracing::traceBinaryOp(tracing::STORE, Type::v, ptr.state, value.state);
			return;
		}
#endif
		auto rawPtr = details::RawValueResolver<bool*>::getRawValue(ptr);
		*rawPtr =
		    details::RawValueResolver<typename std::remove_cvref_t<decltype((value))>::raw_type>::getRawValue(value);
	}

	operator val<baseType>() const {
		// load
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto& ref = tracing::traceUnaryOp(tracing::LOAD, tracing::TypeResolver<baseType>::to_type(), ptr.state);
			return val<baseType>(ref);
		}
#endif
		auto rawPtr = details::RawValueResolver<bool*>::getRawValue(ptr);
		return val<baseType>(*rawPtr);
	}

	/// Loads the referenced bool and converts it to a native bool: a traced branch (see val<bool>::operator bool)
	explicit operator bool() {
		val<bool> boolValue = *this;
		return static_cast<bool>(boolValue);
	}

private:
	val<bool*> ptr;
	friend val<ptrType>;
};

} // namespace nautilus
