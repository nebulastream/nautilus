#include "CastFunctions.hpp"
#include "ProgramTest.hpp"
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

// The casts are a matrix, types by types, so the programs are made by a template instead of one PROGRAM_TEST each.

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

/// The name of a type in the names of the programs and their reference dumps.
template <typename T>
std::string typeName() {
	if constexpr (std::is_same_v<T, bool>) {
		return "bool";
	} else if constexpr (std::is_same_v<T, float>) {
		return "f";
	} else if constexpr (std::is_same_v<T, double>) {
		return "d";
	} else if constexpr (std::is_pointer_v<T>) {
		return "ptr";
	} else {
		return (std::is_signed_v<T> ? "i" : "ui") + std::to_string(sizeof(T) * 8);
	}
}

/// Interesting values of a type, whose casts to @p Out are defined in C++.
template <typename In, typename Out>
std::vector<In> inputs() {
	using Limits = std::numeric_limits<In>;
	if constexpr (std::is_same_v<In, bool>) {
		return {false, true};
	} else if constexpr (std::is_integral_v<In>) {
		// around the limits of every narrower type too, where a truncated value changes its sign
		std::vector<In> values {0, 1, 100, In(-1), Limits::min(), Limits::max()};
		for (const int64_t limit : {INT64_C(1) << 7, INT64_C(1) << 8, INT64_C(1) << 15, INT64_C(1) << 16,
		                            INT64_C(1) << 31, INT64_C(1) << 32, INT64_C(1) << 40}) {
			for (const int64_t value : {limit - 1, limit, limit + 72, -limit, -limit - 1}) {
				values.push_back(static_cast<In>(value));
			}
		}
		return values;
	} else if constexpr (std::is_same_v<Out, bool>) {
		return {In(0), In(-0.0), In(0.5), In(-1), Limits::quiet_NaN()};
	} else if constexpr (std::is_floating_point_v<Out>) {
		return {In(0), In(-0.0), In(1.5), In(-1.5), In(1e10), Limits::infinity()};
	} else {
		// what is out of range is undefined in C++; Nautilus saturates it (ArithmeticSemanticsTest)
		std::vector<In> values {In(0), In(1.9), In(100.5)};
		if constexpr (std::is_signed_v<Out>) {
			values.insert(values.end(), {In(-1.9), In(-100.5)});
		} else if constexpr (sizeof(Out) == 8) {
			// up to 2^64, where a signed conversion overflows (issue #328)
			values.insert(values.end(),
			              {In(4294967296.0), In(4611686018427387904.0), In(9223372036854775808.0),
			               In(16500484545456129080.0), std::nextafter(In(18446744073709551616.0), In(0))});
		}
		return values;
	}
}

template <typename In, typename Out>
void checkCasts(auto& f) {
	for (const In input : inputs<In, Out>()) {
		CAPTURE(+input);
		REQUIRE(f(input) == static_cast<Out>(input));
	}
}

/// Every cast has a reference dump, but those from bool and to anything but an integer.
template <typename In, typename Out>
constexpr auto castDump = std::is_same_v<In, bool> || std::is_same_v<Out, bool> || std::is_floating_point_v<Out>
                              ? ProgramOptions::Dump::IfPresent
                              : ProgramOptions::Dump::Required;

template <typename In, typename Out>
void castTest() {
	const auto types = typeName<In>() + "_" + typeName<Out>();
	const ProgramOptions options {.referenceDump = castDump<In, Out>};
	checkProgram(
	    "cast-tests/staticCast_" + types, staticCastExpression<In, Out>, [](auto& f) { checkCasts<In, Out>(f); },
	    options);
	if constexpr (castDump<In, Out> == ProgramOptions::Dump::Required) {
		checkProgram(
		    "cast-tests/implicitCast_" + types, implicitCastExpression<In, Out>,
		    [](auto& f) { checkCasts<In, Out>(f); }, options);
	}
}

template <typename In, typename... Out>
void castTests() {
	(castTest<In, Out>(), ...);
}

/// A truncated value whose upper bits would show: the comparison reads the whole register. (AsmJit's x86-64 lowering
/// left (int8_t) 200 at 200.)
template <typename In, typename Narrow>
val<bool> truncatedIsPositive(val<In> x) {
	val<Narrow> n = static_cast<val<Narrow>>(x);
	return n > val<Narrow>(0);
}

template <typename In, typename Narrow>
void truncationTest() {
	checkProgram("cast-tests/truncatedIsPositive_" + typeName<In>() + "_" + typeName<Narrow>(),
	             truncatedIsPositive<In, Narrow>, [](auto& f) {
		             for (const In input : inputs<In, Narrow>()) {
			             CAPTURE(input);
			             REQUIRE(f(input) == (static_cast<Narrow>(input) > 0));
		             }
	             });
}

template <typename Out>
void pointerToNumberTest() {
	checkProgram("cast-tests/staticCast_ptr_" + typeName<Out>(), staticCastExpression<void*, Out>, [](auto& f) {
		int32_t x = 42;
		REQUIRE(f(&x) == static_cast<Out>(reinterpret_cast<uintptr_t>(&x)));
	});
}

template <typename In>
void numberToPointerTest() {
	checkProgram("cast-tests/staticCast_" + typeName<In>() + "_ptr", staticCastExpression<In, void*>, [](auto& f) {
		int32_t x = 42;
		REQUIRE(f(static_cast<In>(reinterpret_cast<uintptr_t>(&x))) == &x);
	});
}

} // namespace

TEMPLATE_TEST_CASE("Casts of every type to every type", "[program]", int8_t, int16_t, int32_t, int64_t, uint8_t,
                   uint16_t, uint32_t, uint64_t, float, double, bool) {
	castTests<TestType, int8_t, int16_t, int32_t, int64_t, uint8_t, uint16_t, uint32_t, uint64_t, float, double,
	          bool>();
}

TEST_CASE("A truncated integer has no upper bits", "[program]") {
	truncationTest<int32_t, int8_t>();
	truncationTest<int32_t, int16_t>();
	truncationTest<int64_t, int8_t>();
}

TEMPLATE_TEST_CASE("Casts of pointers to numbers", "[program]", int8_t, int16_t, int32_t, int64_t, uint8_t, uint16_t,
                   uint32_t, uint64_t, float, double) {
	pointerToNumberTest<TestType>();
}

TEMPLATE_TEST_CASE("Casts of integers to pointers", "[program]", int64_t, uint64_t) {
	numberToPointerTest<TestType>();
}

namespace {

/// A constant that the conversion folds: rounded once, not first to a double and then to a float.
template <typename Int>
val<float> constantToFloat() {
	val<Int> x = static_cast<Int>(4611686293305294849); // just above the middle of two floats
	return static_cast<val<float>>(x);
}

} // namespace

PROGRAM_TEST("cast-tests/constantToFloat_i64", constantToFloat<int64_t>) {
	REQUIRE(f() == static_cast<float>(int64_t {4611686293305294849}));
}

PROGRAM_TEST("cast-tests/constantToFloat_ui64", constantToFloat<uint64_t>) {
	REQUIRE(f() == static_cast<float>(uint64_t {4611686293305294849}));
}

} // namespace nautilus::engine
