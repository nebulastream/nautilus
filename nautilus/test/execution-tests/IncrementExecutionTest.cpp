// `++` and `--` of a val<T>, of both forms and every type: the value they give, the value they leave, the reference
// that the prefix forms return, wrap-around, and their use as a loop step. The kernels are instantiated with vals and
// with the plain C++ types, which gives the expected values.

#include "ExecutionTest.hpp"
#include "KernelResults.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <limits>
#include <type_traits>
#include <utility>
#include <vector>

namespace nautilus::engine {

namespace {

using nautilus::testing::RawSink;
using nautilus::testing::Sink;

// ---- types ----------------------------------------------------------------------------------------------------------

template <typename V>
concept incrementable =
    requires(V v) { ++v; } || requires(V v) { v++; } || requires(V v) { --v; } || requires(V v) { v--; };

template <typename... Ts>
constexpr bool incrementTypes() {
	return ((std::is_same_v<decltype(++std::declval<val<Ts>&>()), val<Ts>&> &&
	         std::is_same_v<decltype(--std::declval<val<Ts>&>()), val<Ts>&> &&
	         std::is_same_v<decltype(std::declval<val<Ts>&>()++), val<Ts>> &&
	         std::is_same_v<decltype(std::declval<val<Ts>&>()--), val<Ts>> && !incrementable<const val<Ts>&>) &&
	        ...);
}
static_assert(incrementTypes<char, int8_t, uint8_t, int16_t, uint16_t, char16_t, int32_t, uint32_t, char32_t, wchar_t,
                             int64_t, uint64_t, long long, unsigned long long, float, double>());

// ---- values ---------------------------------------------------------------------------------------------------------

// Every step stays within 3 of x.
template <typename A, typename Out>
void incrementBody(A x, Out out) {
	const A original = x;
	// the postfix forms give the old value
	out(x++);
	out(x);
	out(x--);
	out(x);
	// the prefix forms give the new one
	out(++x);
	out(x);
	out(--x);
	out(x);
	out(--x);
	out(x++);
	out(x);
	// and return the operand itself
	++(++x);
	out(x);
	--(--x);
	out(x);
	A& same = ++x;
	--same;
	out(x);
	(--x) += A(3);
	out(x);
	(++x)--;
	out(x);
	x = original;
	// in an expression, where the result has the promoted type
	out(x++ == original);
	out(x-- > original);
	out((++x) / A(2));
	out((x--) * A(1));
	// the copy is a variable of its own
	A copy = x;
	++copy;
	out(copy);
	out(x);
	A postfix = x++;
	--x;
	postfix++;
	out(postfix);
	out(x);
	out(original);
}

template <typename A>
A postfixResult(A x) {
	return x++;
}
template <typename A>
A prefixResult(A x) {
	return ++x;
}
template <typename A>
A postfixDecrementResult(A x) {
	return x--;
}
template <typename A>
A prefixDecrementResult(A x) {
	return --x;
}

template <typename T>
std::vector<T> incrementValues() {
	using Limits = std::numeric_limits<T>;
	if constexpr (std::is_floating_point_v<T>) {
		// from the last ones, a step of one rounds back to the value
		return {T(0),
		        T(-0.0),
		        T(-1),
		        T(1),
		        T(0.1),
		        T(-2.75),
		        Limits::denorm_min(),
		        Limits::epsilon(),
		        Limits::infinity(),
		        -Limits::infinity(),
		        Limits::quiet_NaN(),
		        T(16777215),
		        T(16777216),
		        T(9007199254740992),
		        Limits::max(),
		        Limits::lowest()};
	} else if constexpr (std::is_signed_v<T> && sizeof(T) >= sizeof(int)) {
		return {
		    T(0), T(1), T(-1), T(41), T(-100), static_cast<T>(Limits::max() - 4), static_cast<T>(Limits::min() + 4)};
	} else {
		// the narrow types and the unsigned ones wrap in C++ too
		return {T(0),
		        T(1),
		        static_cast<T>(-1),
		        T(41),
		        Limits::max(),
		        static_cast<T>(Limits::max() - 1),
		        Limits::min(),
		        static_cast<T>(Limits::min() + 1)};
	}
}

template <typename T>
void checkIncrements(NautilusEngine& engine) {
	auto f = engine.registerFunction(+[](val<T> x, val<int64_t*> integers, val<double*> floats) {
		incrementBody<val<T>>(x, Sink {integers, floats});
	});
	auto postfix = engine.registerFunction(postfixResult<val<T>>);
	auto prefix = engine.registerFunction(prefixResult<val<T>>);
	auto postfixDecrement = engine.registerFunction(postfixDecrementResult<val<T>>);
	auto prefixDecrement = engine.registerFunction(prefixDecrementResult<val<T>>);
	for (const T x : incrementValues<T>()) {
		INFO(typeid(T).name() << " x = " << +x);
		CHECK_KERNEL(incrementBody<T>(x, out), f, x);
		if (x == x) {
			CHECK(postfix(x) == postfixResult<T>(x));
			CHECK(prefix(x) == prefixResult<T>(x));
			CHECK(postfixDecrement(x) == postfixDecrementResult<T>(x));
			CHECK(prefixDecrement(x) == prefixDecrementResult<T>(x));
		}
	}
}

// Undefined in C++, but documented to wrap (val_arith.hpp, wrappingAdd).
template <typename T>
void checkSignedWrap(NautilusEngine& engine) {
	auto increment = engine.registerFunction(prefixResult<val<T>>);
	auto decrement = engine.registerFunction(prefixDecrementResult<val<T>>);
	CHECK(increment(std::numeric_limits<T>::max()) == std::numeric_limits<T>::min());
	CHECK(decrement(std::numeric_limits<T>::min()) == std::numeric_limits<T>::max());
}

// ---- loops ----------------------------------------------------------------------------------------------------------

template <typename A, typename Out>
void loopBody(A from, A to, Out out) {
	A steps = A(0);
	for (A i = from; i != to; ++i) {
		steps++;
	}
	out(steps);
	A last = from;
	for (A i = to; i != from; i--) {
		last = i;
		--steps;
	}
	out(last);
	out(steps);
	// the step is in the condition, and in one arm of a branch
	A i = from;
	A odd = A(0);
	A other = A(0);
	while (i++ != to) {
		if (odd < other) {
			++odd;
		} else {
			other++;
		}
	}
	out(i);
	out(odd);
	out(other);
}

template <typename T>
void checkLoops(NautilusEngine& engine, std::vector<std::pair<T, T>> ranges) {
	auto f = engine.registerFunction(+[](val<T> from, val<T> to, val<int64_t*> integers, val<double*> floats) {
		loopBody<val<T>>(from, to, Sink {integers, floats});
	});
	for (const auto& [from, to] : ranges) {
		INFO(typeid(T).name() << " from " << +from << " to " << +to);
		const T first = from, last = to;
		CHECK_KERNEL(loopBody<T>(first, last, out), f, first, last);
	}
}

// As an index, as a pointer and as an element, all in one loop.
val<int32_t> copyAndCount(val<int32_t*> from, val<int32_t*> to, val<int32_t> n) {
	val<int32_t> i = 0;
	val<int32_t> j = n;
	while (i < n) {
		to[--j] = from[i++];
	}
	return i * 100 + j;
}

} // namespace

TEST_CASE("Increment and decrement: integers up to 16 bits", "[increment]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkIncrements<char>(engine);
		checkIncrements<int8_t>(engine);
		checkIncrements<uint8_t>(engine);
		checkIncrements<int16_t>(engine);
		checkIncrements<uint16_t>(engine);
		checkIncrements<char16_t>(engine);
	});
}

