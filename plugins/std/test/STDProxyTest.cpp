
#include "FunctionTable.hpp"
#include "ProgramTest.hpp"
#include "nautilus/std/cmath.h"
#include "nautilus/std/cstdlib.h"
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <utility>

namespace nautilus::engine {

template <typename T>
val<T> absTest(val<T> x) {
	return abs(x);
}

template <typename T>
val<T> sinTest(val<T> x) {
	return sin(x);
}

auto getInt(val<const char*> str) {
	return atoi(str);
}

PROGRAM_TEST("cstdlib/atoi", getInt) {
	REQUIRE(f("42") == 42);
	REQUIRE(f("0") == 0);
}

template <typename T, val<T> (*parse)(const val<const char*>&) noexcept>
val<T> parsed(val<const char*> text) {
	return parse(text);
}

PROGRAM_TEST("cstdlib/atol", parsed<long, &atol>) {
	REQUIRE(f("  -42 and more") == -42);
	REQUIRE(f("9223372036854775807") == std::numeric_limits<int64_t>::max());
	REQUIRE(f("none") == 0);
}

PROGRAM_TEST("cstdlib/atoll", parsed<long long, &atoll>) {
	REQUIRE(f("  -42 and more") == -42);
	REQUIRE(f("-9223372036854775808") == std::numeric_limits<int64_t>::min());
	REQUIRE(f("none") == 0);
}

PROGRAM_TEST("cstdlib/atof", parsed<double, &atof>) {
	REQUIRE(f("-1.5e3x") == -1500.0);
	REQUIRE(f("0.1") == 0.1);
	REQUIRE(f("none") == 0.0);
	REQUIRE(f("-inf") == -std::numeric_limits<double>::infinity());
	REQUIRE(std::isnan(f("nan")));
}

template <typename T, val<T> (*parse)(const val<const char*>&, const val<const char**>&, const val<int>&) noexcept>
val<T> parsedInBase(val<const char*> text, val<const char**> end, val<int> base) {
	return parse(text, end, base);
}

template <typename T, val<T> (*parse)(const val<const char*>&, const val<const char**>&) noexcept>
val<T> parsedUpTo(val<const char*> text, val<const char**> end) {
	return parse(text, end);
}

TEST_CASE("cstdlib: the functions that parse an integer in a base are those of C", "[std][cstdlib]") {
	testing::forEachStage([](testing::Stage& stage) {
		const auto check = [](const auto& f, auto* expected) {
			for (const char* text : {"42", "  -7;", "0x1Fg", "077", "z", "", "99999999999999999999999", "-1"}) {
				for (const int base : {0, 8, 10, 16, 36}) {
					CAPTURE(text, base);
					const char* end = nullptr;
					char* expectedEnd = nullptr;
					CHECK(f(text, &end, base) == expected(text, &expectedEnd, base));
					CHECK(end == expectedEnd);
				}
			}
			CHECK(f("12", nullptr, 10) == 12);
		};
		check(stage.registerFunction(parsedInBase<long, &strtol>), &std::strtol);
		check(stage.registerFunction(parsedInBase<long long, &strtoll>), &std::strtoll);
		check(stage.registerFunction(parsedInBase<unsigned long, &strtoul>), &std::strtoul);
		check(stage.registerFunction(parsedInBase<unsigned long long, &strtoull>), &std::strtoull);
	});
}

TEST_CASE("cstdlib: the functions that parse a floating point value are those of C", "[std][cstdlib]") {
	testing::forEachStage([](testing::Stage& stage) {
		const auto check = [](const auto& f, const auto& withBase, auto* expected) {
			for (const char* text : {"0.1;", " -1.5e3", "0x1.8p1", "inf", "none", "", "1e999", "-0"}) {
				CAPTURE(text);
				const char* end = nullptr;
				char* expectedEnd = nullptr;
				const auto value = expected(text, &expectedEnd);
				CHECK(testing::isResult(f(text, &end), value, testing::Accuracy::Exact));
				CHECK(end == expectedEnd);
				end = nullptr;
				CHECK(testing::isResult(withBase(text, &end, 10), value, testing::Accuracy::Exact));
				CHECK(end == expectedEnd);
			}
			CHECK(f("0.5", nullptr) == 0.5);
		};
		check(stage.registerFunction(parsedUpTo<float, &strtof>), stage.registerFunction(parsedInBase<float, &strtof>),
		      &std::strtof);
		check(stage.registerFunction(parsedUpTo<double, &strtod>),
		      stage.registerFunction(parsedInBase<double, &strtod>), &std::strtod);
	});
}

val<void*> allocateZeroed(val<size_t> num, val<size_t> size) {
	return calloc(num, size);
}

PROGRAM_TEST("cstdlib/allocateZeroed", allocateZeroed) {
	for (const auto& [num, size] : {std::pair<size_t, size_t> {3, 100}, {100, 3}, {16, 64}, {1, 1}}) {
		// calloc may get this memory again, which has other values then
		void* used = std::malloc(num * size);
		std::memset(used, 0x55, num * size);
		std::free(used);

		auto* memory = static_cast<uint8_t*>(f(num, size));
		REQUIRE(memory != nullptr);
		CHECK(std::all_of(memory, memory + num * size, [](uint8_t byte) { return byte == 0; }));
		std::memset(memory, 1, num * size); // all of it can be used
		std::free(memory);
	}
}

val<uint64_t> allocateAndGrow(val<uint64_t> value, val<size_t> size) {
	auto memory = static_cast<val<uint64_t*>>(malloc(size));
	memory[0] = value;
	memory[size / sizeof(uint64_t) - size_t {1}] = value + uint64_t {1};
	auto grown = static_cast<val<uint64_t*>>(realloc(static_cast<val<void*>>(memory), size * size_t {100}));
	grown[size * size_t {100} / sizeof(uint64_t) - size_t {1}] = value;
	val<uint64_t> kept = grown[0] + grown[size / sizeof(uint64_t) - size_t {1}];
	free(static_cast<val<void*>>(grown));
	return kept;
}

PROGRAM_TEST("cstdlib/allocateAndGrow", allocateAndGrow) {
	REQUIRE(f(20, 16) == 41);
	REQUIRE(f(20, 4096) == 41);
}

val<void*> allocateAligned(val<size_t> alignment, val<size_t> size) {
	return aligned_alloc(alignment, size);
}

PROGRAM_TEST("cstdlib/allocateAligned", allocateAligned) {
	for (const size_t alignment : {16, 64, 4096}) {
		void* memory = f(alignment, 2 * alignment);
		REQUIRE(memory != nullptr);
		REQUIRE(reinterpret_cast<uintptr_t>(memory) % alignment == 0);
		std::memset(memory, 1, 2 * alignment);
		std::free(memory);
	}
}

PROGRAM_TEST("cmath/abs_f", absTest<float>) {
	REQUIRE(f(1.0f) == 1.f);
	REQUIRE(f(0.f) == 0.f);
	REQUIRE(f(-1.f) == 1.f);
	REQUIRE(f(INFINITY) == INFINITY);
}

PROGRAM_TEST("cmath/abs_d", absTest<double>) {
	REQUIRE(f(1.0) == 1.);
	REQUIRE(f(0.) == 0.);
	REQUIRE(f(-1.) == 1.);
	REQUIRE(f((double) INFINITY) == (double) INFINITY);
}

PROGRAM_TEST("cmath/sin_f", sinTest<float>) {
	REQUIRE(f(1.0f) == std::sin(1.0f));
	REQUIRE(f(0.f) == std::sin(0.f));
	REQUIRE(f(-1.f) == std::sin(-1.f));
	REQUIRE(std::isnan(f(INFINITY)));
}

PROGRAM_TEST("cmath/sin_d", sinTest<double>) {
	REQUIRE(f(1.0) == std::sin(1.0));
	REQUIRE(f(0.) == std::sin(0.));
	REQUIRE(f(-1.0) == std::sin(-1.0));
	REQUIRE(std::isnan(f((double) INFINITY)));
}

} // namespace nautilus::engine
