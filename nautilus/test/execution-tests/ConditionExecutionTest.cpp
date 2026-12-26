// A val of a number as a condition. `if (x)`, `while (x)` and `x ? a : b` branch on `x != 0`, as in C++; `!x`, `x && y`
// and `x || y` are data operations that give a val<bool> and record no branch (with ENABLE_SHORT_CIRCUIT_BOOL, `&&` and
// `||` are the operators of the language and branch). Every kernel is instantiated with vals and with the plain types,
// which gives the expected values.

#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/function.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <limits>
#include <list>
#include <memory>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

#ifdef ENABLE_TRACING
#include "nautilus/CompilableFunction.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/tracing/nir/NirTrace.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#endif

namespace nautilus::engine {

namespace {

// ---- types ----------------------------------------------------------------------------------------------------------

#ifdef ENABLE_SHORT_CIRCUIT_BOOL
using Logical = bool;
#else
using Logical = val<bool>;
#endif

template <typename A, typename B>
constexpr bool logicalTypes() {
	return std::is_same_v<decltype(std::declval<A>() && std::declval<B>()), Logical> &&
	       std::is_same_v<decltype(std::declval<A>() || std::declval<B>()), Logical> &&
	       std::is_same_v<decltype(std::declval<B>() && std::declval<A>()), Logical> &&
	       std::is_same_v<decltype(std::declval<B>() || std::declval<A>()), Logical>;
}
template <typename T>
constexpr bool conditionTypes() {
	using V = val<T>;
	return std::is_same_v<decltype(!std::declval<V>()), val<bool>> &&
	       std::is_same_v<decltype(!std::declval<const V&>()), val<bool>> &&
	       // explicit only
	       std::is_constructible_v<bool, V> && !std::is_convertible_v<V, bool> && !std::is_convertible_v<V, T> &&
	       std::is_convertible_v<V, val<bool>> && logicalTypes<V, V>() && logicalTypes<const V&, V&>() &&
	       logicalTypes<V, val<bool>>() && logicalTypes<const V&, const val<bool>&>() && logicalTypes<V, bool>() &&
	       logicalTypes<V, int>() && logicalTypes<V, double>() && logicalTypes<V, val<int8_t>>() &&
	       logicalTypes<V, val<double>>() && logicalTypes<V, static_val<int>>() &&
	       logicalTypes<V, static_val<bool>>() && logicalTypes<V, val<bool&>>() && logicalTypes<V, int*>() &&
	       logicalTypes<V, std::unique_ptr<int>&>();
}
static_assert(conditionTypes<char>() && conditionTypes<int8_t>() && conditionTypes<uint8_t>());
static_assert(conditionTypes<int16_t>() && conditionTypes<uint16_t>());
static_assert(conditionTypes<int32_t>() && conditionTypes<uint32_t>());
static_assert(conditionTypes<int64_t>() && conditionTypes<uint64_t>());
static_assert(conditionTypes<float>() && conditionTypes<double>());
// a pointer has no conversion to bool on purpose (val_ptr.hpp)
static_assert(!std::is_constructible_v<bool, val<int*>>);

// ---- values ---------------------------------------------------------------------------------------------------------

// One bit per condition.
template <typename Int, typename A, typename B>
Int conditions(A x, const B y) {
	Int r = 0;
	if (x) {
		r += 1;
	}
	if (!y) {
		r += 2;
	}
	r += x ? Int(4) : Int(8);
	if (y) {
		r += 16;
	} else {
		r += 32;
	}
	if (x && y) {
		r += 64;
	}
	if (x || y) {
		r += 128;
	}
	if (!x || !y) {
		r += 256;
	}
	if (x + y) {
		r += 512;
	}
	return r;
}

// The same operators as values, not as conditions.
template <typename Bool, typename Int, typename A, typename B>
Int logicalValues(A x, const B y, Bool b) {
	const auto bit = [](const Bool& condition, int32_t value) {
		if constexpr (std::is_same_v<Bool, bool>) {
			return condition ? value : 0;
		} else {
			return select(condition, val<int32_t>(value), val<int32_t>(0));
		}
	};
	const Bool converted = Bool(x);
	const Bool assigned = static_cast<Bool>(y);
	return bit(!x, 1) + bit(x && y, 2) + bit(x || y, 4) + bit(x && b, 8) + bit(b || y, 16) + bit(x && true, 32) +
	       bit(false || y, 64) + bit(y || false, 128) + bit(converted, 256) + bit(assigned, 512) + bit(!!x, 1024) +
	       bit(x && 3, 2048);
}

template <typename T>
std::vector<T> conditionValues() {
	if constexpr (std::is_floating_point_v<T>) {
		return {T(0),
		        T(-0.0),
		        T(1),
		        T(-0.5),
		        std::numeric_limits<T>::denorm_min(),
		        -std::numeric_limits<T>::denorm_min(),
		        std::numeric_limits<T>::infinity(),
		        -std::numeric_limits<T>::infinity(),
		        std::numeric_limits<T>::quiet_NaN()};
	} else {
		// the last ones have a zero low half
		return {T(0),
		        T(1),
		        T(-1),
		        std::numeric_limits<T>::min(),
		        std::numeric_limits<T>::max(),
		        static_cast<T>(T(1) << (sizeof(T) * 4)),
		        static_cast<T>(T(1) << (sizeof(T) * 8 - 2))};
	}
}

template <typename T>
void checkConditions(NautilusEngine& engine) {
	auto branches = engine.registerFunction(conditions<val<int32_t>, val<T>, val<T>>);
	auto values = engine.registerFunction(logicalValues<val<bool>, val<int32_t>, val<T>, val<T>>);
	for (const T x : conditionValues<T>()) {
		for (const T y : conditionValues<T>()) {
			// `x + y` must not overflow
			if (std::is_signed_v<T> && std::is_integral_v<T> && sizeof(T) >= sizeof(int) && x != 0 && y != 0) {
				continue;
			}
			INFO("x = " << +x << ", y = " << +y);
			CHECK(branches(x, y) == (conditions<int32_t, T, T>(x, y)));
			CHECK(values(x, y, true) == (logicalValues<bool, int32_t, T, T>(x, y, true)));
			CHECK(values(x, y, false) == (logicalValues<bool, int32_t, T, T>(x, y, false)));
		}
	}
}

// ---- loops ----------------------------------------------------------------------------------------------------------

template <typename Int, typename A>
Int loops(A n) {
	Int count = 0;
	A i = n;
	while (i) {
		i -= 1;
		count += 1;
	}
	i = n;
	while (i--) {
		count += 10;
	}
	for (A j = n; j; --j) {
		if (j % 2) {
			continue;
		}
		count += 100;
	}
	i = n;
	do {
		i /= 2;
		count += 1000;
	} while (i);
	return count;
}

template <typename T>
void checkLoops(NautilusEngine& engine) {
	auto f = engine.registerFunction(loops<val<int64_t>, val<T>>);
	for (const T n : {T(0), T(1), T(2), T(5), T(127)}) {
		CHECK(f(n) == (loops<int64_t, T>(n)));
	}
}

val<double> halve(val<double> x) {
	val<double> steps = 0.0;
	while (x) { // ends when the smallest denormal is halved to 0
		x = x / 65536.0;
		steps += 1.0;
	}
	return steps;
}

// ---- evaluation of the right operand --------------------------------------------------------------------------------

int32_t evaluations = 0;
int32_t evaluated(int32_t value) noexcept {
	++evaluations;
	return value;
}

val<int32_t> andWithCall(val<int32_t> x, val<int32_t> y) {
	val<int32_t> r = 0;
	if (x && invoke(evaluated, y)) {
		r = 1;
	}
	return r;
}
val<int32_t> orWithCall(val<double> x, val<int32_t> y) {
	val<int32_t> r = 0;
	if (x || invoke(evaluated, y)) {
		r = 1;
	}
	return r;
}

} // namespace

TEST_CASE("A number as a condition: integers", "[condition]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkConditions<int8_t>(engine);
		checkConditions<uint8_t>(engine);
		checkConditions<uint16_t>(engine);
		checkConditions<int32_t>(engine);
		checkConditions<uint32_t>(engine);
		checkConditions<int64_t>(engine);
		checkConditions<uint64_t>(engine);
	});
}

