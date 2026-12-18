
#include "nautilus/val.hpp"
#include "nautilus/val_concepts.hpp"
#include <catch2/catch_all.hpp>
#include <iostream>

namespace nautilus {

template <typename LHS, typename RHS>
bool defineOperator() {
	if constexpr (requires(LHS l, RHS r) { l & r; }) {
		return true;
	} else {
		return false;
	}
}

// val<bool> converts to bool only explicitly (in conditions, static_cast): a C++ bool that holds a traced condition
// is not part of the trace and gives wrong results when it is used after another traced operation.
static_assert(!std::is_convertible_v<val<bool>, bool>);
static_assert(std::is_constructible_v<bool, val<bool>>);
// ... but it converts to arithmetic vals without a branch
static_assert(std::is_convertible_v<val<bool>, val<int32_t>>);
static_assert(std::is_convertible_v<val<bool>, val<double>>);

TEMPLATE_TEST_CASE("Val Concept Test", "[value][template]", int8_t, int16_t, int32_t, int64_t, uint8_t, uint16_t,
                   uint32_t, uint64_t, size_t, float, double) {
	SECTION("convertible_to_fundamental") {
		REQUIRE(convertible_to_fundamental<TestType>);
		REQUIRE(convertible_to_fundamental<const TestType>);
	}

	SECTION("is_arithmetic") {
		REQUIRE(is_arithmetic<TestType>);
		REQUIRE(is_arithmetic<const TestType>);
	}
	SECTION("is_ptr") {
		REQUIRE(!is_ptr<TestType>);
		REQUIRE(!is_ptr<const TestType>);
		REQUIRE(is_ptr<TestType*>);
		REQUIRE(is_ptr<const TestType*>);
	}
	SECTION("is_arithmetic_ptr") {
		REQUIRE(!is_arithmetic_ptr<TestType>);
		REQUIRE(!is_arithmetic_ptr<const TestType>);
		REQUIRE(is_arithmetic_ptr<TestType*>);
		REQUIRE(is_arithmetic_ptr<const TestType*>);
	}
	SECTION("is_void_ptr") {
		REQUIRE(!is_void_ptr<TestType>);
		REQUIRE(!is_void_ptr<const TestType>);
		REQUIRE(!is_void_ptr<TestType*>);
		REQUIRE(!is_void_ptr<const TestType*>);
	}
	SECTION("is_enum") {
		REQUIRE(!is_enum<TestType>);
		REQUIRE(!is_enum<const TestType>);
		REQUIRE(!is_enum<TestType*>);
		REQUIRE(!is_enum<const TestType*>);
	}
	SECTION("is_val") {
		REQUIRE(is_val<TestType>);
		REQUIRE(is_val<const TestType>);
	}
	SECTION("is_val_type") {
		REQUIRE(!is_val_type<TestType>);
		REQUIRE(is_val_type<val<TestType>>);
	}
	SECTION("checkOpDefine") {
		REQUIRE(defineOperator<val<int>, val<int>>());
		REQUIRE(defineOperator<val<int>&, val<int>>());
		REQUIRE(defineOperator<val<int>&, val<int>&>());
		REQUIRE(defineOperator<val<int>&, val<int>&>());
		REQUIRE(defineOperator<val<int>&, int&>());
		REQUIRE(defineOperator<val<int>&, int&>());
		REQUIRE(!defineOperator<val<float>, val<float>>());
	}
}
} // namespace nautilus
