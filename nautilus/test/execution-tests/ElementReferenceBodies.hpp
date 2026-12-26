#pragma once

#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

/// The operators that read an element (`p[i]`, `*p`, a `val<T&>`): every one of them, with a val, a literal, a
/// static_val, another element, one of a `const T*`, and a `const val<T&>`, on either side. Each body is a template
/// that also runs on native pointers and values, where C++ computes the expected results.
/// ElementAssignmentExecutionTest.cpp tests the operators that modify an element. This header is included by two test
/// files that split the types.
namespace nautilus::engine { namespace {

// ---- the values -----------------------------------------------------------------------------------------------------

template <typename T>
struct Raw {
	using type = T;
};
template <typename T>
struct Raw<val<T>> {
	using type = std::remove_cvref_t<T>;
};
template <typename T>
using raw_t = typename Raw<std::remove_cvref_t<T>>::type;

// Signed addition, subtraction and multiplication wrap in traced code, and are undefined in C++ where they overflow.
#define WRAPPING(NAME, OP)                                                                                             \
	template <typename A, typename B>                                                                                  \
	auto NAME(A&& a, B&& b) {                                                                                          \
		using C = decltype(std::declval<raw_t<A>>() OP std::declval<raw_t<B>>());                                      \
		if constexpr (std::is_arithmetic_v<std::remove_cvref_t<A>> && std::is_arithmetic_v<std::remove_cvref_t<B>> &&  \
		              std::is_integral_v<C>) {                                                                         \
			using U = std::make_unsigned_t<C>;                                                                         \
			return static_cast<C>(static_cast<U>(a) OP static_cast<U>(b));                                             \
		} else {                                                                                                       \
			return std::forward<A>(a) OP std::forward<B>(b);                                                           \
		}                                                                                                              \
	}
WRAPPING(add, +)
WRAPPING(sub, -)
WRAPPING(mul, *)

/// The negation wraps too: that of INT_MIN is INT_MIN.
template <typename A>
auto negate(A&& a) {
	if constexpr (std::is_arithmetic_v<std::remove_cvref_t<A>> && std::is_integral_v<std::remove_cvref_t<A>>) {
		return sub(0, a);
	} else {
		return -std::forward<A>(a);
	}
}

/// A static_val<int> in traced code, an int in native code.
template <typename Value>
using StaticInt = std::conditional_t<std::is_arithmetic_v<Value>, int, static_val<int>>;

constexpr size_t maxResults = 128;

// Integers and floating-point values go to arrays of their own, so that every value of both is stored exactly.
struct Results {
	std::array<int64_t, maxResults> integers {};
	std::array<double, maxResults> floats {};
};

template <typename Integers, typename Floats>
struct Sink {
	Integers integers;
	Floats floats;
	int next = 0;

