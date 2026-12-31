// Calls the functions of Generator.cpp and links nothing of Nautilus but its runtime libraries.
#include "called.h"
#include "inlined.h"
#ifdef WITH_CONTAINERS
#include "Containers.hpp"
#include "containers.h"
#include <stdexcept>
#include <vector>
#endif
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

/// Not known to the compiler, which would compute what is expected itself, and rounds some functions better than the
/// C library.
template <class T>
T argument() {
	volatile T value = static_cast<T>(sizeof(T) == 1 ? 100 : 1.0 + 0.75);
	return value;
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
	volatile float half = 0.5F;
	volatile double wideHalf = 0.5, quarter = 0.25;
	check(inlined_atanh_float(half), std::atanh(half), "atanh_float");
	check(called_atanh_double(wideHalf), std::atanh(wideHalf), "atanh_double");
	check(called_sin(half, quarter), static_cast<double>(std::sin(half)) + std::sin(quarter), "called sin");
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

#ifdef WITH_CONTAINERS
	// what the containers call are templates, which nautilus_add_aot_library copies
	std::vector<int64_t> values;
	containers_evens(&values, 1000);
	check(values.size(), size_t(500), "a vector that grows");
	check(values.back() + containers_at(&values, 1), int64_t(1000), "elements of a vector");
	const std::vector<Row> rows(100, Row {7, std::string(80, 'x')});
	std::vector<Row> copies;
	containers_copy_rows(const_cast<std::vector<Row>*>(&rows), &copies);
	check(copies.size() == 100 && copies.back().text == rows.back().text, true, "a vector of a class");
	std::string start = "a", suffix(40, 'b');
	check(containers_append_twice(&start, &suffix), int64_t(82), "a string");
	check(start == "a" + suffix + suffix + "!", true, "its characters");
	bool thrown = false;
	try {
		containers_at(&values, 5000);
	} catch (const std::out_of_range&) {
		thrown = true;
	}
	check(thrown, true, "an index out of range");
#endif

	if (failures == 0) {
		std::puts("aot: all checks passed");
	}
	return failures == 0 ? 0 : 1;
}
