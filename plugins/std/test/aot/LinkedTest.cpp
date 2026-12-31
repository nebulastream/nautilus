// Calls the functions of Generator.cpp and links nothing of Nautilus but its runtime libraries.
#include "called.h"
#include "inlined.h"
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <string_view>

namespace {

int failures = 0;

template <class T>
void check(T actual, T expected, const char* what) {
	if (actual != expected) {
		std::fprintf(stderr, "FAILED: %s\n", what);
		++failures;
	}
}

template <class T>
T argument() {
	return static_cast<T>(sizeof(T) == 1 ? 100 : 1.0 + 0.75);
}

} // namespace

int main() {
	// (atanh of it is not a number, which differs from itself)
#define FUNCTION1(NAME, T)                                                                                             \
	if (const T x = argument<T>(); std::string_view(#NAME) != "atanh") {                                               \
		using R = decltype(inlined_##NAME##_##T(x));                                                                   \
		check(inlined_##NAME##_##T(x), static_cast<R>(std::NAME(x)), "inlined " #NAME "_" #T);                         \
		check(called_##NAME##_##T(x), static_cast<R>(std::NAME(x)), "called " #NAME "_" #T);                           \
	}
#define FUNCTION2(NAME, T)                                                                                             \
	{                                                                                                                  \
		const T x = argument<T>(), y = static_cast<T>(0.5);                                                            \
		using R = decltype(inlined_##NAME##_##T(x, y));                                                                \
		check(inlined_##NAME##_##T(x, y), static_cast<R>(std::NAME(x, y)), "inlined " #NAME "_" #T);                   \
		check(called_##NAME##_##T(x, y), static_cast<R>(std::NAME(x, y)), "called " #NAME "_" #T);                     \
	}
#include "Functions.inc.hpp"
	check(inlined_atanh_float(0.5F), std::atanh(0.5F), "atanh_float");
	check(called_atanh_double(0.5), std::atanh(0.5), "atanh_double");
	check(called_sin(0.5F, 0.25), static_cast<double>(std::sin(0.5F)) + std::sin(0.25), "called sin");
	check(std::abs(inlined_sin(0.5F, 0.25) - called_sin(0.5F, 0.25)) < 1e-6, true, "inlined sin");

	int64_t sum = 1;
	check(inlined_add(&sum, 2) + called_add(&sum, 3), int64_t(4), "atomic additions");
	check(sum, int64_t(6), "their result");
	int32_t value = 1, expected = 1;
	check(inlined_exchange(&value, &expected, 2), true, "an exchange");
	check(called_exchange(&value, &expected, 3), false, "an exchange of another value");
	check(expected, 2, "what it found");
	char text[] = "4711";
	check(inlined_parse(text) + called_parse(text), int64_t(9422), "functions of the C library");

	if (failures == 0) {
		std::puts("aot: all checks passed");
	}
	return failures == 0 ? 0 : 1;
}