	template <typename T>
	void operator()(const T& value) {
		using Target = std::conditional_t<std::is_floating_point_v<raw_t<T>>, double, int64_t>;
		if constexpr (std::is_arithmetic_v<T>) {
			store(static_cast<Target>(value));
		} else {
			store(static_cast<val<Target>>(value));
		}
	}

private:
	template <typename T>
	void store(const T& value) {
		if constexpr (std::is_floating_point_v<raw_t<T>>) {
			floats[next++] = value;
		} else {
			integers[next++] = value;
		}
	}
};

template <typename T>
std::vector<T> edgeValues() {
	using Limits = std::numeric_limits<T>;
	if constexpr (std::is_floating_point_v<T>) {
		return {T(0),
		        T(-0.0),
		        T(1.5),
		        T(-3),
		        Limits::max(),
		        Limits::denorm_min(),
		        Limits::infinity(),
		        -Limits::infinity(),
		        Limits::quiet_NaN()};
	} else {
		return {T(0), T(1), T(3), static_cast<T>(-1), T(100), static_cast<T>(-100), Limits::min(), Limits::max()};
	}
}

/// Zeros have to have the same sign. The bits of a NaN are not specified.
bool sameFloat(double got, double expected) {
	return std::isnan(expected) ? std::isnan(got) : got == expected && std::signbit(got) == std::signbit(expected);
}

void requireSame(const Results& got, const Results& expected) {
	REQUIRE(got.integers == expected.integers);
	size_t differing = 0;
	while (differing < maxResults && sameFloat(got.floats[differing], expected.floats[differing])) {
		differing++;
	}
	if (differing != maxResults) {
		FAIL("result " << differing << ": " << got.floats[differing] << ", expected " << expected.floats[differing]);
	}
}

// ---- the operators --------------------------------------------------------------------------------------------------

// The operand forms. `ref` is a const reference to an element, `three` a static_val<int>.
#define EACH_FORM(X)                                                                                                   \
	X(p[0], y)                                                                                                         \
	X(x, p[1])                                                                                                         \
	X(p[0], p[1])                                                                                                      \
	X(c[0], p[1])                                                                                                      \
	X(p[0], c[1])                                                                                                      \
	X(ref, y)                                                                                                          \
	X(x, constRef)                                                                                                     \
	X(ref, constRef)                                                                                                   \
	X(p[0], T(5))                                                                                                      \
	X(T(5), p[1])                                                                                                      \
	X(p[0], 7)                                                                                                         \
	X(7, p[1])                                                                                                         \
	X(p[0], three)                                                                                                     \
	X(three, p[1])                                                                                                     \
	X(*p, *(p + 1))

#define OPERANDS                                                                                                       \
	using T = raw_t<Value>;                                                                                            \
	const StaticInt<Value> three = 3;                                                                                  \
	const auto& ref = p[0];                                                                                            \
	const auto& constRef = c[1];                                                                                       \
	Sink<Integers, Floats> sink {integers, floats};

template <typename Pointer, typename ConstPointer, typename Value, typename Integers, typename Floats>
void arithmeticBody(Pointer p, ConstPointer c, Value x, Value y, Integers integers, Floats floats) {
	OPERANDS
#define ARITHMETIC(L, R)                                                                                               \
	sink(add(L, R));                                                                                                   \
	sink(sub(L, R));                                                                                                   \
	sink(mul(L, R));
	EACH_FORM(ARITHMETIC)
	sink(negate(p[0]));
	sink(+p[0]);
	sink(negate(ref));
	sink(+constRef);
	sink(!p[0]);
	sink(!constRef);
	if constexpr (std::is_integral_v<T>) {
		sink(~p[0]);
		sink(~constRef);
	}
}

template <typename Pointer, typename ConstPointer, typename Value, typename Integers, typename Floats>
void comparisonBody(Pointer p, ConstPointer c, Value x, Value y, Integers integers, Floats floats) {
	OPERANDS
#define COMPARISONS(L, R)                                                                                              \
	sink(L == R);                                                                                                      \
	sink(L != R);                                                                                                      \
	sink(L < R);                                                                                                       \
	sink(L <= R);                                                                                                      \
	sink(L > R);                                                                                                       \
	sink(L >= R);
	COMPARISONS(p[0], y)
	COMPARISONS(x, p[1])
	COMPARISONS(p[0], c[1])
	COMPARISONS(ref, y)
	COMPARISONS(x, constRef)
	COMPARISONS(ref, constRef)
	COMPARISONS(p[0], T(5))
	COMPARISONS(T(5), p[1])
	COMPARISONS(p[0], 7)
	COMPARISONS(7, p[1])
	COMPARISONS(three, p[1])
	COMPARISONS(p[0], ref)
}

template <typename Pointer, typename ConstPointer, typename Value, typename Integers, typename Floats>
void bitwiseBody(Pointer p, ConstPointer c, Value x, Value y, Integers integers, Floats floats) {
	OPERANDS
#define BITWISE(L, R)                                                                                                  \
	sink(L& R);                                                                                                        \
	sink(L | R);                                                                                                       \
	sink(L ^ R);
	EACH_FORM(BITWISE)
}

template <typename Pointer, typename ConstPointer, typename Value, typename Integers, typename Floats>
void divisionBody(Pointer p, ConstPointer c, Value x, Value y, Integers integers, Floats floats) {
	OPERANDS
#define DIVISION(L, R) sink(L / R);
	EACH_FORM(DIVISION)
	if constexpr (std::is_integral_v<T>) {
#define REMAINDER(L, R) sink(L % R);
		EACH_FORM(REMAINDER)
	}
}

/// @p p[1] and @p c[1] are amounts below the width of @p T, @p n another one.
template <typename Pointer, typename ConstPointer, typename Value, typename Amount, typename Integers, typename Floats>
void shiftBody(Pointer p, ConstPointer c, Value x, Value y, Amount n, Integers integers, Floats floats) {
	OPERANDS
#define SHIFTS(L, R)                                                                                                   \
	sink(L << R);                                                                                                      \
	sink(L >> R);
	EACH_FORM(SHIFTS)
	SHIFTS(p[0], n)
	SHIFTS(n, p[1])
	SHIFTS(int64_t {1}, p[1])
	SHIFTS(true, p[1])
}

template <typename T>
bool divisionIsDefined(T a, T b) {
	using C = decltype(a / b);
	if constexpr (std::is_integral_v<T>) {
		return b != 0 && !(std::is_signed_v<C> && b == static_cast<T>(-1) && a == std::numeric_limits<C>::min());
	} else {
		return true;
	}
}

template <typename T>
void checkReads() {
	testing::forEachBackend([](NautilusEngine& engine) {
		const auto check = [&]<auto Traced, auto Native>(const auto& isDefined) {
			auto f = engine.registerFunction(Traced);
			for (T a : edgeValues<T>()) {
				for (T b : edgeValues<T>()) {
					if (!isDefined(a, b)) {
						continue;
					}
					std::array<T, 2> data {a, b};
					Results got, expected;
					f(data.data(), data.data(), a, b, got.integers.data(), got.floats.data());
					Native(data.data(), data.data(), a, b, expected.integers.data(), expected.floats.data());
					CAPTURE(+a, +b);
					requireSame(got, expected);
				}
			}
		};
		using Pointer = val<T*>;
		using ConstPointer = val<const T*>;
		using Integers = val<int64_t*>;
		using Floats = val<double*>;
#define CHECK_BODY(BODY, DEFINED)                                                                                      \
	check.template operator()<&BODY<Pointer, ConstPointer, val<T>, Integers, Floats>,                                  \
	                          &BODY<T*, const T*, T, int64_t*, double*>>(DEFINED);
		const auto always = [](T, T) {
			return true;
		};
		CHECK_BODY(arithmeticBody, always)
		CHECK_BODY(comparisonBody, always)
		CHECK_BODY(divisionBody, divisionIsDefined<T>)
		if constexpr (std::is_integral_v<T>) {
			CHECK_BODY(bitwiseBody, always)
			auto f =
			    engine.registerFunction(&shiftBody<Pointer, ConstPointer, val<T>, val<uint64_t>, Integers, Floats>);
			for (T a : edgeValues<T>()) {
				// up to 31, since the forms with an int literal on the left shift an int
				for (int amount : {0, 1, 7, static_cast<int>(std::min<size_t>(sizeof(T), 4) * 8) - 1}) {
					const T b = static_cast<T>(amount);
					std::array<T, 2> data {a, b};
					Results got, expected;
					const uint64_t n = 2;
					f(data.data(), data.data(), a, b, n, got.integers.data(), got.floats.data());
					shiftBody<T*, const T*, T, uint64_t, int64_t*, double*>(
					    data.data(), data.data(), a, b, n, expected.integers.data(), expected.floats.data());
					CAPTURE(+a, amount);
					requireSame(got, expected);
				}
			}
		}
	});
}

}} // namespace nautilus::engine
