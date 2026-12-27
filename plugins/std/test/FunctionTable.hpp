#pragma once

// A wrapper of this plugin computes what the C++ function of the same name computes. So a test of many of them is a
// table with a row for each: an expression on vals, and the same expression on plain values.
//
// All rows of a table are traced in one function that stores a result for each row, which is much faster than a
// function for each: every function costs a run of the system compiler (`cpp` backend) and one of LLVM.

#include "ProgramTest.hpp"
#include "nautilus/static.hpp"
#include <cmath>
#include <limits>
#include <memory>
#include <string>
#include <tuple>
#include <vector>

namespace nautilus::testing {

/// What a row requires of its result.
enum class Accuracy {
	/// The value of C++, with the sign of a zero. A NaN is any NaN: C++ does not say which one an operation returns.
	Exact,
	/// The value up to a few units in the last place. For the functions of <cmath> that C++ does not require to be
	/// correctly rounded: a compiler that knows an argument computes the result itself, more precisely than the
	/// library.
	Approximate
};

template <typename R, typename... Args>
struct Row {
	const char* name;
	val<R> (*traced)(val<Args>...);
	R (*expected)(Args...);
	Accuracy accuracy = Accuracy::Exact;
};

template <typename T>
bool isResult(T actual, T expected, Accuracy accuracy) {
	if constexpr (std::is_floating_point_v<T>) {
		if (std::isnan(expected)) {
			return std::isnan(actual);
		}
		if (std::signbit(actual) != std::signbit(expected)) {
			return false;
		}
		if (accuracy == Accuracy::Approximate && std::isfinite(expected)) {
			// 16 ulps: more than the largest error that glibc documents for a function of the tables
			return std::abs(actual - expected) <= std::max(std::abs(expected) * 16 * std::numeric_limits<T>::epsilon(),
			                                               16 * std::numeric_limits<T>::denorm_min());
		}
	}
	return actual == expected;
}

/// Checks every row for every input on @p stage.
template <typename R, typename... Args>
void checkRows(Stage& stage, const std::vector<Row<R, Args...>>& rows, const std::vector<std::tuple<Args...>>& inputs) {
	const auto f = stage.registerFunction(std::function([&rows](val<R*> results, val<Args>... args) {
		for (static_val<size_t> i = 0; i < rows.size(); ++i) {
			results[i] = rows[i].traced(args...);
		}
	}));
	const auto results = std::make_unique<R[]>(rows.size());
	for (const auto& input : inputs) {
		std::apply([&](Args... args) { f(results.get(), args...); }, input);
		std::string arguments;
		std::apply([&](Args... args) { ((arguments += Catch::Detail::stringify(args) + " "), ...); }, input);
		for (size_t i = 0; i < rows.size(); ++i) {
			INFO(rows[i].name << " for " << arguments);
			const R expected = std::apply(rows[i].expected, input);
			CAPTURE(results[i], expected);
			CHECK(isResult(results[i], expected, rows[i].accuracy));
		}
	}
}

/// Every pair of two values of @p values.
template <typename T>
std::vector<std::tuple<T, T>> pairsOf(const std::vector<T>& values) {
	std::vector<std::tuple<T, T>> pairs;
	for (const T left : values) {
		for (const T right : values) {
			pairs.emplace_back(left, right);
		}
	}
	return pairs;
}

} // namespace nautilus::testing

// A row for the function `name` of Nautilus and that of C++. The result is converted to R, the type of the results of
// the table, which the function that contains the table declares.
#define MATH_ROW(name, ...)                                                                                            \
	{#name, [](auto... x) { return static_cast<val<R>>(nautilus::name(x...)); },                                       \
	 [](auto... x) {                                                                                                   \
		 return static_cast<R>(std::name(x...));                                                                       \
	 } __VA_OPT__(, ) __VA_ARGS__}
#define APPROXIMATE_ROW(name) MATH_ROW(name, Accuracy::Approximate)
// A row for the C name of the function for floats, such as sinf. Not every standard library has these in namespace std.
#define FLOAT_ROW(name, ...)                                                                                           \
	{#name "f", [](auto... x) { return static_cast<val<R>>(nautilus::name##f(x...)); },                                \
	 [](auto... x) {                                                                                                   \
		 return static_cast<R>(std::name(x...));                                                                       \
	 } __VA_OPT__(, ) __VA_ARGS__}
#define APPROXIMATE_FLOAT_ROW(name) FLOAT_ROW(name, Accuracy::Approximate)
