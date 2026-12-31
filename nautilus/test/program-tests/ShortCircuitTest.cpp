// `&&` and `||` of two vals with `tracing.shortCircuit`: the right operand is skipped as C++ skips it (val_bool.hpp).
// In compiled code the tracer records it under a branch on the left operand when it can fault, has an effect or is
// long, and as an operand of an `and` or `or` otherwise. A function that is interpreted evaluates the operand with a
// tracer that ignores its operations; what only that does is in execution-tests/ShortCircuitInterpretedTest.cpp.
// Without the option, which is the default, both operands are evaluated.

#include "ProgramTest.hpp"
#include "nautilus/function.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_ptr.hpp"
#include <cstdint>
#include <type_traits>

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {

// a build without the tracer evaluates both operands
#ifdef ENABLE_TRACING
constexpr bool INTERPRETER_SKIPS = true;
#else
constexpr bool INTERPRETER_SKIPS = false;
#endif
// the result is a value of the trace, whatever the operands are
static_assert(std::is_same_v<decltype(std::declval<val<bool>>() && std::declval<val<bool>>()), val<bool>>);
static_assert(std::is_same_v<decltype(std::declval<val<int32_t>>() || std::declval<val<bool>>()), val<bool>>);
static_assert(std::is_same_v<decltype(std::declval<val<bool>>() && std::declval<val<int8_t&>>()), val<bool>>);
static_assert(std::is_same_v<decltype(std::declval<val<double&>>() || std::declval<val<uint64_t>>()), val<bool>>);

/// With the option, and in the interpreter only where that skips the right operand (@p interpreted says that it may
/// run).
ProgramOptions shortCircuit(bool interpreted = INTERPRETER_SKIPS) {
	return {.interpreter = interpreted,
	        .tweak = [](Options& options) { options.setOption("tracing.shortCircuit", true); }};
}

enum class Color : int32_t { Red, Blue };

int64_t calls = 0;

bool countedPositive(int64_t value) {
	++calls;
	return value > 0;
}

// ---- guards ---------------------------------------------------------------------------------------------------------

val<int32_t> guardedDivision(val<int32_t> x) {
	val<int32_t> result = 0;
	if (x != 0 && 100 / x > 3) {
		result = 1;
	}
	return result;
}

val<int32_t> guardedLoad(val<int32_t*> p) {
	val<int32_t> result = 0;
	if (p != nullptr && *p > 3) {
		result = 1;
	}
	return result;
}

val<int32_t> guardedLoadOr(val<int32_t*> p) {
	val<int32_t> result = 0;
	if (p == nullptr || *p == 0) {
		result = 1;
	}
	return result;
}

val<bool> guardedCallAnd(val<int64_t> x) {
	val<bool> result = x > 10 && invoke(countedPositive, x - 20);
	return result;
}

val<bool> guardedCallOr(val<int64_t> x) {
	val<bool> result = x > 10 || invoke(countedPositive, x);
	return result;
}

// ---- operands -------------------------------------------------------------------------------------------------------

// Numbers and elements are conditions like a val<bool>: `n` is `n != 0`, and the load of an element is skipped with it.
val<int32_t> numberOperands(val<int32_t> n, val<int32_t*> values) {
	val<int32_t> result = 0;
	if (n && 100 / n > 3) {
		result += 1;
	}
	if (values != nullptr && values[0] && 100 / values[0]) {
		result += 2;
	}
	if (!n || values == nullptr || values[1]) {
		result += 4;
	}
	return result;
}

// Operators in operands: each skips what is to its right.
val<int32_t> nestedOperators(val<int32_t> x, val<int32_t*> p) {
	val<bool> condition = (x > 0 && x < 100) && (p != nullptr && (*p == x || 100 / x == 2));
	val<bool> other = x == 0 || (p != nullptr && 100 / x > *p) || x == 7;
	return select(condition, val<int32_t>(1), val<int32_t>(0)) + select(other, val<int32_t>(2), val<int32_t>(0));
}

// The result is a value like any other: assigned, copied, negated and selected on.
val<int32_t> resultIsAValue(val<int32_t> x, val<int32_t*> p) {
	val<bool> guarded = p != nullptr && *p == x;
	val<bool> copy = guarded;
	val<bool> negated = !guarded;
	guarded = guarded || x == 3;
	val<int32_t> result = select(copy, val<int32_t>(1), val<int32_t>(0));
	if (negated) {
		result += 2;
	}
	if (guarded) {
		result += 4;
	}
	return result;
}

// ---- control flow ---------------------------------------------------------------------------------------------------

// The operator is reached on two paths, which merge in front of its branch.
val<int32_t> afterMerge(val<int32_t> x, val<int32_t> y) {
	val<int32_t> result = 0;
	if (x > 5) {
		result = 1;
	} else {
		result = 2;
	}
	if (y != 0 && 100 / y > 3) {
		result += 10;
	}
	if (x > 50) {
		result += 100;
	}
	return result;
}

// As the condition of a loop and inside its body.
val<int32_t> inLoops(val<int32_t> n, val<int32_t*> values) {
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < n && values[i] != 0; i = i + 1) {
		if (values[i] > 2 || (i > 0 && values[i - 1] / values[i] == 1)) {
			sum += values[i];
		}
	}
	return sum;
}

