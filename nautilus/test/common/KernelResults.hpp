#pragma once

#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <bit>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <type_traits>
#include <typeinfo>
#include <vector>

/// Kernels that are instantiated twice: with vals, for the engine under test, and with the plain C++ types, for the
/// expected values. A kernel writes every value it computes to a Sink, so that one compiled function checks many
/// expressions.
///
/// ```cpp
/// template <typename A, typename Out>
/// void kernel(A x, Out out) {
///     out(x++);
///     out(x);
/// }
/// ```
namespace nautilus::testing {

template <typename T>
struct RawType {
	using type = T;
};
template <typename T>
struct RawType<val<T>> {
	using type = T;
};
/// T of a val<T>, or T itself
template <typename T>
using raw_t = typename RawType<std::remove_cvref_t<T>>::type;

template <typename To, typename T>
val<To> convertTo(const val<T>& value) {
	return static_cast<val<To>>(value);
}
template <typename To, typename T>
    requires(std::is_arithmetic_v<T>)
To convertTo(T value) {
	return static_cast<To>(value);
}

/// Integers and floating-point values go to arrays of their own, so that every value of both is stored exactly.
struct Results {
	static constexpr size_t capacity = 64;
	std::array<int64_t, capacity> integers {};
	std::array<double, capacity> floats {};
};

/// Integers is int64_t* or val<int64_t*>, and Floats double* or val<double*>.
template <typename Integers, typename Floats>
struct Sink {
	Integers integers;
	Floats floats;
	int next = 0;

	template <typename T>
	void operator()(const T& value) {
		if constexpr (std::is_floating_point_v<raw_t<T>>) {
			floats[next++] = convertTo<double>(value);
		} else {
			integers[next++] = convertTo<int64_t>(value);
		}
	}
};
using RawSink = Sink<int64_t*, double*>;
using ValSink = Sink<val<int64_t*>, val<double*>>;

/// The difference of the first result that differs, or an empty string. The sign of a zero counts, the payload of a NaN
/// does not.
inline std::string difference(const Results& got, const Results& expected) {
	for (size_t i = 0; i < Results::capacity; ++i) {
		const double g = got.floats[i], e = expected.floats[i];
		if (std::bit_cast<uint64_t>(g) != std::bit_cast<uint64_t>(e) && !(std::isnan(g) && std::isnan(e))) {
			return "result " + std::to_string(i) + ": " + Catch::Detail::stringify(g) +
			       " != " + Catch::Detail::stringify(e);
		}
		if (got.integers[i] != expected.integers[i]) {
			return "result " + std::to_string(i) + ": " + std::to_string(got.integers[i]) +
			       " != " + std::to_string(expected.integers[i]);
		}
	}
	return "";
}

} // namespace nautilus::testing

/// Runs the compiled function F(args..., int64_t*, double*) and the plain call EXPECTED, which writes to a RawSink
/// named `out`, and compares what they wrote.
#define CHECK_KERNEL(EXPECTED, F, ...)                                                                                 \
	do {                                                                                                               \
		nautilus::testing::Results got_, expected_;                                                                    \
		F(__VA_ARGS__, got_.integers.data(), got_.floats.data());                                                      \
		{                                                                                                              \
			nautilus::testing::RawSink out {expected_.integers.data(), expected_.floats.data()};                       \
			EXPECTED;                                                                                                  \
		}                                                                                                              \
		CHECK(nautilus::testing::difference(got_, expected_) == "");                                                   \
	} while (false)
