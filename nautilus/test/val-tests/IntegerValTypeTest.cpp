
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <iostream>
#include <limits>

namespace nautilus {

TEMPLATE_TEST_CASE("Integer Val Operation Test", "[value][template]", int8_t, int16_t, int32_t, int64_t, uint8_t,
                   uint16_t, uint32_t, uint64_t) {
	SECTION("comparison operators") {
		SECTION("==") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			val<TestType> f2 = f1;
			REQUIRE(static_cast<bool>(f2 == static_cast<TestType>(42)));
		}
		SECTION("!=") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			REQUIRE(static_cast<bool>(f1 != static_cast<TestType>(1)));
		}
		SECTION(">") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			REQUIRE(static_cast<bool>(f1 > static_cast<TestType>(1)));
		}
		SECTION("<") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			REQUIRE(static_cast<bool>(f1 < static_cast<TestType>(100)));
		}
		SECTION(">=") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			REQUIRE(static_cast<bool>(f1 >= static_cast<TestType>(42)));
			REQUIRE(static_cast<bool>(f1 >= static_cast<TestType>(1)));
		}
		SECTION("<=") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			REQUIRE(static_cast<bool>(f1 <= static_cast<TestType>(100)));
			REQUIRE(static_cast<bool>(f1 <= static_cast<TestType>(42)));
		}
	}
	SECTION("bitwise operators") {
		SECTION("&") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			auto f2 = val<TestType>(static_cast<TestType>(42));
			auto res = f1 & f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(42)));
		}
		SECTION("|") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			auto f2 = val<TestType>(static_cast<TestType>(42));
			auto res = f1 | f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(42)));
		}
		SECTION("^") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			auto f2 = val<TestType>(static_cast<TestType>(42));
			auto res = f1 ^ f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(0)));
		}
		SECTION("~") {
			const auto f1 = val<TestType>(static_cast<TestType>(42));
			auto res = ~f1; // promoted, as in C++
			STATIC_REQUIRE(std::is_same_v<decltype(res), val<decltype(~TestType {})>>);
			REQUIRE(static_cast<bool>(res == ~static_cast<TestType>(42)));
			REQUIRE(static_cast<bool>(~res == static_cast<TestType>(42)));
		}
		SECTION("<<") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			auto f2 = val<TestType>(static_cast<TestType>(2));
			auto res = f1 << f2;
			auto ref = static_cast<TestType>(42) << static_cast<TestType>(2);
			bool t = static_cast<bool>(res == ref);
			REQUIRE(t);
		}
		SECTION(">>") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			auto f2 = val<TestType>(static_cast<TestType>(2));
			auto res = f1 >> f2;
			auto ref = static_cast<TestType>(42) >> static_cast<TestType>(2);
			REQUIRE(static_cast<bool>(res == ref));
		}
		SECTION(">> highbit lhs") {
			auto highbit = std::numeric_limits<TestType>::max();
			auto f1 = val<TestType>(highbit);
			auto f2 = val<TestType>(static_cast<TestType>(1));
			auto res = f1 >> f2;
			auto ref = static_cast<TestType>(highbit >> static_cast<TestType>(1));
			REQUIRE(static_cast<bool>(res == ref));
		}
		SECTION(">> highbit rhs") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			auto shift = static_cast<TestType>(sizeof(TestType) * 8 - 1);
			auto f2 = val<TestType>(shift);
			auto res = f1 >> f2;
			auto ref = static_cast<TestType>(static_cast<TestType>(42) >> shift);
			REQUIRE(static_cast<bool>(res == ref));
		}
		SECTION(">> highbit both") {
			auto highbit = std::numeric_limits<TestType>::max();
			auto shift = static_cast<TestType>(sizeof(TestType) * 8 - 1);
			auto f1 = val<TestType>(highbit);
			auto f2 = val<TestType>(shift);
			auto res = f1 >> f2;
			auto ref = static_cast<TestType>(highbit >> shift);
			REQUIRE(static_cast<bool>(res == ref));
		}
	}
	SECTION("arithmetic operators") {
		SECTION("+") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			//  auto f2 = val<TestType>(static_cast<TestType>(42));
			auto res = f1 + static_cast<TestType>(42);
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(84)));
		}
		SECTION("-") {
			auto f1 = val<TestType>(static_cast<TestType>(42));
			auto f2 = val<TestType>(static_cast<TestType>(42));
			auto res = f1 - f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(0)));
		}
		SECTION("*") {
			auto f1 = val<TestType>(static_cast<TestType>(5));
			auto f2 = val<TestType>(static_cast<TestType>(5));
			auto res = f1 * f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(25)));
		}
		SECTION("/") {
			auto f1 = val<TestType>(static_cast<TestType>(21));
			auto f2 = val<TestType>(static_cast<TestType>(7));
			auto res = f1 / f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(3)));
		}
		SECTION("%") {
			auto f1 = val<TestType>(static_cast<TestType>(13));
			auto f2 = val<TestType>(static_cast<TestType>(5));
			auto res = f1 % f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(3)));
		}
		SECTION("% zero remainder") {
			auto f1 = val<TestType>(static_cast<TestType>(15));
			auto f2 = val<TestType>(static_cast<TestType>(5));
			auto res = f1 % f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(0)));
		}
		SECTION("% dividend less than divisor") {
			auto f1 = val<TestType>(static_cast<TestType>(3));
			auto f2 = val<TestType>(static_cast<TestType>(10));
			auto res = f1 % f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(3)));
		}
		SECTION("% dividend equals divisor") {
			auto f1 = val<TestType>(static_cast<TestType>(7));
			auto f2 = val<TestType>(static_cast<TestType>(7));
			auto res = f1 % f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(0)));
		}
		SECTION("% power of two divisor") {
			auto f1 = val<TestType>(static_cast<TestType>(17));
			auto f2 = val<TestType>(static_cast<TestType>(8));
			auto res = f1 % f2;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(1)));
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
		SECTION("--") {
			auto f1 = val<TestType>(static_cast<TestType>(3));
			auto res = f1--;
			REQUIRE(static_cast<bool>(res == static_cast<TestType>(3)));
			REQUIRE(static_cast<bool>(f1 == static_cast<TestType>(2)));
			auto res2 = --f1;
			REQUIRE(static_cast<bool>(res2 == static_cast<TestType>(1)));
			REQUIRE(static_cast<bool>(f1 == static_cast<TestType>(1)));
		}
		SECTION("+=") {
			auto f1 = val<TestType>(static_cast<TestType>(3));
			f1 += static_cast<TestType>(3);
			REQUIRE(static_cast<bool>(f1 == static_cast<TestType>(6)));
		}
	}
	SECTION("overflow and underflow behavior") {
		SECTION("max value identity") {
			auto max_val = val<TestType>(std::numeric_limits<TestType>::max());
			REQUIRE(static_cast<bool>(max_val == std::numeric_limits<TestType>::max()));
		}
		SECTION("min value identity") {
			auto min_val = val<TestType>(std::numeric_limits<TestType>::min());
			REQUIRE(static_cast<bool>(min_val == std::numeric_limits<TestType>::min()));
		}
		SECTION("unsigned overflow wraparound") {
			// Guard against integer promotion for small types (uint8/uint16 get promoted to int)
			if constexpr (std::is_unsigned_v<TestType> && sizeof(TestType) >= sizeof(int)) {
				// Unsigned overflow is well-defined: max + 1 wraps to 0
				auto max_val = val<TestType>(std::numeric_limits<TestType>::max());
				auto one = val<TestType>(static_cast<TestType>(1));
				auto res = max_val + one;
				REQUIRE(static_cast<bool>(res == static_cast<TestType>(0)));
			}
		}
		SECTION("unsigned underflow wraparound") {
			// Guard against integer promotion for small types (uint8/uint16 get promoted to int)
			if constexpr (std::is_unsigned_v<TestType> && sizeof(TestType) >= sizeof(int)) {
				// Unsigned underflow: 0 - 1 wraps to max
				auto zero = val<TestType>(static_cast<TestType>(0));
				auto one = val<TestType>(static_cast<TestType>(1));
				auto res = zero - one;
				REQUIRE(static_cast<bool>(res == std::numeric_limits<TestType>::max()));
			}
		}
		SECTION("unsigned multiply max by two") {
			// Guard against integer promotion for small types (uint8/uint16 get promoted to int)
			if constexpr (std::is_unsigned_v<TestType> && sizeof(TestType) >= sizeof(int)) {
				// (2^N - 1) * 2 mod 2^N = 2^N - 2
				auto two = val<TestType>(static_cast<TestType>(2));
				auto max_val = val<TestType>(std::numeric_limits<TestType>::max());
				auto res = max_val * two;
				REQUIRE(static_cast<bool>(res == static_cast<TestType>(std::numeric_limits<TestType>::max() - 1)));
			}
		}
	}
	SECTION("C++ semantic equivalence") {
		SECTION("chained prefix increment ++(++x)") {
			// C++ allows ++(++x), so val<T> should too
			auto f1 = val<TestType>(static_cast<TestType>(3));
			++(++f1);
			REQUIRE(static_cast<bool>(f1 == static_cast<TestType>(5)));
		}
		SECTION("chained prefix decrement --(--x)") {
			// C++ allows --(--x), so val<T> should too
			auto f1 = val<TestType>(static_cast<TestType>(5));
			--(--f1);
			REQUIRE(static_cast<bool>(f1 == static_cast<TestType>(3)));
		}
		SECTION("unary plus on const value") {
			// C++ allows +x on const values
			const auto f1 = val<TestType>(static_cast<TestType>(42));
			auto res = +f1;
			// Result should be promoted to int for small types
			if constexpr (sizeof(TestType) < sizeof(int)) {
				REQUIRE(static_cast<bool>(res == 42));
			} else {
				REQUIRE(static_cast<bool>(res == static_cast<TestType>(42)));
			}
		}
		SECTION("unary minus on const value") {
			// C++ allows -x on const values
			const auto f1 = val<TestType>(static_cast<TestType>(42));
			auto res = -f1;
			// Note: the operand is promoted, so only unsigned types of the size of int or more wrap around
			auto expected = -static_cast<TestType>(42);
			REQUIRE(static_cast<bool>(res == expected));
		}
		SECTION("move assignment") {
			// C++ supports move assignment for arithmetic types
			auto f1 = val<TestType>(static_cast<TestType>(42));
			val<TestType> f2;
			f2 = std::move(f1);
			REQUIRE(static_cast<bool>(f2 == static_cast<TestType>(42)));
		}
	}
}
} // namespace nautilus
