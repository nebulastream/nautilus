// What `StaticFor` and `StaticForEach` of nautilus/control_flow.hpp compute. How they are traced is in
// tracing-tests/StaticForTraceTest.cpp.
#include "ProgramTest.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <cstdint>
#include <type_traits>
#include <vector>

namespace nautilus::engine {

namespace {

val<int64_t> sumOfColumns(val<int64_t*> row) {
	const size_t columns = 4;
	val<int64_t> sum = 0;
	StaticFor(0, columns, [&](auto i) {
		static_assert(std::is_same_v<decltype(i), size_t>);
		sum = sum * 10 + row[i];
	});
	return sum;
}

val<int64_t> bounds(val<int64_t> x) {
	val<int64_t> sum = x;
	StaticFor(-3, 7, 4, [&](int i) { sum = sum * 10 + i; }); // -3, 1, 5
	StaticFor(5, 5, [&](int) { sum = 0; });
	StaticFor(5, 2, [&](int) { sum = 0; });
	for (static_val<int> outer = 0; outer < 3; ++outer) {
		StaticFor(0, outer, [&](static_val<int64_t> i) { sum = sum + i; }); // 0 + 1
	}
	return sum;
}

/// The index after the last one does not fit the type.
val<int64_t> endOfType(val<int64_t> x) {
	val<int64_t> sum = x;
	StaticFor(uint8_t {250}, uint8_t {255}, uint8_t {2}, [&](uint8_t i) { sum = sum + i; }); // 250, 252, 254
	StaticFor(int8_t {-100}, int8_t {127}, int8_t {100}, [&](int8_t i) { sum = sum + i; });  // -100, 0, 100
	return sum;
}

val<int64_t> nestedStatic(val<int64_t> x) {
	val<int64_t> sum = x;
	StaticFor(0, 3, [&](int i) {
		StaticFor(i, 3, [&](int j) { If(sum % 2 == 0, [&] { sum = sum + i + j; }, [&] { sum = sum * 3; }); });
	});
	return sum;
}
int64_t nestedStaticExpected(int64_t sum) {
	for (int i = 0; i < 3; ++i) {
		for (int j = i; j < 3; ++j) {
			sum = sum % 2 == 0 ? sum + i + j : sum * 3;
		}
	}
	return sum;
}

val<int64_t> breakAndContinue(val<int64_t*> row, val<int64_t> limit) {
	val<int64_t> sum = 0;
	StaticFor(0, 6, [&](int i) {
		val<int64_t> value = row[i];
		If(value < 0, [&] { Continue(); });
		If(value > limit, [&] { Break(); });
		sum = sum + value;
	});
	return sum;
}

/// The exits leave the unrolled loop, not the one around it, and the other way round.
val<int64_t> exitsInMixedLoops(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(0, n, [&](val<int64_t> i) {
		StaticFor(0, 4, [&](int j) {
			If(i == j, [&] { Break(); });
			sum = sum + 1;
		});
		sum = sum + 100;
	});
	StaticFor(0, 3, [&](int j) {
		For(0, n, [&](val<int64_t> i) {
			If(i > j, [&] { Break(); });
			sum = sum + 10000;
		});
		If(n == 1, [&] { Continue(); });
		sum = sum + 1000000;
	});
	return sum;
}
int64_t exitsInMixedLoopsExpected(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		sum += 100 + (i < 4 ? i : 4);
	}
	for (int64_t j = 0; j < 3; ++j) {
		sum += 10000 * (n < j + 1 ? n : j + 1) + (n == 1 ? 0 : 1000000);
	}
	return sum;
}

val<int64_t> indexOf(val<int64_t*> row, val<int64_t> wanted) {
	StaticFor(0, 6, [&](int64_t i) { If(row[i] == wanted, [&] { Return(val<int64_t>(i)); }); });
	return -1;
}

/// Exits that C++ decides: what follows them is not in the compiled code.
val<int64_t> exitsOfTheHost(val<int64_t> x) {
	val<int64_t> sum = x;
	StaticFor(0, 1000000000, [&](int i) {
		if (i == 1) {
			Continue();
		}
		if (i == 4) {
			Break();
		}
		sum = sum * 10 + i;
	});
	return sum;
}

val<int64_t> everyPathReturns(val<int64_t> x) {
	StaticFor(0, 3, [&](int i) { If(x > 10, [&] { Return(x + i); }, [&] { Return(x - 1); }); });
	return 0;
}

val<int64_t> nativeBranches(val<int64_t*> row) {
	val<int64_t> negative = 0;
	val<int64_t> other = 0;
	StaticFor(0, 6, [&](int i) {
		if (row[i] < 0) {
			negative = negative + 1;
		} else {
			other = other + 1;
		}
	});
	if (other > 4) { // replays what is in front of it
		other = other * 2;
	}
	return negative * 100 + other;
}

val<int64_t> staticInNativeLoop(val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		StaticFor(0, 3, [&](int j) {
			if (i == j) {
				Continue();
			}
			sum = sum + j;
		});
	}
	return sum;
}
int64_t staticInNativeLoopExpected(int64_t n) {
	int64_t sum = 0;
	for (int64_t i = 0; i < n; ++i) {
		sum += i < 3 ? 3 - i : 3;
	}
	return sum;
}