// Unrolled: every iteration has an operator of its own.
val<int32_t> unrolled(val<int32_t> x, val<int32_t*> values) {
	val<int32_t> result = 0;
	for (static_val<int32_t> i = 0; i < 4; ++i) {
		if (x > i && values[i] > 0) {
			result += 1;
		}
	}
	return result;
}

val<bool> branchingOperand(val<int32_t> v) {
	if (v > 10) {
		return 100 / v > 3;
	}
	return v == 5;
}

// A right operand with a branch of its own: every path through it ends at the operator.
val<int32_t> branchInOperand(val<int32_t> x, val<int32_t> y) {
	val<int32_t> result = 0;
	if (x != 0 && branchingOperand(y)) {
		result = 1;
	}
	if (x == 7 || branchingOperand(x)) {
		result += 2;
	}
	return result;
}

// An assignment in the right operand happens only if the operand is evaluated.
val<int32_t> assignmentInOperand(val<int32_t> x, val<int32_t> y) {
	val<int32_t> seen = 0;
	val<bool> condition = x > 0 && (seen = y) > 3;
	return select(condition, seen + 100, seen);
}

// Assignments to variables of every kind.
val<int64_t> assignmentsInOperand(val<bool> first, val<int64_t*> p) {
	val<int64_t> number = 1;
	val<bool> truth = false;
	val<int64_t*> pointer = p;
	val<Color> color = Color::Red;
	const auto assign = [&]() -> val<bool> {
		number = 2;
		truth = true;
		pointer = p + 1;
		color = Color::Blue;
		*p = 7;
		return true;
	};
	val<bool> done = first && assign();
	return select(done, val<int64_t>(1000), val<int64_t>(0)) + number +
	       select(truth, val<int64_t>(10), val<int64_t>(0)) + *pointer * 100 +
	       select(color == Color::Blue, val<int64_t>(20), val<int64_t>(0));
}

// Short operands without effects are evaluated whatever the left one is, which nobody can tell.
val<int32_t> cheapOperands(val<int32_t> x, val<int32_t> y) {
	val<int32_t> result = 0;
	if (x > 1 && y < 5) {
		result += 1;
	}
	if (x == y || x + y > 10 || (x > 0 && y > 0 && x * y == 12)) {
		result += 2;
	}
	val<bool> both = x && y;
	return result + select(both, val<int32_t>(4), val<int32_t>(0));
}

} // namespace

PROGRAM_TEST_WITH("short-circuit-tests/guardedDivision", ({shortCircuit()}), guardedDivision) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(5) == 1);
	REQUIRE(f(25) == 1);
	REQUIRE(f(50) == 0);
	REQUIRE(f(-5) == 0);
}

PROGRAM_TEST_WITH("short-circuit-tests/guardedLoad", ({shortCircuit()}), guardedLoad) {
	int32_t small = 1;
	int32_t large = 42;
	REQUIRE(f(nullptr) == 0);
	REQUIRE(f(&small) == 0);
	REQUIRE(f(&large) == 1);
}

PROGRAM_TEST_WITH("short-circuit-tests/guardedLoadOr", ({shortCircuit()}), guardedLoadOr) {
	int32_t zero = 0;
	int32_t one = 1;
	REQUIRE(f(nullptr) == 1);
	REQUIRE(f(&zero) == 1);
	REQUIRE(f(&one) == 0);
}

PROGRAM_TEST_WITH("short-circuit-tests/guardedCallAnd", ({shortCircuit()}), guardedCallAnd) {
	calls = 0;
	REQUIRE(f(3) == false);
	REQUIRE(calls == 0);
	REQUIRE(f(15) == false);
	REQUIRE(calls == 1);
	REQUIRE(f(30) == true);
	REQUIRE(calls == 2);
}

