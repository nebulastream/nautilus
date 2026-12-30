// A program that uses the kernels of Generator.cpp and links nothing of Nautilus but its runtime.
#include "HostFunctions.h"
#include "kernels.h"
#include <cstdio>
#include <nautilus/exceptions/ArithmeticException.hpp>
#include <stdexcept>
#include <string>

extern "C" int64_t aot_test_sum_from_c(void);

namespace {

int failures = 0;

void check(bool condition, const char* what) {
	if (!condition) {
		std::fprintf(stderr, "FAILED: %s\n", what);
		++failures;
	}
}

} // namespace

int main() {
	check(aot_test_sum_from_c() == 60, "a loop over memory, called from C");
	check(kernels_divide(42, 5) == 8, "a division");
	check(kernels_prime(4) == 11, "a table that the object holds");
	check(kernels_narrow(-1, 255, -2, 256), "narrow parameters, signed and unsigned");
	check(!kernels_narrow(-1, 255, 2, 256), "narrow parameters that differ");
	check(kernels_quotient(7.5, 2.0F) == 3.75, "a floating point division");

	check(kernels_add_twice(1, 10) == 21, "calls of a function of this program");
	check(kernels_apply(4) == 8, "a call of the same function as a value");
	check(aot_test_calls == 3, "the function was called by both");
	check(kernels_host_calls() == 3, "an object of this program");
	check(kernels_twice(20) == 41, "a kernel that calls a function of its own name");

	check(kernels_checked(1) == 2, "a call of a function that may throw");
	std::string caught;
	try {
		(void) kernels_checked(-1);
	} catch (const std::out_of_range& e) {
		caught = e.what();
	}
	check(caught == "negative", "an exception of this program passes through the kernel");
	bool arithmetic = false;
	try {
		(void) kernels_divide(1, 0);
	} catch (const nautilus::ArithmeticException&) {
		arithmetic = true;
	}
	check(arithmetic, "a division by zero throws the exception of the runtime");

	if (failures == 0) {
		std::puts("aot: all checks passed");
	}
	return failures == 0 ? 0 : 1;
}
