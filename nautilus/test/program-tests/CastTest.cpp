#include "CastMatrix.hpp"

namespace nautilus::engine {

namespace {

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

TEMPLATE_TEST_CASE("Casts of every type to every type", "[program]", int8_t, int16_t, int32_t, int64_t) {
	castsToEveryType<TestType>();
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
