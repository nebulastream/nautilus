// A program that uses the kernels of Generator.cpp and links nothing of Nautilus but its runtime.
#include "HostFunctions.h"
#include "kernels.h"
#include "kernels_single.h"
#include "kernels_stateful.h"
#ifdef WITH_INLINES
#include "InlineFunctions.hpp"
#include "kernels_inlines.h"
#endif
#include <cstdio>
#include <nautilus/exceptions/ArithmeticException.hpp>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

extern "C" int64_t aot_test_sum_from_c(void);

extern "C" {
int64_t single_binding_operator_total = 100;
int32_t single_binding_calls = 0;
}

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

	// two instances of one object at the same time
	struct Instance {
		int64_t total = 0;
		int32_t calls = 0;
	};
	Instance instances[2];
	std::vector<std::thread> threads;
	threads.reserve(2);
	for (int i = 0; i < 2; ++i) {
		threads.emplace_back([&instance = instances[i], i] {
			const stateful_bindings bindings = {.calls = &instance.calls, .operator_total = &instance.total};
			int64_t values[] = {1, 2, 3 + i};
			for (int round = 0; round < 1000; ++round) {
				(void) stateful_accumulate(&bindings, values, 3);
			}
		});
	}
	for (auto& thread : threads) {
		thread.join();
	}
	check(instances[0].total == 6000 && instances[1].total == 7000, "bindings of a caller");
	check(instances[0].calls == 3000 && instances[1].calls == 3000, "a function that a kernel gives its bindings");
	check(stateful_negate(nullptr, 5) == -5, "a kernel that uses no binding");

	int64_t values[] = {4, 5};
	check(single_accumulate(values, 2) == 109, "a binding that this program defines");
	check(single_binding_calls == 2, "a second one");
	check(single_negate(5) == -5, "a kernel without bindings in a module with some");

#ifdef WITH_INLINES
	check(inlines_triple(14) == 42, "a template that only the generator has, and what it calls");
	check(inlines_ticket() + nextTicket() + inlines_ticket() == 6, "an inline function that this program has as well");
	bool rejected = false;
	try {
		(void) inlines_checked(-1);
	} catch (const std::invalid_argument&) {
		rejected = inlines_checked(3) == 3;
	}
	check(rejected, "an exception of an inline function");
#endif

	if (failures == 0) {
		std::puts("aot: all checks passed");
	}
	return failures == 0 ? 0 : 1;
}