PROGRAM_TEST_WITH("short-circuit-tests/guardedCallOr", ({shortCircuit()}), guardedCallOr) {
	calls = 0;
	REQUIRE(f(30) == true);
	REQUIRE(calls == 0);
	REQUIRE(f(3) == true);
	REQUIRE(calls == 1);
	REQUIRE(f(-3) == false);
	REQUIRE(calls == 2);
}

PROGRAM_TEST_WITH("short-circuit-tests/numberOperands", ({shortCircuit()}), numberOperands) {
	int32_t values[] = {5, 0};
	int32_t zeros[] = {0, 7};
	REQUIRE(f(0, nullptr) == 4);
	REQUIRE(f(5, nullptr) == 1 + 4);
	REQUIRE(f(50, values) == 2);
	REQUIRE(f(5, zeros) == 1 + 4);
	REQUIRE(f(0, values) == 2 + 4);
}

PROGRAM_TEST_WITH("short-circuit-tests/nestedOperators", ({shortCircuit()}), nestedOperators) {
	int32_t five = 5;
	REQUIRE(f(0, &five) == 2);
	REQUIRE(f(0, nullptr) == 2);
	REQUIRE(f(5, nullptr) == 0);
	REQUIRE(f(5, &five) == 1 + 2);
	REQUIRE(f(50, &five) == 1);
	REQUIRE(f(7, &five) == 2);
	REQUIRE(f(7, nullptr) == 2);
	REQUIRE(f(200, &five) == 0);
}

PROGRAM_TEST_WITH("short-circuit-tests/resultIsAValue", ({shortCircuit()}), resultIsAValue) {
	int32_t five = 5;
	REQUIRE(f(5, &five) == 1 + 4);
	REQUIRE(f(4, &five) == 2);
	REQUIRE(f(3, &five) == 2 + 4);
	REQUIRE(f(3, nullptr) == 2 + 4);
	REQUIRE(f(5, nullptr) == 2);
}

PROGRAM_TEST_WITH("short-circuit-tests/afterMerge", ({shortCircuit()}), afterMerge) {
	REQUIRE(f(0, 0) == 2);
	REQUIRE(f(9, 0) == 1);
	REQUIRE(f(0, 20) == 12);
	REQUIRE(f(9, 50) == 1);
	REQUIRE(f(60, 2) == 111);
}

PROGRAM_TEST_WITH("short-circuit-tests/inLoops", ({shortCircuit()}), inLoops) {
	// the loop ends at the element that is 0, which nothing may divide by
	int32_t values[] = {3, 3, 1, 9, 2, 2, 0, 7};
	REQUIRE(f(8, values) == 3 + 3 + 9 + 2);
	REQUIRE(f(3, values) == 6);
	REQUIRE(f(0, values) == 0);
}

PROGRAM_TEST_WITH("short-circuit-tests/unrolled", ({shortCircuit()}), unrolled) {
	int32_t values[] = {3, 0, 1, 9};
	REQUIRE(f(9, values) == 3);
	REQUIRE(f(2, values) == 1);
	REQUIRE(f(0, values) == 0);
}

PROGRAM_TEST_WITH("short-circuit-tests/branchInOperand", ({shortCircuit()}), branchInOperand) {
	REQUIRE(f(0, 5) == 0);
	REQUIRE(f(5, 5) == 3);
	REQUIRE(f(7, 0) == 2);
	REQUIRE(f(1, 20) == 1);
	REQUIRE(f(20, 30) == 2);
	REQUIRE(f(20, 50) == 2);
	REQUIRE(f(50, 20) == 1);
}

PROGRAM_TEST_WITH("short-circuit-tests/assignmentInOperand", ({shortCircuit()}), assignmentInOperand) {
	REQUIRE(f(0, 9) == 0);
	REQUIRE(f(1, 2) == 2);
	REQUIRE(f(1, 9) == 109);
}

PROGRAM_TEST_WITH("short-circuit-tests/assignmentsInOperand", ({shortCircuit()}), assignmentsInOperand) {
	int64_t values[] = {3, 5};
	REQUIRE(f(false, values) == 301);
	REQUIRE(values[0] == 3);
	REQUIRE(f(true, values) == 1000 + 2 + 10 + 500 + 20);
	REQUIRE(values[0] == 7);
}

PROGRAM_TEST_WITH("short-circuit-tests/cheapOperands", ({shortCircuit(true)}), cheapOperands) {
	REQUIRE(f(2, 4) == 1 + 4);
	REQUIRE(f(3, 4) == 1 + 2 + 4);
	REQUIRE(f(0, 0) == 2);
	REQUIRE(f(1, 7) == 4);
	f.matchesInterpreter(someIntPairs);
}

} // namespace nautilus::engine
