// The runtime without the core: what a program that links code compiled ahead of time has.
#include <cmath>
#include <cstdio>
#include <exception>
#include <nautilus/exceptions/ArithmeticException.hpp>
#include <nautilus/rt/runtime.h>
#include <string>

extern "C" int nautilus_rt_test_abi_from_c(void);

namespace {

int failures = 0;

void check(bool condition, const char* what) {
	if (!condition) {
		std::fprintf(stderr, "FAILED: %s\n", what);
		++failures;
	}
}

/// What `nautilus_rt_throw_arith` throws, as the handler of the type @p E sees it; empty if it does not catch it.
template <class E>
std::string thrownAs() {
	try {
		nautilus_rt_throw_arith();
	} catch (const E& e) {
		return e.what();
	} catch (...) {
	}
	return {};
}

} // namespace

int main() {
	check(nautilus_rt_test_abi_from_c() == 1, "the interface version, read from C");

	// a failed division check is a nautilus::ArithmeticException for those who know the type and a std::exception
	// for those who do not
	check(thrownAs<nautilus::ArithmeticException>().starts_with("integer division"), "throws ArithmeticException");
	check(thrownAs<nautilus::RuntimeException>().starts_with("integer division"), "which is a RuntimeException");
	check(thrownAs<std::exception>().starts_with("integer division"), "which is a std::exception");
	try {
		nautilus_rt_throw_arith();
	} catch (const nautilus::RuntimeException& e) {
		check(e.message() == "integer division or remainder by zero, or the minimum divided by -1",
		      "the message without the stack trace");
	}

	check(nautilus_rt_fmod_f32(7.5F, 2.0F) == 1.5F, "fmod f32");
	check(nautilus_rt_fmod_f64(-7.5, 2.0) == -1.5, "fmod f64 keeps the sign of the dividend");
	check(std::isnan(nautilus_rt_fmod_f64(1.0, 0.0)), "fmod by zero is NaN");

	if (failures == 0) {
		std::puts("nautilus-rt: all checks passed");
	}
	return failures == 0 ? 0 : 1;
}