struct Field {
	int64_t offset;
	bool nullable;
};

val<int64_t> sumOfFields(val<int64_t*> row) {
	const std::vector<Field> fields {{0, false}, {2, true}, {5, false}, {1, true}};
	val<int64_t> sum = 0;
	StaticForEach(fields, [&](const Field& field) {
		val<int64_t> value = row[field.offset];
		if (field.nullable) {
			If(value < 0, [&] { Continue(); });
		}
		sum = sum + value;
	});
	return sum;
}

val<int64_t> elementsAreReferences(val<int64_t> x) {
	std::vector<val<int64_t>> values {x, x + 1, x + 2};
	StaticForEach(values, [&](val<int64_t>& value) { If(value % 2 == 0, [&] { value = value * 10; }); });
	val<int64_t> sum = 0;
	StaticForEach(values, [&](const auto& value) { sum = sum + value; });
	return sum;
}

val<int64_t> rangesOfTheHost(val<int64_t> x) {
	val<int64_t> sum = x;
	const int weights[] = {1, 2, 3};
	StaticForEach(weights, [&](int weight) { sum = sum * 10 + weight; });
	StaticForEach(std::array<int, 2> {4, 5}, [&](auto weight) { sum = sum * 10 + weight; });
	StaticForEach(std::vector<int> {}, [&](int) { sum = 0; });
	StaticForEach(static_enumerable(weights), [&](auto entry) { sum = sum + entry.index * entry.element; }); // 2 + 6
	return sum;
}

std::array<int64_t, 6> numbers {4, -3, 7, 1, -5, 9};

} // namespace

PROGRAM_TEST("static-for-tests/sumOfColumns", sumOfColumns) {
	std::array<int64_t, 4> row {1, 2, 3, 4};
	CHECK(f(row.data()) == 1234);
}

PROGRAM_TEST("static-for-tests/bounds", bounds) {
	CHECK(f(0) == -300 + 10 + 5 + 1);
	CHECK(f(1) == 1000 - 300 + 10 + 5 + 1);
}

PROGRAM_TEST("static-for-tests/endOfType", endOfType) {
	CHECK(f(0) == 250 + 252 + 254);
}

PROGRAM_TEST("static-for-tests/nestedStatic", nestedStatic) {
	for (const int64_t x : {0, 1, 2, 7}) {
		CHECK(f(x) == nestedStaticExpected(x));
	}
}

PROGRAM_TEST("static-for-tests/breakAndContinue", breakAndContinue) {
	CHECK(f(numbers.data(), 100) == 21);
	CHECK(f(numbers.data(), 8) == 12);
	CHECK(f(numbers.data(), 0) == 0);
}

PROGRAM_TEST("static-for-tests/exitsInMixedLoops", exitsInMixedLoops) {
	for (const int64_t n : {0, 1, 2, 3, 7}) {
		CHECK(f(n) == exitsInMixedLoopsExpected(n));
	}
}

PROGRAM_TEST("static-for-tests/indexOf", indexOf) {
	CHECK(f(numbers.data(), 4) == 0);
	CHECK(f(numbers.data(), 9) == 5);
	CHECK(f(numbers.data(), 8) == -1);
}

PROGRAM_TEST("static-for-tests/exitsOfTheHost", exitsOfTheHost) {
	CHECK(f(5) == 5023);
}

PROGRAM_TEST("static-for-tests/everyPathReturns", everyPathReturns) {
	CHECK(f(20) == 20);
	CHECK(f(3) == 2);
}

PROGRAM_TEST("static-for-tests/nativeBranches", nativeBranches) {
	CHECK(f(numbers.data()) == 204);
	std::array<int64_t, 6> positive {1, 2, 3, 4, 5, 6};
	CHECK(f(positive.data()) == 12);
}

PROGRAM_TEST("static-for-tests/staticInNativeLoop", staticInNativeLoop) {
	for (const int64_t n : {0, 1, 2, 5}) {
		CHECK(f(n) == staticInNativeLoopExpected(n));
	}
}

PROGRAM_TEST("static-for-tests/sumOfFields", sumOfFields) {
	CHECK(f(numbers.data()) == 4 + 7 + 9);
	std::array<int64_t, 6> row {1, 2, -4, 0, 0, -8};
	CHECK(f(row.data()) == 1 - 8 + 2);
}

PROGRAM_TEST("static-for-tests/elementsAreReferences", elementsAreReferences) {
	CHECK(f(2) == 20 + 3 + 40);
	CHECK(f(1) == 1 + 20 + 3);
}

PROGRAM_TEST("static-for-tests/rangesOfTheHost", rangesOfTheHost) {
	CHECK(f(0) == 12345 + 8);
}

TEST_CASE("Unrolled loops whose iterations start over compute the same") {
	testing::checkProgramsWith("static-for-tests", [](engine::Options& options) {
		options.setOption("tracing.forceConstructRestarts", true);
	});
}

TEST_CASE("StaticFor rejects a step that does not count up") {
	CHECK_THROWS_AS(StaticFor(0, 4, 0, [](int) {}), RuntimeException);
	CHECK_THROWS_AS(StaticFor(4, 0, -1, [](int) {}), RuntimeException);
}

} // namespace nautilus::engine
