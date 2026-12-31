
#pragma once

#include "nautilus/static.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/tracing/TypedValueRef.hpp"
#include "nautilus/tracing/Types.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_concepts.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_queries.hpp"
#include <cstddef>
#include <cstdint>
#include <type_traits>
#include <utility>

namespace nautilus {

namespace details {

template <typename T>
struct is_element_val_type : std::false_type {};
template <typename T>
struct is_element_val_type<val<T&>> : std::true_type {};

/// True for a val<T&>: the reference to an element in memory that `*p`, `p[i]` and `p.get(&S::field)` return.
template <typename T>
concept is_element_val = is_element_val_type<std::remove_cvref_t<T>>::value;

template <typename T>
struct is_scalar_val_type : std::false_type {};
template <typename T>
struct is_scalar_val_type<val<T>> : std::is_scalar<T> {
	using type = T;
};

/// A pointer, raw or a val. (An element of pointer type is not one.)
template <typename T>
struct is_pointer_operand : std::is_pointer<T> {};
template <typename T>
struct is_pointer_operand<val<T>> : std::is_pointer<T> {};

/// Values C++ converts to an arithmetic operand: a literal, an unscoped enum or a static_val.
template <typename T>
concept is_arithmetic_literal =
    std::is_arithmetic_v<literal_raw_t<T>> || (std::is_enum_v<T> && std::is_convertible_v<T, int>);

/// The other operand of an operator on an element of type @p Element: another element, a val of a scalar, a literal, a
/// pointer, or an object that converts to Element. Anything else (a stream, a vector) has operators of its own, and so
/// does a pointer that is offset by an integral element.
template <typename Operand, typename Element>
concept is_element_operand =
    (std::is_pointer_v<Element> || !is_pointer_operand<Operand>::value) &&
    (is_element_val<Operand> || is_scalar_val_type<Operand>::value || is_arithmetic_literal<Operand> ||
     std::is_scalar_v<Operand> || std::is_convertible_v<Operand, Element>);

/// Whether `element OP operand` converts the operand to the type of the element and computes in it (for the operand of
/// a `val<Element&>`, a value of type @p Operand or a val of it). Otherwise the operand has to keep its type: converted
/// to the element's, 1.5 would become 1 and 300 would become 44.
template <typename Element, typename Operand>
consteval bool converts_to_element() {
	using Raw = literal_raw_t<Operand>;
	if constexpr (!std::is_arithmetic_v<Element> || std::is_same_v<Element, bool> ||
	              !(std::is_arithmetic_v<Raw> || std::is_enum_v<Raw>) ) {
		return false;
	} else if constexpr (std::is_same_v<Raw, Element>) {
		return true;
	} else if constexpr (requires { +std::declval<Raw>(); }) {
		return std::is_same_v<decltype(std::declval<Element>() + +std::declval<Raw>()), Element>;
	} else {
		return false;
	}
}

/// Whether `element OP= operand` converts the val @p Operand to the type of the element, before the element is loaded.
template <typename Element, typename Operand>
consteval bool converts_val_operand() {
	if constexpr (is_scalar_val_type<Operand>::value) {
		using Raw = typename is_scalar_val_type<Operand>::type;
		return std::is_arithmetic_v<Raw> && !std::is_same_v<Raw, Element> && converts_to_element<Element, Raw>();
	} else {
		return false;
	}
}

/// The value of an element, by one load. Any other operand is passed through.
template <typename Operand>
decltype(auto) loadElement(const Operand& operand) {
	if constexpr (is_element_val<Operand>) {
		return val<typename Operand::baseType>(operand);
	} else {
		return (operand);
	}
}

/// The operand to combine with the loaded element of type @p Element. Elements and vals are passed through, an element
/// without being loaded. A literal keeps its type (the one a static_val holds, the promoted one of an enum) unless
/// @p Converts allows to convert it to the element's and C++ would do so too. Other objects are converted to the
/// element's type, or are values of their own (pointers).
template <typename Element, bool Converts, typename Operand>
decltype(auto) elementOperand(const Operand& operand) {
	if constexpr (is_element_val<Operand> || is_scalar_val_type<Operand>::value) {
		return (operand);
	} else if constexpr (is_arithmetic_literal<Operand>) {
		if constexpr (Converts && converts_to_element<Element, Operand>()) {
			return val<Element>(static_cast<Element>(operand));
		} else if constexpr (std::is_enum_v<Operand>) {
			return +operand;
		} else {
			return static_cast<literal_raw_t<Operand>>(operand);
		}
	} else if constexpr (std::is_convertible_v<Operand, Element>) {
		return val<Element>(static_cast<Element>(operand));
	} else {
		return val<Operand>(operand);
	}
}

/// What an operator on an element computes with: the type of loadElement(elementOperand(operand)).
template <typename Element, bool Converts, typename Operand>
using element_operand_t =
    decltype(loadElement(elementOperand<Element, Converts>(std::declval<const std::remove_cvref_t<Operand>&>())));

/// The operands of `!`, `&&` and `||` on elements: arithmetic ones. A pointer is not a condition, see base_ptr_val.
template <typename T>
struct is_condition_type : std::is_arithmetic<literal_raw_t<T>> {};
template <typename T>
struct is_condition_type<val<T>> : std::is_arithmetic<std::remove_reference_t<T>> {};
template <typename T>
concept is_condition = is_condition_type<T>::value;

/// The truth value of a condition operand, `operand != 0`: a val<bool>, recorded without a branch, or a bool if C++
/// knows it.
template <is_condition Operand>
decltype(auto) truthValue(const Operand& operand) {
	if constexpr (std::is_same_v<Operand, val<bool>>) {
		return (operand);
	} else if constexpr (is_element_val<Operand>) {
		if constexpr (std::is_same_v<typename Operand::baseType, bool>) {
			return val<bool>(operand);
		} else {
			return truthValue(val<typename Operand::baseType>(operand));
		}
	} else if constexpr (is_scalar_val_type<Operand>::value) {
		return operand != typename is_scalar_val_type<Operand>::type {0};
	} else {
		return static_cast<bool>(static_cast<literal_raw_t<Operand>>(operand));
	}
}

/// The class a pointer type points to, without its qualifiers.
template <typename Pointer>
using pointee_t = std::remove_cv_t<std::remove_pointer_t<Pointer>>;

/// @p Base is a base class of the different class @p Derived, and both are complete: as in C++, the cast between
/// pointers to incomplete classes does not know that they are related.
template <typename Derived, typename Base>
concept has_base_class =
    std::is_class_v<Derived> && std::is_class_v<Base> && !std::is_same_v<Derived, Base> && requires {
	    sizeof(Derived);
	    sizeof(Base);
    } && std::is_base_of_v<Base, Derived>;

/// Where a virtual base lies depends on the object, so C++ has no cast back from one.
template <typename Derived, typename Base>
concept has_virtual_base_class = has_base_class<Derived, Base> && !requires(Base* base) { (Derived*) base; };

/// The bytes by which the cast of a non-null pointer from @p From to @p To moves the address: the offset of the base
/// class subobject for a cast between a class and its (non-virtual) base, 0 for every other cast. Like field_offset,
/// not a constant expression in C++20.
template <typename To, typename From>
std::ptrdiff_t classCastOffset() {
	const auto baseOffset = []<typename Derived, typename Base>(std::type_identity<Derived>, std::type_identity<Base>) {
		alignas(Derived) std::byte storage[sizeof(Derived)] {};
		auto* base = (Base*) reinterpret_cast<Derived*>(storage);
		return reinterpret_cast<std::byte*>(base) - storage;
	};
	if constexpr (has_base_class<pointee_t<From>, pointee_t<To>>) {
		return baseOffset(std::type_identity<pointee_t<From>> {}, std::type_identity<pointee_t<To>> {});
	} else if constexpr (has_base_class<pointee_t<To>, pointee_t<From>>) {
		return -baseOffset(std::type_identity<pointee_t<To>> {}, std::type_identity<pointee_t<From>> {});
	} else {
		return 0;
	}
}

#ifdef ENABLE_TRACING
/// Traces the pointer cast of @p pointer from @p From to @p To. Only a cast to a base class at another address (or back
/// from it) needs an operation; the result of any other one has the reference @p same makes of @p pointer.
template <typename To, typename From, typename Same>
tracing::TypedValueRef tracePointerCast(const tracing::TypedValueRef& pointer, Same&& same) {
	if constexpr (has_virtual_base_class<pointee_t<From>, pointee_t<To>>) {
		if (tracing::inTracer()) {
			FunctionAttributes attributes;
			attributes.noUnwind = true;
			To (*toBase)(From) = +[](From derived) -> To {
				return (To) derived;
			};
			return tracing::traceCall(reinterpret_cast<void*>(toBase), Type::ptr, {pointer}, attributes);
		}
	} else if constexpr (has_base_class<pointee_t<From>, pointee_t<To>> ||
	                     has_base_class<pointee_t<To>, pointee_t<From>>) {
		const auto offset = classCastOffset<To, From>();
		if (offset != 0 && tracing::inTracer()) {
			// a null pointer stays null: (p == nullptr) ? p : p + offset
			const tracing::TypedValueRef offsetRef = tracing::constantOperand(static_cast<size_t>(offset));
			const tracing::TypedValueRef moved = tracing::traceBinaryOp(tracing::ADD, Type::ptr, pointer, offsetRef);
			const tracing::TypedValueRef null = tracing::traceConstant<void*>(nullptr);
			const tracing::TypedValueRef isNull = tracing::traceBinaryOp(tracing::EQ, Type::b, pointer, null);
			return tracing::traceTernaryOp(tracing::SELECT, Type::ptr, isNull, pointer, moved);
		}
	}
	return same(pointer);
}
#endif

/// The raw value of a pointer cast. While tracing, a pointer need not hold the address of an object, which the cast to
/// a virtual base would read.
template <typename To, typename From>
To rawPointerCast(From pointer) {
#ifdef ENABLE_TRACING
	if constexpr (has_virtual_base_class<pointee_t<From>, pointee_t<To>>) {
		if (tracing::inTracer()) {
			return nullptr;
		}
	}
#endif
	return (To) pointer;
}

/// The pointer cast of Nautilus' own temporaries: the result may share the reference of @p pointer, so neither of them
/// may be assigned to while the result is alive. The conversion operators of val<T*> copy it instead.
template <typename To, typename From>
val<To> aliasingPointerCast(const val<From>& pointer) {
	const auto raw = rawPointerCast<To>(RawValueResolver<From>::getRawValue(pointer));
#ifdef ENABLE_TRACING
	return val<To>(raw,
	               tracePointerCast<To, From>(pointer.state, [](const tracing::TypedValueRef& ref) { return ref; }));
#else
	return val<To>(raw);
#endif
}

/// The pointer cast of the conversion operators: the result is a copy, so it and @p pointer can be assigned to
/// independently.
template <typename To, typename From>
val<To> copyingPointerCast(const val<From>& pointer) {
	const auto raw = rawPointerCast<To>(RawValueResolver<From>::getRawValue(pointer));
#ifdef ENABLE_TRACING
	return val<To>(raw, tracePointerCast<To, From>(pointer.state, tracing::traceCopy));
#else
	return val<To>(raw);
#endif
}

} // namespace details

namespace details {
/// Selects the constructor of a `val<T&>` that takes the reference of a pointer over instead of copying it.
struct AdoptPointer {};
} // namespace details

/// What the references to elements in memory have in common, `val<T&>` below and that of a function pointer in
/// val_func.hpp: the address of the element, and loading and storing it.
template <typename ValueType>
class base_ref_val : public val_queries<val<ValueType>> {
public:
	using baseType = std::remove_cvref_t<ValueType>;
	using ptrType = std::remove_reference_t<ValueType>*;