TEST_CASE("A number as a condition: floating point", "[condition]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkConditions<float>(engine);
		checkConditions<double>(engine);
	});
}

TEST_CASE("A number as a loop condition", "[condition]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkLoops<int8_t>(engine);
		checkLoops<uint8_t>(engine);
		checkLoops<int32_t>(engine);
		checkLoops<uint64_t>(engine);
		auto f = engine.registerFunction(halve);
		CHECK(f(1.0) == 68.0); // 2^-1072 is a denormal, 2^-1088 rounds to 0
		CHECK(f(-1.0) == 68.0);
		CHECK(f(0.0) == 0.0);
		CHECK(f(-0.0) == 0.0);
	});
}

TEST_CASE("&& and || of numbers evaluate the right operand like those of val<bool>", "[condition]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		auto conjunction = engine.registerFunction(andWithCall);
		auto disjunction = engine.registerFunction(orWithCall);
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
		constexpr int32_t skipped = 0;
#else
		constexpr int32_t skipped = 1;
#endif
		for (const int32_t y : {0, 256}) {
			evaluations = 0;
			CHECK(conjunction(0, y) == 0);
			CHECK(evaluations == skipped);
			evaluations = 0;
			CHECK(conjunction(-1, y) == (y != 0));
			CHECK(evaluations == 1);
			evaluations = 0;
			CHECK(disjunction(0.25, y) == 1);
			CHECK(evaluations == skipped);
			evaluations = 0;
			CHECK(disjunction(-0.0, y) == (y != 0));
			CHECK(evaluations == 1);
		}
	});
}