TEST_CASE("Increment and decrement: wider integers", "[increment]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkIncrements<int32_t>(engine);
		checkIncrements<uint32_t>(engine);
		checkIncrements<int64_t>(engine);
		checkIncrements<uint64_t>(engine);
		checkIncrements<unsigned long long>(engine);
		checkSignedWrap<int32_t>(engine);
		checkSignedWrap<int64_t>(engine);
	});
}

TEST_CASE("Increment and decrement: floating point", "[increment]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		checkIncrements<float>(engine);
		checkIncrements<double>(engine);
	});
}

TEST_CASE("Increment and decrement: loop steps", "[increment]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		// the first range of each unsigned type passes its maximum
		checkLoops<uint8_t>(engine, {{250, 5}, {0, 255}, {7, 7}});
		checkLoops<int8_t>(engine, {{120, -120}, {-128, 127}, {0, 0}});
		checkLoops<uint16_t>(engine, {{65530, 4}, {0, 1}});
		checkLoops<int32_t>(engine, {{-3, 4}, {0, 0}});
		checkLoops<uint32_t>(engine, {{4294967290U, 3}, {0, 9}});
		checkLoops<int64_t>(engine, {{(int64_t {1} << 32) - 2, (int64_t {1} << 32) + 3}});
		checkLoops<uint64_t>(engine, {{std::numeric_limits<uint64_t>::max() - 1, 2}});
		checkLoops<float>(engine, {{-2.5f, 3.5f}, {0.0f, 4.0f}});
		checkLoops<double>(engine, {{9007199254740984.0, 9007199254740990.0}, {-0.0, 0.0}});
	});
}

TEST_CASE("Increment and decrement: subscripts", "[increment]") {
	nautilus::testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(copyAndCount);
		std::array<int32_t, 5> from {1, 2, 3, 4, 5};
		std::array<int32_t, 5> to {};
		CHECK(f(from.data(), to.data(), 5) == 500);
		CHECK(to == std::array<int32_t, 5> {5, 4, 3, 2, 1});
		CHECK(f(from.data(), to.data(), 0) == 0);
	});
}

} // namespace nautilus::engine