	[[nodiscard]] static constexpr Type getType() {
		return tracing::TypeResolver<baseType>::to_type();
	}

#ifdef ENABLE_TRACING
	/// The address, not the element, which has no value in the trace before it is loaded.
	const tracing::StaticValueRefHolder<Type::ptr> state;

	/// The element @p pointer leads to, which is copied: sharing its reference would make this one follow a later
	/// assignment to the pointer. (A template, so that an integer does not convert to the pointer.)
	template <std::same_as<ptrType> Pointer>
	explicit base_ref_val(const val<Pointer>& pointer)
	    : state(tracing::holdCopy(pointer.state)), address(details::RawValueResolver<ptrType>::getRawValue(pointer)) {
	}
	/// Takes over the reference of @p pointer, which nothing may assign to after this: a pointer that Nautilus computed
	/// for this element and drops right away (see operator[] and get()).
	base_ref_val(details::AdoptPointer, const val<ptrType>& pointer)
	    : state(pointer.state), address(details::RawValueResolver<ptrType>::getRawValue(pointer)) {
	}
	base_ref_val(const base_ref_val& other) : state(tracing::holdCopy(other.state)), address(other.address) {
	}
#else
	template <std::same_as<ptrType> Pointer>
	explicit base_ref_val(const val<Pointer>& pointer)
	    : address(details::RawValueResolver<ptrType>::getRawValue(pointer)) {
	}
	base_ref_val(details::AdoptPointer, const val<ptrType>& pointer)
	    : address(details::RawValueResolver<ptrType>::getRawValue(pointer)) {
	}
	base_ref_val(const base_ref_val& other) = default;
#endif

protected:
	/// An element of native memory. Only for the elements that can be constructed from it implicitly: with it,
	/// assigning a native function pointer to a val<R (*&)(...)> would be ambiguous.
	struct NativeElement {};
#ifdef ENABLE_TRACING
	base_ref_val(NativeElement, ptrType element) : state(tracing::holdConstant((void*) element)), address(element) {
	}
#else
	base_ref_val(NativeElement, ptrType element) : address(element) {
	}
#endif

