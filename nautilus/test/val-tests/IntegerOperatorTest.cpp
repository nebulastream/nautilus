#include <catch2/catch_all.hpp>
#include <cstdint>
#include <nautilus/val.hpp>
#include <type_traits>

namespace nautilus {

// The operators that 0.3 did not have; the others are tested by the API-compatibility suite.
TEMPLATE_TEST_CASE("Integer operators later than 0.3", "[value][template]", int8_t, int16_t, int32_t, int64_t, uint8_t,
                   uint16_t, uint32_t, uint64_t) {
	SECTION("~") {
		const auto f1 = val<TestType>(static_cast<TestType>(42));
		auto res = ~f1; // promoted, as in C++
		STATIC_REQUIRE(std::is_same_v<decltype(res), val<decltype(~TestType {})>>);
		REQUIRE(static_cast<bool>(res == ~static_cast<TestType>(42)));
		REQUIRE(static_cast<bool>(~res == static_cast<TestType>(42)));
	}
	SECTION("++") {
		auto f1 = val<TestType>(static_cast<TestType>(3));
		auto res = f1++;
		REQUIRE(static_cast<bool>(res == static_cast<TestType>(3)));
		REQUIRE(static_cast<bool>(f1 == static_cast<TestType>(4)));
		auto res2 = ++f1;
		REQUIRE(static_cast<bool>(res2 == static_cast<TestType>(5)));
		REQUIRE(static_cast<bool>(f1 == static_cast<TestType>(5)));
	}
}

} // namespace nautilus
