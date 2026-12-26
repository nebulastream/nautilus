#pragma once

#include <cstdint>
#include <nautilus/function.hpp>
#include <nautilus/val.hpp>
#include <nautilus/val_ext.hpp>

namespace nautilus {

namespace builtin::detail {
struct int128_data {
	uint64_t low;
	int64_t high;
};

// The runtime helpers, which define the semantics (04 §3.3). They take the addresses of 128-bit operands, and the
// address of a 128-bit result as the first parameter; the result does not alias an operand.
void int128_make_impl(int128_data* out, uint64_t low, int64_t high);
void int128_add_impl(int128_data* out, const int128_data* a, const int128_data* b);
void int128_sub_impl(int128_data* out, const int128_data* a, const int128_data* b);
void int128_mul_impl(int128_data* out, const int128_data* a, const int128_data* b);
void int128_div_impl(int128_data* out, const int128_data* a, const int128_data* b);
void int128_rem_impl(int128_data* out, const int128_data* a, const int128_data* b);
void int128_and_impl(int128_data* out, const int128_data* a, const int128_data* b);
void int128_or_impl(int128_data* out, const int128_data* a, const int128_data* b);
void int128_xor_impl(int128_data* out, const int128_data* a, const int128_data* b);
void int128_neg_impl(int128_data* out, const int128_data* a);
void int128_not_impl(int128_data* out, const int128_data* a);
void int128_shl_impl(int128_data* out, const int128_data* a, uint32_t amount);
void int128_shr_impl(int128_data* out, const int128_data* a, uint32_t amount);
bool int128_eq_impl(const int128_data* a, const int128_data* b);
bool int128_lt_impl(const int128_data* a, const int128_data* b);
bool int128_add_overflows_impl(const int128_data* a, const int128_data* b);
bool int128_sub_overflows_impl(const int128_data* a, const int128_data* b);
bool int128_mul_overflows_impl(const int128_data* a, const int128_data* b);
uint64_t int128_low_impl(const int128_data* a);
int64_t int128_high_impl(const int128_data* a);
void int128_load_impl(int128_data* out, const void* ptr);
void int128_store_impl(void* ptr, const int128_data* value);

// The operations as they are traced: each is one instruction of the `builtin.i128` extension type.
using Int128Value = ext::ExtensionValue<int128_data>;
/// The id of the extension type `builtin.i128`.
uint8_t int128_type();
Int128Value int128_make(const val<uint64_t>& low, const val<int64_t>& high);
/// The value at an address aligned as `int128_data` is (8 bytes).
Int128Value int128_box(const val<int128_data*>& pointer);
Int128Value int128_add(const Int128Value& a, const Int128Value& b);
Int128Value int128_sub(const Int128Value& a, const Int128Value& b);
Int128Value int128_mul(const Int128Value& a, const Int128Value& b);
Int128Value int128_div(const Int128Value& a, const Int128Value& b);
Int128Value int128_rem(const Int128Value& a, const Int128Value& b);
Int128Value int128_and(const Int128Value& a, const Int128Value& b);
Int128Value int128_or(const Int128Value& a, const Int128Value& b);
Int128Value int128_xor(const Int128Value& a, const Int128Value& b);
Int128Value int128_neg(const Int128Value& a);
Int128Value int128_not(const Int128Value& a);
Int128Value int128_shl(const Int128Value& a, const val<uint32_t>& amount);
Int128Value int128_shr(const Int128Value& a, const val<uint32_t>& amount);
val<bool> int128_eq(const Int128Value& a, const Int128Value& b);
val<bool> int128_lt(const Int128Value& a, const Int128Value& b);
val<bool> int128_add_overflows(const Int128Value& a, const Int128Value& b);
val<bool> int128_sub_overflows(const Int128Value& a, const Int128Value& b);
val<bool> int128_mul_overflows(const Int128Value& a, const Int128Value& b);
val<uint64_t> int128_low(const Int128Value& a);
val<int64_t> int128_high(const Int128Value& a);
Int128Value int128_load(const val<const void*>& pointer);
void int128_store(const val<void*>& pointer, const Int128Value& value);
} // namespace builtin::detail

/// A first-class traceable signed 128-bit integer as a `val<detail::int128_t>`.
///
/// Its values are values of the extension type `builtin.i128`: the MLIR backend maps them to LLVM's `i128`, the other
/// backends keep them as two 64-bit halves and expand most operations into 64-bit ones; a multiplication, a division
/// and a shift call the portable runtime helpers in `builtin::detail` there. A value lives as long as the `val` does.
template <>
class val<detail::int128_t> : public val_base {
public:
	using storage_type = builtin::detail::int128_data;
	using basic_type = detail::int128_t;

	/// The value at `box`, which has to be aligned as a `storage_type` is; `Load` takes any address.
	val(val<storage_type*> box) : value_(builtin::detail::int128_box(box)) {
	}

	/// Wraps the result of an operation.
	explicit val(builtin::detail::Int128Value&& result) : value_(ext::Adopt {}, std::move(result)) {
	}
	/// A copy of a value that has an owner, such as another val's `value()`.
	explicit val(const builtin::detail::Int128Value& value) : value_(value) {
	}

	/// Constructs from explicit low and high halves.
	val(val<uint64_t> low, val<int64_t> high = 0) : value_(builtin::detail::int128_make(low, high)) {
	}

	/// Constructs from a raw host `__int128`.
	val(detail::int128_t value) : val((uint64_t) value, (int64_t) (value >> 64)) {
	}

