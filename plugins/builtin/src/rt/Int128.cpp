#include "nautilus/exceptions/ArithmeticException.hpp"
#include "rt/BuiltinRuntime.hpp"
#include <cstring>

namespace nautilus::builtin::detail {

namespace {

__extension__ typedef __int128 native_int;
__extension__ typedef unsigned __int128 native_uint;

native_int load(const void* from) {
	native_int value;
	std::memcpy(&value, from, sizeof(value));
	return value;
}

void checkDivision(native_int dividend, native_int divisor) {
	constexpr auto minimum = static_cast<native_int>(static_cast<native_uint>(1) << 127);
	if (divisor == 0 || (divisor == -1 && dividend == minimum)) {
		throw ArithmeticException("integer division or remainder by zero, or the minimum divided by -1");
	}
}

} // namespace

extern "C" void nautilus_builtin_rt_i128_div(int128_data* out, const int128_data* a, const int128_data* b) {
	const auto dividend = load(a), divisor = load(b);
	checkDivision(dividend, divisor);
	const auto result = dividend / divisor;
	std::memcpy(static_cast<void*>(out), &result, sizeof(result));
}

extern "C" void nautilus_builtin_rt_i128_rem(int128_data* out, const int128_data* a, const int128_data* b) {
	const auto dividend = load(a), divisor = load(b);
	checkDivision(dividend, divisor);
	const auto result = dividend % divisor;
	std::memcpy(static_cast<void*>(out), &result, sizeof(result));
}

} // namespace nautilus::builtin::detail