	val<baseType> load() const {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			auto& ref = tracing::traceUnaryOp(tracing::LOAD, tracing::TypeResolver<baseType>::to_type(), state);
			return val<baseType>(ref);
		}
#endif
		return val<baseType>(*address);
	}

	void store(const val<baseType>& value) const {
#ifdef ENABLE_TRACING
		if (tracing::inTracer()) {
			tracing::traceBinaryOp(tracing::STORE, Type::v, state, value.state);
			return;
		}
#endif
		*address = details::RawValueResolver<baseType>::getRawValue(value);
	}

	ptrType address;
};

/// A reference to an element in memory. It behaves like the `T&` of C++: reading it loads the element, assigning to it
/// stores, and `a[i] = b[i]` copies the element. A reference cannot be made to refer to something else, so assigning
/// through a const one is allowed, as it is through a `T&` member of a const object; a `val<const T&>` is read-only.
///
/// The operators at the end of this file compute with the loaded value; the ones that modify the element are members
/// and return the reference, so that `(p[i] += 1) *= 2` works.
template <is_nautilus_ref ValueType>
class val<ValueType> : public base_ref_val<ValueType> {
public:
	using typename base_ref_val<ValueType>::baseType;
	using ref_less_type = std::remove_reference_t<ValueType>;
	using ptrType = ref_less_type*;
	static constexpr bool is_writable = !std::is_const_v<ref_less_type>;
	static constexpr bool is_incrementable =
	    is_writable && ((std::is_arithmetic_v<baseType> && !std::is_same_v<baseType, bool>) ||
	                    (std::is_pointer_v<baseType> && !std::is_void_v<std::remove_pointer_t<baseType>>) );
	/// The type of the 1 that an increment adds: the element's own, or a number of elements for a pointer.
	using Step = std::conditional_t<std::is_pointer_v<baseType>, int32_t, baseType>;

	using base_ref_val<ValueType>::base_ref_val;

	val(ValueType element)
	    : base_ref_val<ValueType>(typename base_ref_val<ValueType>::NativeElement {}, std::addressof(element)) {
	}

	/// Loads the element.
	operator val<baseType>() const {
		return this->load();
	}

