#include "nautilus/exceptions/ArithmeticException.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include <cstring>
#include <nautilus/builtin/int128/int128.hpp>

namespace nautilus::builtin::detail {
namespace {
__extension__ typedef __int128 native_int;
__extension__ typedef unsigned __int128 native_uint;
native_int load(const int128_data* p) {
	return static_cast<native_int>((static_cast<native_uint>(static_cast<uint64_t>(p->high)) << 64) | p->low);
}
int128_data* save(native_int value) {
	static thread_local int128_data values[64];
	static thread_local unsigned next;
	auto* out = &values[next++ % 64];
	out->low = static_cast<uint64_t>(value);
	out->high = static_cast<int64_t>(value >> 64);
	return out;
}
} // namespace

int128_data* int128_make_impl(uint64_t l, int64_t h) {
	return save(static_cast<native_int>((static_cast<native_uint>(static_cast<uint64_t>(h)) << 64) | l));
}
int128_data* int128_add_impl(int128_data* a, int128_data* b) {
	return save(static_cast<native_int>(static_cast<native_uint>(load(a)) + static_cast<native_uint>(load(b))));
}
int128_data* int128_sub_impl(int128_data* a, int128_data* b) {
	return save(static_cast<native_int>(static_cast<native_uint>(load(a)) - static_cast<native_uint>(load(b))));
}
int128_data* int128_mul_impl(int128_data* a, int128_data* b) {
	return save(static_cast<native_int>(static_cast<native_uint>(load(a)) * static_cast<native_uint>(load(b))));
}
// D10 (06 §4): a division or remainder by zero, and the minimum divided by -1, throw ArithmeticException like the
// checked `div`/`rem` of the core, instead of the trap or the undefined behavior of the C++ operator.
namespace {
void checkDivision(native_int dividend, native_int divisor) {
	constexpr native_int minimum = static_cast<native_int>(static_cast<native_uint>(1) << 127);
	if (divisor == 0 || (divisor == -1 && dividend == minimum)) {
		throw ArithmeticException("integer division or remainder by zero, or the minimum divided by -1");
	}
}
} // namespace
int128_data* int128_div_impl(int128_data* a, int128_data* b) {
	const auto dividend = load(a), divisor = load(b);
	checkDivision(dividend, divisor);
	return save(dividend / divisor);
}
int128_data* int128_rem_impl(int128_data* a, int128_data* b) {
	const auto dividend = load(a), divisor = load(b);
	checkDivision(dividend, divisor);
	return save(dividend % divisor);
}
#define BINARY(NAME, OP)                                                                                               \
	int128_data* NAME(int128_data* a, int128_data* b) {                                                                \
		return save(load(a) OP load(b));                                                                               \
	}
BINARY(int128_and_impl, &)
BINARY(int128_or_impl, |)
BINARY(int128_xor_impl, ^)
#undef BINARY
int128_data* int128_neg_impl(int128_data* a) {
	return save(static_cast<native_int>(-static_cast<native_uint>(load(a))));
}
int128_data* int128_not_impl(int128_data* a) {
	return save(~load(a));
}
int128_data* int128_shl_impl(int128_data* a, uint32_t n) {
	return save(static_cast<native_int>(static_cast<native_uint>(load(a)) << (n & 127)));
}
int128_data* int128_shr_impl(int128_data* a, uint32_t n) {
	return save(load(a) >> (n & 127));
}
bool int128_eq_impl(int128_data* a, int128_data* b) {
	return load(a) == load(b);
}
bool int128_lt_impl(int128_data* a, int128_data* b) {
	return load(a) < load(b);
}
uint64_t int128_low_impl(int128_data* a) {
	return a->low;
}
int64_t int128_high_impl(int128_data* a) {
	return a->high;
}
int128_data* int128_load_impl(const void* ptr) {
	int128_data value;
	std::memcpy(&value, ptr, sizeof(value));
	return save(load(&value));
}
void int128_store_impl(void* ptr, int128_data* value) {
	std::memcpy(ptr, value, sizeof(*value));
}
} // namespace nautilus::builtin::detail

// The backend-neutral registration (04 §3.5). The operations pass values as pointers into a thread-local ring, so they
// read and write memory the optimizer cannot see; only "does not throw" holds for them, except for `div` and `rem`,
// which throw ArithmeticException (D10) and are registered with a capture thunk instead.
namespace {

struct Int128IntrinsicRegistrar {
	Int128IntrinsicRegistrar() {
		using namespace nautilus::ext;
		using namespace nautilus::builtin::detail;
#define NAUTILUS_REGISTER_INT128(name) registerIntrinsicFor("builtin." #name, &name##_impl, AttrNoUnwind)
		NAUTILUS_REGISTER_INT128(int128_make);
		NAUTILUS_REGISTER_INT128(int128_add);
		NAUTILUS_REGISTER_INT128(int128_sub);
		NAUTILUS_REGISTER_INT128(int128_mul);
		registerIntrinsicFor("builtin.int128_div", &int128_div_impl);
		registerIntrinsicFor("builtin.int128_rem", &int128_rem_impl);
		NAUTILUS_REGISTER_INT128(int128_and);
		NAUTILUS_REGISTER_INT128(int128_or);
		NAUTILUS_REGISTER_INT128(int128_xor);
		NAUTILUS_REGISTER_INT128(int128_neg);
		NAUTILUS_REGISTER_INT128(int128_not);
		NAUTILUS_REGISTER_INT128(int128_shl);
		NAUTILUS_REGISTER_INT128(int128_shr);
		NAUTILUS_REGISTER_INT128(int128_eq);
		NAUTILUS_REGISTER_INT128(int128_lt);
		NAUTILUS_REGISTER_INT128(int128_low);
		NAUTILUS_REGISTER_INT128(int128_high);
		NAUTILUS_REGISTER_INT128(int128_load);
		NAUTILUS_REGISTER_INT128(int128_store);
#undef NAUTILUS_REGISTER_INT128
	}
};
const Int128IntrinsicRegistrar int128Registrar_;

} // namespace