#ifdef ENABLE_TRACING

namespace {

template <typename R, typename... Args>
std::string traceOf(R (*fn)(Args...)) {
	common::Arena arena;
	std::list<compiler::CompilableFunction> functions {{"kernel", details::createFunctionWrapper(fn)}};
	return nir::print(tracing::nirtrace::NirTracer::Trace(functions, Options {}, arena).module);
}

size_t branchesOf(const std::string& trace) {
	size_t count = 0;
	for (size_t at = trace.find("condbr"); at != std::string::npos; at = trace.find("condbr", at + 1)) {
		++count;
	}
	return count;
}

template <typename T>
val<T> branchOnValue(val<T> x) {
	if (x) {
		x = T {7};
	}
	return x;
}
template <typename T>
val<T> branchOnComparison(val<T> x) {
	if (x != T {0}) {
		x = T {7};
	}
	return x;
}

val<bool> dataOnly(val<int32_t> x, val<double> y) {
	val<bool> converted = x;
	val<bool> cast = static_cast<val<bool>>(y);
	val<bool> negated = !x;
	converted = y;
	return (converted == cast) | negated | !y;
}
#ifndef ENABLE_SHORT_CIRCUIT_BOOL
val<bool> logicalData(val<int32_t> x, val<double> y, val<bool> b) {
	return ((x && y) || (y || x)) && (x && b) && (b || y) && (x && true) && (false || y) && (x && 3) && (0.5 || x);
}
#endif

} // namespace

TEST_CASE("A number as a condition records the comparison with a zero of its type", "[condition][trace]") {
	CHECK(traceOf(branchOnValue<int8_t>) == traceOf(branchOnComparison<int8_t>));
	CHECK(traceOf(branchOnValue<uint64_t>) == traceOf(branchOnComparison<uint64_t>));
	CHECK(traceOf(branchOnValue<float>) == traceOf(branchOnComparison<float>));
	CHECK(traceOf(branchOnValue<double>) == traceOf(branchOnComparison<double>));
	CHECK(branchesOf(traceOf(branchOnValue<int32_t>)) == 1);
}

TEST_CASE("Conversions of numbers to val<bool> and their logical operators record no branch", "[condition][trace]") {
	CHECK(branchesOf(traceOf(dataOnly)) == 0);
#ifndef ENABLE_SHORT_CIRCUIT_BOOL
	const std::string trace = traceOf(logicalData);
	INFO(trace);
	CHECK(branchesOf(trace) == 0);
	CHECK(trace.find("var %") == std::string::npos); // no operand is copied
#endif
}

#endif

} // namespace nautilus::engine