	/// The element, arithmetic or an enum, converted to another arithmetic type, `val<float>(ints[i])`: a load and a
	/// cast.
	template <class T>
	    requires(std::is_arithmetic_v<T> && (std::is_arithmetic_v<baseType> || std::is_enum_v<baseType>) &&
	             !std::is_same_v<T, baseType>)
	explicit operator val<T>() const {
		return static_cast<val<T>>(static_cast<val<baseType>>(*this));
	}

	/// A pointer element converts to another pointer type where the raw pointer does (`const T* q = pp[i]`).
	template <class T>
	    requires(std::is_pointer_v<T> && std::is_convertible_v<baseType, T> && !std::is_same_v<T, baseType>)
	operator val<T>() const {
		return static_cast<val<T>>(static_cast<val<baseType>>(*this));
	}

	/// Loads the element and converts it to a native bool, whether it is not 0: a traced branch (see
	/// val<bool>::operator bool). There is none for a pointer element, as there is none for a val<T*>.
	explicit operator bool() const
	    requires std::is_arithmetic_v<baseType>
	{
		return static_cast<bool>(details::truthValue(*this));
	}

	val(const val&) = default;
	val(val&&) = default;

	/// `a[i] = b[i]` copies the element, as for a C++ reference: it does not make this one refer to the other.
	const val& operator=(const val& other) const
	    requires is_writable
	{
		return *this = static_cast<val<baseType>>(other);
	}

	/// Stores @p value. Taken by reference: storing reads the value, it never needs a copy of it.
	const val& operator=(const val<baseType>& value) const
	    requires is_writable
	{
		this->store(value);
		return *this;
	}

	template <class T>
	    requires(is_writable && std::is_convertible_v<T, baseType>)
	const val& operator=(const val<T>& other) const {
		return *this = val<baseType> {other};
	}

	template <class T>
	    requires(is_writable && std::is_convertible_v<T, baseType>)
	const val& operator=(T other) const {
		if constexpr (!std::is_arithmetic_v<T> || !std::is_arithmetic_v<baseType> || std::is_same_v<baseType, bool>) {
			// converted by C++: a static_val, an enumerator, nullptr, a pointer, or a literal stored to a bool
			return *this = val<baseType>(static_cast<baseType>(static_cast<details::literal_raw_t<T>>(other)));
		} else if constexpr (tracing::same_nautilus_type<T, baseType>::value) {
			return *this = val<baseType>(other);
		} else {
			return *this = val<baseType> {val<T> {other}};
		}
	}

	// The operators convert as those of C++: `ints[i] /= 1.5` divides doubles and converts the quotient. An operand is
	// converted to baseType first only where that is what C++ does (see converts_to_element). An element operand is
	// loaded before the one assigned to, as C++ evaluates the right side of an assignment first.
#define NAUTILUS_ELEMENT_ASSIGNMENT(OP, CONVERTS)                                                                      \
	template <class T>                                                                                                 \
	    requires(is_writable && details::is_element_operand<T, baseType> &&                                            \
	             requires(const val& element, const T& other) { element = element OP other; })                         \
	const val& operator OP## = (const T& other) const {                                                                \
		if constexpr (details::is_element_val<T>) {                                                                    \
			return *this OP## = val<typename T::baseType>(other);                                                      \
		} else if constexpr (CONVERTS && details::converts_val_operand<baseType, T>()) {                               \
			return *this = *this OP val<baseType> {other};                                                             \
		} else {                                                                                                       \
			return *this = *this OP other;                                                                             \
		}                                                                                                              \
	}

	NAUTILUS_ELEMENT_ASSIGNMENT(+, true)
	NAUTILUS_ELEMENT_ASSIGNMENT(-, true)
	NAUTILUS_ELEMENT_ASSIGNMENT(*, true)
	NAUTILUS_ELEMENT_ASSIGNMENT(/, true)
	NAUTILUS_ELEMENT_ASSIGNMENT(%, true)
	NAUTILUS_ELEMENT_ASSIGNMENT(|, true)
	NAUTILUS_ELEMENT_ASSIGNMENT(&, true)
	NAUTILUS_ELEMENT_ASSIGNMENT(^, true)
	NAUTILUS_ELEMENT_ASSIGNMENT(<<, false)
	NAUTILUS_ELEMENT_ASSIGNMENT(>>, false)

#undef NAUTILUS_ELEMENT_ASSIGNMENT

	/// Increments and decrements load once and store once. As in C++, there is none for a bool.
	const val& operator++() const
	    requires is_incrementable
	{
		return *this = static_cast<val<baseType>>(*this) + Step {1};
	}

	const val& operator--() const
	    requires is_incrementable
	{
		return *this = static_cast<val<baseType>>(*this) - Step {1};
	}

	/// The postfix forms return the old value, not a reference.
	val<baseType> operator++(int) const
	    requires is_incrementable
	{
		val<baseType> old {*this};
		*this = old + Step {1};
		return old;
	}

	val<baseType> operator--(int) const
	    requires is_incrementable
	{
		val<baseType> old {*this};
		*this = old - Step {1};
		return old;
	}

	/// `pp[i][j]`: loads the pointer element and accesses what it points to.
	template <class IndexType>
	    requires requires(const val<baseType>& pointer, IndexType&& index) { pointer[std::forward<IndexType>(index)]; }
	auto operator[](IndexType&& index) const {
		return static_cast<val<baseType>>(*this)[std::forward<IndexType>(index)];
	}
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
/// Selects the constructor of base_ptr_val that records a copy.
struct CopyPointer {};
/// Selects the constructor of base_ptr_val that allocates the storage of an object: a stack slot of the function being
/// traced, or memory from the heap, which the owner has to free.
struct NewStorage {};
/// The two halves of such a pointer.
template <typename T>
T* nativeStorage() {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		return nullptr;
	}