	/// Constructs from a raw host `unsigned __int128`. The low/high halves are
	/// taken as the exact bit pattern; values above `INT128_MAX` wrap to their
	/// two's-complement representation, as with any signed 128-bit carrier.
	/// Constrained to the exact unsigned 128-bit type so ordinary integer
	/// literals (`I128(2)`) keep resolving to the signed constructor.
	template <typename T>
	    requires std::is_same_v<std::remove_cvref_t<T>, detail::uint128_t>
	val(T value) : val((uint64_t) value, (int64_t) (value >> 64)) {
	}

	/// Constructs from a narrower signed/unsigned integral `val<T>`, sign
	/// extending signed inputs into the 128-bit domain.
	template <typename T>
	    requires(std::integral<T> && !std::same_as<T, bool> && sizeof(T) <= sizeof(uint64_t))
	val(val<T> value)
	    : val(static_cast<val<uint64_t>>(value), [](val<T> v) -> val<int64_t> {
		      if constexpr (std::signed_integral<T>) {
			      return static_cast<val<int64_t>>(v) >> 63;
		      }
		      return 0;
	      }(value)) {
	}

	/// Loads 16 bytes without imposing an alignment requirement on ptr.
	static val<detail::int128_t> Load(val<const void*> ptr) {
		return val<detail::int128_t>(builtin::detail::int128_load(ptr));
	}
	/// Stores 16 bytes without imposing an alignment requirement on ptr.
	void Store(val<void*> ptr) const {
		builtin::detail::int128_store(ptr, value_);
	}

	val<uint64_t> low() const {
		return builtin::detail::int128_low(value_);
	}
	val<int64_t> high() const {
		return builtin::detail::int128_high(value_);
	}
	/// The address of a copy of the value in memory: a stack slot of the traced function, or the storage of this object
	/// outside a trace (valid as long as the object is).
	val<storage_type*> data() const {
		return value_.address();
	}
	/// The value as an operand of the operations in `builtin::detail`.
	const builtin::detail::Int128Value& value() const {
		return value_;
	}

	template <typename T>
	    requires(std::integral<T> && !std::same_as<T, bool> && sizeof(T) <= sizeof(uint64_t))
	explicit operator val<T>() const {
		return static_cast<val<T>>(static_cast<val<uint64_t>>(low()));
	}
	explicit operator val<bool>() const {
		return (low() != val<uint64_t>(0)) || (high() != val<int64_t>(0));
	}

	val<detail::int128_t> operator-() const {
		return val<detail::int128_t>(builtin::detail::int128_neg(value_));
	}
	val<detail::int128_t> operator<<(val<uint32_t> amount) const {
		return val<detail::int128_t>(builtin::detail::int128_shl(value_, amount));
	}
	val<detail::int128_t> operator>>(val<uint32_t> amount) const {
		return val<detail::int128_t>(builtin::detail::int128_shr(value_, amount));
	}

	[[nodiscard]] Type getType() const override {
		return extensionType(builtin::detail::int128_type());
	}
	[[nodiscard]] TypeId getTypeId() const override {
		return typeIdOf<val<detail::int128_t>>();
	}
#ifdef ENABLE_TRACING
	[[nodiscard]] tracing::TypedValueRef getState() const override {
		return value_.state;
	}
#endif

private:
	builtin::detail::Int128Value value_;
};

// binary arithmetic operators (free, preferred over the val_arith generic)
#define NAUTILUS_INT128_FREE_BINARY(OP, FN)                                                                            \
	inline val<detail::int128_t> operator OP(const val<detail::int128_t>& lhs, const val<detail::int128_t>& rhs) {     \
		return val<detail::int128_t>(builtin::detail::FN(lhs.value(), rhs.value()));                                   \
	}
NAUTILUS_INT128_FREE_BINARY(+, int128_add)
NAUTILUS_INT128_FREE_BINARY(-, int128_sub)
NAUTILUS_INT128_FREE_BINARY(*, int128_mul)
NAUTILUS_INT128_FREE_BINARY(/, int128_div)
NAUTILUS_INT128_FREE_BINARY(%, int128_rem)
NAUTILUS_INT128_FREE_BINARY(&, int128_and)
NAUTILUS_INT128_FREE_BINARY(|, int128_or)
NAUTILUS_INT128_FREE_BINARY(^, int128_xor)
#undef NAUTILUS_INT128_FREE_BINARY

// bitwise NOT
inline val<detail::int128_t> operator~(const val<detail::int128_t>& value) {
	return val<detail::int128_t>(builtin::detail::int128_not(value.value()));
}

// comparisons
inline val<bool> operator==(const val<detail::int128_t>& lhs, const val<detail::int128_t>& rhs) {
	return builtin::detail::int128_eq(lhs.value(), rhs.value());
}
inline val<bool> operator!=(const val<detail::int128_t>& lhs, const val<detail::int128_t>& rhs) {
	return !(lhs == rhs);
}
inline val<bool> operator<(const val<detail::int128_t>& lhs, const val<detail::int128_t>& rhs) {
	return builtin::detail::int128_lt(lhs.value(), rhs.value());
}
inline val<bool> operator>(const val<detail::int128_t>& lhs, const val<detail::int128_t>& rhs) {
	return rhs < lhs;
}
inline val<bool> operator<=(const val<detail::int128_t>& lhs, const val<detail::int128_t>& rhs) {
	return !(lhs > rhs);
}
inline val<bool> operator>=(const val<detail::int128_t>& lhs, const val<detail::int128_t>& rhs) {
	return !(lhs < rhs);
}

} // namespace nautilus