#endif
	return static_cast<T*>(::operator new(sizeof(T), std::align_val_t {alignof(T)}));
}
#ifdef ENABLE_TRACING
template <typename T>
tracing::TypedValueRef tracedStorage() {
	return tracing::inTracer() ? tracing::traceAlloca(sizeof(T), alignof(T)) : tracing::TypedValueRef();
}
#endif
} // namespace details

template <is_ptr ValuePtrType>
class base_ptr_val : public val_queries<val<ValuePtrType>> {
public:
	using ValType = std::remove_pointer_t<ValuePtrType>;
	using raw_no_qualifiers = std::remove_cv_t<ValType>;
	using raw_type = ValuePtrType;
	using pointer_type = ValuePtrType;

protected:
	// The first member: what is left behind the reference below is then the end of the object, where a class that holds
	// this one (val<Struct>) has room for a flag.
	ValuePtrType value;

public:
#ifdef ENABLE_TRACING
	base_ptr_val() : value(), state(tracing::holdConstant<void*>(nullptr)) {
	}
	base_ptr_val(ValuePtrType ptr) : value(ptr), state(tracing::holdConstant((void*) ptr)) {
	}
	base_ptr_val(ValuePtrType ptr, tracing::TypedValueRef tc) : value(ptr), state(tc) {
	}
	base_ptr_val(ValuePtrType ptr, tracing::CountedRef counted) : value(ptr), state(counted) {
	}

	base_ptr_val(tracing::TypedValueRef ref) : value(nullptr), state(ref) {
	}
	/// A variable of its own with the value of @p other: the copy and move constructors of `val<T*>`. The implicit copy
	/// constructor of this class shares the reference.
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
	/// In a skipped operand of `&&` or `||` the copy leads nowhere: an object that owns what its pointer leads to may
	/// be destroyed when the operand is not skipped any more, at the end of the full expression.
	base_ptr_val(details::CopyPointer, const base_ptr_val& other)
	    : value(tracing::skipsOperand() ? nullptr : other.value), state(tracing::holdCopy(other.state)) {
	}
#else
	base_ptr_val(details::CopyPointer, const base_ptr_val& other)
	    : value(other.value), state(tracing::holdCopy(other.state)) {
	}
#endif
	explicit base_ptr_val(details::NewStorage)
	    : value(details::nativeStorage<ValType>()), state(details::tracedStorage<ValType>()) {
	}
#else
	explicit base_ptr_val(details::NewStorage) : value(details::nativeStorage<ValType>()) {
	}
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

	[[nodiscard]] static constexpr Type getType() {
		return Type::ptr;
	}

#ifdef ENABLE_TRACING
	const tracing::StaticValueRefHolder<Type::ptr> state;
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
};

template <typename T, typename F>
std::size_t field_offset(F T::* pm) {
	alignas(T) std::byte storage[sizeof(T)] {};
	T* obj = std::launder(reinterpret_cast<T*>(storage)); // ← reinterpret_cast: not constexpr
	// the member may be const or volatile
	return reinterpret_cast<const volatile char*>(&(obj->*pm)) - reinterpret_cast<const volatile char*>(obj); // ← same
}

namespace details {
/// The offset of a field in an object of type @p Object. `&Derived::member` of an inherited member is a pointer to a
/// member of the base class, whose field_offset does not count where the base lies in the derived class.
template <typename Object, typename T, typename F>
std::size_t object_field_offset(F T::* pm) {
	if constexpr (has_base_class<std::remove_cv_t<Object>, T>) {
		static_assert(std::is_convertible_v<F T::*, F std::remove_cv_t<Object>::*>,
		              "the member belongs to a virtual, ambiguous or inaccessible base class: cast the pointer to that "
		              "base first");
		return field_offset<std::remove_cv_t<Object>, F>(pm);
	} else {
		return field_offset(pm);
	}
}

/// Whether a field of type @p Field can be set from a @p Value that is not already of that type: whatever C++ converts
/// implicitly to the type of the field, as a plain value, a val or a val<T&> (an element or another field).
template <typename Field, typename Value>
struct is_field_value
    : std::bool_constant<!std::is_same_v<Field, std::decay_t<Value>> && std::is_convertible_v<Value, Field>> {};
template <typename Field, typename T>
struct is_field_value<Field, val<T>>
    : std::bool_constant<!std::is_same_v<Field, T> && std::is_convertible_v<T, Field>> {};

template <typename Value, typename Field>
concept field_value = is_field_value<Field, std::remove_cvref_t<Value>>::value;

/// The value a field of type @p Field is set to.
template <typename Field, typename Value>
val<Field> toFieldValue(Value&& value) {
	if constexpr (!is_val_type<std::remove_cvref_t<Value>>) {
		return val<Field> {static_cast<Field>(value)};
	} else if constexpr (requires { typename std::remove_cvref_t<Value>::ref_less_type; }) {
		using Element = typename std::remove_cvref_t<Value>::baseType;
		if constexpr (std::is_same_v<Element, Field>) {
			return static_cast<val<Field>>(value);
		} else {
			return static_cast<val<Field>>(static_cast<val<Element>>(value));
		}
	} else {
		return static_cast<val<Field>>(value);
	}
}
} // namespace details

template <is_ptr ValuePtrType>
class val<ValuePtrType> : public base_ptr_val<ValuePtrType> {

public:
	using base_ptr_val<ValuePtrType>::base_ptr_val;
	using ValType = typename base_ptr_val<ValuePtrType>::ValType;

	template <typename F, typename T = ValType>
	    requires std::is_class_v<T>
	auto get(F T::* pm) const {
		auto offset = details::object_field_offset<ValType>(pm);
		const val<uint8_t*> bytePtr = details::aliasingPointerCast<uint8_t*>(*this);
		val<uint8_t*> fieldBytePtr = bytePtr + offset;
		val<F*> fieldPtr = details::aliasingPointerCast<F*>(fieldBytePtr);
		return val<F&>(details::AdoptPointer {}, fieldPtr);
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

	/// Sets a field to a value of another type, converted as an assignment to the field converts it in C++, or to an
	/// element or another field: `p.set(&S::wide, 1)`, `p.set(&S::next, nullptr)`, `p.set(&S::x, q.get(&S::x))`.
	template <typename F, details::field_value<F> V, typename T = ValType>
	    requires std::is_class_v<T>
	void set(F T::* pm, V&& value) {
		storeField(pm, details::toFieldValue<F>(std::forward<V>(value)));
	}

#ifdef ENABLE_TRACING
	val(const val<ValuePtrType>& otherValue) : base_ptr_val<ValuePtrType>(details::CopyPointer {}, otherValue) {
	}

	val<ValuePtrType>& operator=(const val<ValuePtrType>& other) {
		if (!tracing::traceAssignment(this->state, other.state, Type::ptr)) {
			this->value = other.value;
		}
		return *this;
	}
#else
	val(const val<ValuePtrType>& otherValue) = default;
	val<ValuePtrType>& operator=(const val<ValuePtrType>& other) {
		this->value = other.value;
		return *this;
	}
#endif

	val<ValType&> operator*() const
	    requires is_arithmetic<ValType> || is_ptr<ValType> || is_function_ptr<ValType> || is_enum<ValType>
	{
		return val<ValType&>(*this);
	}

	template <ptr_offset IndexType>
	val<ValType&> operator[](IndexType&& index) const
	    requires is_arithmetic<ValType> || is_ptr<ValType> || is_function_ptr<ValType> || is_enum<ValType>
	{
		auto valuePtr = (*this) + std::forward<IndexType>(index);
		return val<ValType&>(details::AdoptPointer {}, valuePtr);
	}

	template <typename OtherType>
	    requires std::is_pointer_v<OtherType>
	explicit(!std::is_convertible_v<ValuePtrType, OtherType>) operator val<OtherType>() const {
		return details::copyingPointerCast<OtherType>(*this);
	}

	template <typename OtherType>
	    requires std::is_pointer_v<OtherType>
	explicit(!std::is_convertible_v<ValuePtrType, OtherType>) operator val<const OtherType>() const {
		return details::copyingPointerCast<OtherType>(*this);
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
		if (details::object_field_offset<ValType>(pm) != 0) {
			val<F&> field = get(pm);
			field = value;
			return;
		}
		val<F*> fieldPtr = details::aliasingPointerCast<F*>(*this);
		val<F&> field(details::AdoptPointer {}, fieldPtr);
		field = value;
	}
};

template <is_void_ptr ValuePtrType>
class val<ValuePtrType> : public base_ptr_val<ValuePtrType> {
public:
	using base_ptr_val<ValuePtrType>::base_ptr_val;

#ifdef ENABLE_TRACING
	val(const val<ValuePtrType>& otherValue) : base_ptr_val<ValuePtrType>(details::CopyPointer {}, otherValue) {
	}

	val<ValuePtrType>& operator=(const val<ValuePtrType>& other) {
		if (!tracing::traceAssignment(this->state, other.state, Type::ptr)) {
			this->value = other.value;
		}
		return *this;
	}
#else
	val(const val<ValuePtrType>& otherValue) = default;
	val<ValuePtrType>& operator=(const val<ValuePtrType>& other) {
		this->value = other.value;
		return *this;
	}
#endif

	/// Pointer casts are implicit only where the raw pointer conversion is (T* -> const T*, T* -> void*,
	/// Derived* -> Base*); every other cast has to be spelled out, e.g. static_cast<val<U*>>(ptr).
	template <typename OtherType>
	    requires std::is_pointer_v<OtherType>
	explicit(!std::is_convertible_v<ValuePtrType, OtherType>) operator val<OtherType>() const {
		return details::copyingPointerCast<OtherType>(*this);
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
/// the traced ui64 multiplication would: `ptr + n` traces one ADD, and `ptr + 0` a copy of `ptr`.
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
		auto offsetRef = tracing::constantOperand(offsetBytes);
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
/// Negated element count of a traced offset, for `ptr - offset`. An offset narrower than a pointer is widened first, as
/// the built-in `ptr - 2u` and ptrAddStatic do: negated in its own type, an `unsigned int` wraps at 32 bits and moves
/// the pointer forward by almost 2^32 elements, and INT_MIN stays what it is. The conversion to size_t keeps the sign.
template <is_integral_val IndexType>
auto inline negatedPtrOffset(const IndexType& offset) {
	using Promoted = decltype(+std::declval<typename IndexType::basic_type>());
	if constexpr (sizeof(Promoted) < sizeof(size_t)) {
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

/// `raw + n`, `n + raw` and `raw - n` with a traced n: the pointer C++ already knows is a constant of the trace.
template <typename T, typename IndexType>
    requires(is_ptr<T*> && !std::is_void_v<T> && (is_integral_val<IndexType> || is_integral_ref_val<IndexType>) )
val<T*> inline operator+(T* left, IndexType&& offset) {
	return val<T*>(left) + std::forward<IndexType>(offset);
}

template <typename T, typename IndexType>
    requires(is_ptr<T*> && !std::is_void_v<T> && (is_integral_val<IndexType> || is_integral_ref_val<IndexType>) )
val<T*> inline operator+(IndexType&& offset, T* right) {
	return val<T*>(right) + std::forward<IndexType>(offset);
}

template <typename T, typename IndexType>
    requires(is_ptr<T*> && !std::is_void_v<T> && (is_integral_val<IndexType> || is_integral_ref_val<IndexType>) )
val<T*> inline operator-(T* left, IndexType&& offset) {
	return val<T*>(left) - std::forward<IndexType>(offset);
}

/// Pointer difference in elements; both operands must point to the same type (ignoring cv-qualifiers).
template <is_ptr LeftType, is_ptr RightType>
    requires(!is_void_ptr<LeftType> && std::is_same_v<std::remove_cv_t<std::remove_pointer_t<LeftType>>,
                                                      std::remove_cv_t<std::remove_pointer_t<RightType>>>)
val<std::ptrdiff_t> inline operator-(const val<LeftType>& left, const val<RightType>& right) {
	auto byteDiff = static_cast<val<std::ptrdiff_t>>(left) - static_cast<val<std::ptrdiff_t>>(right);
	return byteDiff / static_cast<std::ptrdiff_t>(sizeof(std::remove_pointer_t<LeftType>));
}

template <is_ptr LeftType, is_ptr RightType>
    requires(!is_void_ptr<LeftType> && std::is_same_v<details::pointee_t<LeftType>, details::pointee_t<RightType>>)
val<std::ptrdiff_t> inline operator-(const val<LeftType>& left, RightType right) {
	return left - val<RightType>(right);
}

template <is_ptr LeftType, is_ptr RightType>
    requires(!is_void_ptr<LeftType> && std::is_same_v<details::pointee_t<LeftType>, details::pointee_t<RightType>>)
val<std::ptrdiff_t> inline operator-(LeftType left, const val<RightType>& right) {
	return val<LeftType>(left) - right;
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

/// A traced pointer and one C++ already knows, of the same type or of types with a composite pointer type.
template <typename LeftType, typename RightType>
concept comparable_with_raw_ptr = is_ptr<LeftType> && is_ptr<RightType> &&
                                  (std::is_same_v<LeftType, RightType> || comparable_ptrs<LeftType, RightType>);
} // namespace details

#define DEFINE_MIXED_PTR_COMPARISON(OP)                                                                                \
	template <typename LeftType, typename RightType>                                                                   \
	    requires details::comparable_ptrs<LeftType, RightType>                                                         \
	val<bool> inline operator OP(const val<LeftType>& left, const val<RightType>& right) {                             \
		using Composite = details::composite_ptr_t<LeftType, RightType>;                                               \
		return details::aliasingPointerCast<Composite>(left) OP details::aliasingPointerCast<Composite>(right);        \
	}                                                                                                                  \
	template <typename LeftType, typename RightType>                                                                   \
	    requires details::comparable_with_raw_ptr<LeftType, RightType>                                                 \
	val<bool> inline operator OP(const val<LeftType>& left, RightType right) {                                         \
		return left OP val<RightType>(right);                                                                          \
	}                                                                                                                  \
	template <typename LeftType, typename RightType>                                                                   \
	    requires details::comparable_with_raw_ptr<LeftType, RightType>                                                 \
	val<bool> inline operator OP(LeftType left, const val<RightType>& right) {                                         \
		return val<LeftType>(left) OP right;                                                                           \
	}

DEFINE_MIXED_PTR_COMPARISON(==)
DEFINE_MIXED_PTR_COMPARISON(!=)
DEFINE_MIXED_PTR_COMPARISON(<)
DEFINE_MIXED_PTR_COMPARISON(<=)
DEFINE_MIXED_PTR_COMPARISON(>)
DEFINE_MIXED_PTR_COMPARISON(>=)

#undef DEFINE_MIXED_PTR_COMPARISON

// The operators of elements: they load the element and compute with its value, by the operators of val<T>. The operands
// convert as those of C++: `bytes[i] < 300` compares ints. `val<T> OP element of T` is an operator of val_arith.hpp.
//
// CONVERTS: whether a literal on the right is converted to the element's type where C++ does so (see
// converts_to_element). A shift does not convert its amount.
// GATE is the operator the constraint checks: the same one for `==` and `!=`, since a `==` whose `!=` differs in its
// constraint is also a candidate for reversed operands (P2468), and would beat the one of val_arith.hpp.
#define NAUTILUS_ELEMENT_OPERATOR(OP, GATE, CONVERTS)                                                                  \
	template <typename Element, typename Operand>                                                                      \
	    requires(details::is_element_operand<Operand, std::remove_cv_t<Element>> &&                                    \
	             requires(const val<std::remove_cv_t<Element>>& value,                                                 \
	                      const details::element_operand_t<std::remove_cv_t<Element>, CONVERTS, Operand>& operand) {   \
		             value GATE operand;                                                                               \
	             })                                                                                                    \
	auto inline operator OP(const val<Element&>& left, const Operand& right) {                                         \
		using Value = std::remove_cv_t<Element>;                                                                       \
		decltype(auto) operand = details::elementOperand<Value, CONVERTS>(right);                                      \
		val<Value> value {left};                                                                                       \
		return value OP details::loadElement(operand);                                                                 \
	}                                                                                                                  \
	template <typename Operand, typename Element>                                                                      \
	    requires(!details::is_element_val<Operand> &&                                                                  \
	             !(std::is_arithmetic_v<Element> && std::is_same_v<Operand, val<std::remove_cv_t<Element>>>) &&        \
	             details::is_element_operand<Operand, std::remove_cv_t<Element>> &&                                    \
	             requires(const details::element_operand_t<std::remove_cv_t<Element>, false, Operand>& operand,        \
	                      const val<std::remove_cv_t<Element>>& value) { operand GATE value; })                        \
	auto inline operator OP(const Operand& left, const val<Element&>& right) {                                         \
		using Value = std::remove_cv_t<Element>;                                                                       \
		decltype(auto) operand = details::elementOperand<Value, false>(left);                                          \
		val<Value> value {right};                                                                                      \
		return operand OP value;                                                                                       \
	}

NAUTILUS_ELEMENT_OPERATOR(+, +, true)
NAUTILUS_ELEMENT_OPERATOR(-, -, true)
NAUTILUS_ELEMENT_OPERATOR(*, *, true)
NAUTILUS_ELEMENT_OPERATOR(/, /, true)
NAUTILUS_ELEMENT_OPERATOR(%, %, true)
NAUTILUS_ELEMENT_OPERATOR(|, |, true)
NAUTILUS_ELEMENT_OPERATOR(&, &, true)
NAUTILUS_ELEMENT_OPERATOR(^, ^, true)
NAUTILUS_ELEMENT_OPERATOR(<<, <<, false)
NAUTILUS_ELEMENT_OPERATOR(>>, >>, false)
NAUTILUS_ELEMENT_OPERATOR(<, <, true)
NAUTILUS_ELEMENT_OPERATOR(<=, <=, true)
NAUTILUS_ELEMENT_OPERATOR(>, >, true)
NAUTILUS_ELEMENT_OPERATOR(>=, >=, true)
NAUTILUS_ELEMENT_OPERATOR(==, ==, true)
NAUTILUS_ELEMENT_OPERATOR(!=, ==, true)

#undef NAUTILUS_ELEMENT_OPERATOR

#define NAUTILUS_ELEMENT_UNARY_OPERATOR(OP)                                                                            \
	template <typename Element>                                                                                        \
	    requires requires(const val<std::remove_cv_t<Element>>& value) { OP value; }                                   \
	auto inline operator OP(const val<Element&>& element) {                                                            \
		return OP static_cast<val<std::remove_cv_t<Element>>>(element);                                                \
	}

NAUTILUS_ELEMENT_UNARY_OPERATOR(+)
NAUTILUS_ELEMENT_UNARY_OPERATOR(-)
NAUTILUS_ELEMENT_UNARY_OPERATOR(~)
NAUTILUS_ELEMENT_UNARY_OPERATOR(*)

#undef NAUTILUS_ELEMENT_UNARY_OPERATOR

/// `!p[i]` is `p[i] == 0`: a val<bool>, not a branch.
template <typename Element>
    requires std::is_arithmetic_v<Element>
val<bool> inline operator!(const val<Element&>& element) {
	const val<std::remove_cv_t<Element>> value {element};
	if constexpr (is_bool<std::remove_cv_t<Element>>) {
		return !value;
	} else {
		return value == std::remove_cv_t<Element> {0};
	}
}

namespace details {
/// An element is an operand of `&&` and `||` like the val of its type: its truth is a load and a comparison, which the
/// compiled code skips with the operand (see val_bool.hpp).
template <typename Element>
    requires std::is_arithmetic_v<Element>
struct truth_of<val<Element&>> {
	static constexpr bool traced = true;
	static val<bool> get(const val<Element&>& element) {
		return truthValue(element);
	}
};
} // namespace details

// `&&` and `||` of an element and a value that C++ knows (a literal, a static_val). Those of two values of the trace
// are the operators of val_bool.hpp, and with ENABLE_SHORT_CIRCUIT_BOOL all of them are.
#ifndef ENABLE_SHORT_CIRCUIT_BOOL
#define NAUTILUS_ELEMENT_LOGICAL_OPERATOR(OP)                                                                          \
	template <typename Element, details::is_condition Operand>                                                         \
	    requires(std::is_arithmetic_v<Element> && !details::traced_condition<Operand>)                                 \
	val<bool> inline operator OP(const val<Element&>& left, const Operand& right) {                                    \
		const val<bool>& truth = details::truthValue(left);                                                            \
		return truth OP details::truthValue(right);                                                                    \
	}                                                                                                                  \
	template <details::is_condition Operand, typename Element>                                                         \
	    requires(std::is_arithmetic_v<Element> && !details::traced_condition<Operand>)                                 \
	val<bool> inline operator OP(const Operand& left, const val<Element&>& right) {                                    \
		const auto& truth = details::truthValue(left);                                                                 \
		return truth OP details::truthValue(right);                                                                    \
	}

NAUTILUS_ELEMENT_LOGICAL_OPERATOR(&&)
NAUTILUS_ELEMENT_LOGICAL_OPERATOR(||)

#undef NAUTILUS_ELEMENT_LOGICAL_OPERATOR
#endif // !ENABLE_SHORT_CIRCUIT_BOOL

} // namespace nautilus
