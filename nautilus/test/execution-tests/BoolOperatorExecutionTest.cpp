#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/select.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <type_traits>
#include <utility>

// Every operator of val<bool>, with val, const and literal operands. Most kernels are templates on the operand types:
// called with plain values they are the reference, called with vals they are what is tested. The tests hold with and
// without ENABLE_SHORT_CIRCUIT_BOOL, whose `&&` and `||` are branches and have a plain bool as result.

// The reference applies operators to plain bools on purpose.
#if defined(__clang__)
#pragma clang diagnostic ignored "-Wbool-operation"
#pragma clang diagnostic ignored "-Wsign-compare"
#pragma clang diagnostic ignored "-Wtautological-compare"
#pragma clang diagnostic ignored "-Wtautological-constant-compare"
#pragma clang diagnostic ignored "-Wconstant-logical-operand"
#pragma clang diagnostic ignored "-Wlogical-op-parentheses"
#elif defined(__GNUC__)
#pragma GCC diagnostic ignored "-Wbool-operation"
#pragma GCC diagnostic ignored "-Wbool-compare"
#pragma GCC diagnostic ignored "-Wsign-compare"
#pragma GCC diagnostic ignored "-Wparentheses"
#pragma GCC diagnostic ignored "-Wint-in-bool-context"
#endif

namespace nautilus::engine {

namespace {

// ---- result types: a val of what C++ gives --------------------------------------------------------------------------

#define SAME_TYPE(OP, A, B)                                                                                            \
	static_assert(std::is_same_v<decltype(std::declval<val<A>&>() OP std::declval<val<B>&>()),                         \
	                             val<decltype(std::declval<A>() OP std::declval<B>())>>);                              \
	static_assert(std::is_same_v<decltype(std::declval<const val<A>&>() OP std::declval<B>()),                         \
	                             val<decltype(std::declval<A>() OP std::declval<B>())>>);                              \
	static_assert(std::is_same_v<decltype(std::declval<A>() OP std::declval<const val<B>&>()),                         \
	                             val<decltype(std::declval<A>() OP std::declval<B>())>>)
#define SAME_TYPES(OP)                                                                                                 \
	SAME_TYPE(OP, bool, bool);                                                                                         \
	SAME_TYPE(OP, bool, int);                                                                                          \
	SAME_TYPE(OP, int8_t, bool);                                                                                       \
	SAME_TYPE(OP, bool, uint64_t);                                                                                     \
	SAME_TYPE(OP, double, bool)

SAME_TYPES(+);
SAME_TYPES(-);
SAME_TYPES(*);
SAME_TYPES(/);
SAME_TYPES(==);
SAME_TYPES(!=);
SAME_TYPES(<);
SAME_TYPES(<=);
SAME_TYPES(>);
SAME_TYPES(>=);
SAME_TYPE(%, bool, int);
SAME_TYPE(<<, bool, int);
SAME_TYPE(>>, bool, int);
SAME_TYPE(&, bool, int);
SAME_TYPE(|, int64_t, bool);
SAME_TYPE(^, bool, uint32_t);
#ifndef ENABLE_SHORT_CIRCUIT_BOOL
SAME_TYPE(&&, bool, bool);
SAME_TYPE(||, bool, bool);
#endif
#undef SAME_TYPES
#undef SAME_TYPE

// Deviation from C++, where the operands are promoted: `&`, `|` and `^` of two bools stay a bool.
static_assert(std::is_same_v<decltype(std::declval<val<bool>>() & std::declval<val<bool>>()), val<bool>>);
static_assert(std::is_same_v<decltype(std::declval<val<bool>>() | true), val<bool>>);
static_assert(std::is_same_v<decltype(false ^ std::declval<val<bool>>()), val<bool>>);

static_assert(std::is_same_v<decltype(!std::declval<const val<bool>&>()), val<bool>>);
static_assert(std::is_same_v<decltype(~std::declval<const val<bool>&>()), val<int>>);
static_assert(std::is_same_v<decltype(+std::declval<const val<bool>&>()), val<int>>);
static_assert(std::is_same_v<decltype(-std::declval<const val<bool>&>()), val<int>>);

// compound assignments return their target
static_assert(std::is_same_v<decltype(std::declval<val<bool>&>() &= true), val<bool>&>);
static_assert(std::is_same_v<decltype(std::declval<val<bool>&>() |= 2), val<bool>&>);
static_assert(std::is_same_v<decltype(std::declval<val<bool>&>() ^= std::declval<val<bool>>()), val<bool>&>);
static_assert(std::is_same_v<decltype(std::declval<val<bool>&>() = std::declval<val<bool>>()), val<bool>&>);

// ---- kernels --------------------------------------------------------------------------------------------------------

constexpr size_t SLOTS = 64;

/// Applies EXPR to raw bools or vals and stores the result in the next slot.
#define STORE(EXPR) out[slot++] = (EXPR)

/// Stores the result of an expression with `&&` or `||`. With ENABLE_SHORT_CIRCUIT_BOOL it is a plain bool that the
/// tracer does not see: it has to be used as a condition, because the paths of a bool that is stored are merged.
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
#define STORE_LOGICAL(EXPR)                                                                                            \
	if (EXPR) {                                                                                                        \
		out[slot] = true;                                                                                              \
	} else {                                                                                                           \
		out[slot] = false;                                                                                             \
	}                                                                                                                  \
	++slot
#else
#define STORE_LOGICAL(EXPR) STORE(EXPR)
#endif

template <typename Bool, typename Out>
void comparisonKernel(Bool a, Bool b, Out out) {
	const Bool ca = a;
	const Bool cb = b;
	int slot = 0;
	STORE(a == b);
	STORE(a != b);
	STORE(ca == cb);
	STORE(ca != cb);
	STORE(ca == b);
	STORE(a != cb);
	STORE(a == true);
	STORE(a == false);
	STORE(ca == true);
	STORE(ca == false);
	STORE(true == b);
	STORE(false == b);
	STORE(true == cb);
	STORE(false == cb);
	STORE(a != true);
	STORE(a != false);
	STORE(ca != true);
	STORE(ca != false);
	STORE(true != b);
	STORE(false != b);
	STORE(true != cb);
	STORE(false != cb);
	STORE(a < b);
	STORE(a <= b);
	STORE(a > b);
	STORE(a >= b);
	STORE(ca < true);
	STORE(ca >= true);
	STORE(false < cb);
	STORE(true <= cb);
	STORE(a == a);
	STORE(a != a);
	STORE(a); // the operands did not change
	STORE(cb);
}

template <typename Bool, typename Out>
void logicKernel(Bool a, Bool b, Out out) {
	const Bool ca = a;
	const Bool cb = b;
	int slot = 0;
	STORE(!a);
	STORE(!cb);
	STORE(!!ca);
	STORE(a & b);
	STORE(a | b);
	STORE(a ^ b);
	STORE(ca & cb);
	STORE(ca | cb);
	STORE(ca ^ cb);
	STORE(a & true);
	STORE(a & false);
	STORE(a | true);
	STORE(a | false);
	STORE(a ^ true);
	STORE(a ^ false);
	STORE(true & cb);
	STORE(false & cb);
	STORE(true | cb);
	STORE(false | cb);
	STORE(true ^ cb);
	STORE(false ^ cb);
	STORE(a ^ a);
	STORE(a & a);
	STORE((!(a & b)) == (!a | !b));
	STORE(a);
	STORE(b);
}

template <typename Bool, typename Out>
void logicalKernel(Bool a, Bool b, Out out) {
	const Bool ca = a;
	const Bool cb = b;
	int slot = 0;
	STORE_LOGICAL(a && b);
	STORE_LOGICAL(a || b);
	STORE_LOGICAL(ca && cb);
	STORE_LOGICAL(ca || cb);
	STORE_LOGICAL(a && true);
	STORE_LOGICAL(a && false);
	STORE_LOGICAL(a || true);
	STORE_LOGICAL(a || false);
	STORE_LOGICAL(true && b);
	STORE_LOGICAL(false && b);
	STORE_LOGICAL(true || b);
	STORE_LOGICAL(false || b);
	STORE_LOGICAL(true && cb);
	STORE_LOGICAL(ca || false);
	STORE_LOGICAL(a && a);
	STORE_LOGICAL(a || a);
	STORE_LOGICAL(!a && b);
	STORE_LOGICAL(a || !b);
	STORE_LOGICAL(!(a && b));
	STORE_LOGICAL(!(ca || cb));
	STORE_LOGICAL((a || b) && !(a && b));
	STORE(a);
	STORE(b);
}

/// `&&` and `||` as conditions, with one of the operands of a condition changed in between.
template <typename Bool, typename Int>
Int logicalConditions(Bool a, Bool b) {
	const Bool cb = b;
	Int result = 0;
	if (a && b) {
		result += 1;
	}
	if (a || cb) {
		result += 2;
	}
	if (!a && b) {
		result += 4;
	} else if (a || !b) {
		result += 8;
	}
	a = !a;
	if ((a && b) || (!a && !b)) {
		result += 16;
	}
	if (a && true && b) {
		result += 32;
	}
	if (false || a || b) {
		result += 64;
	}
	return result;
}

/// Bools next to integers: the bool is promoted to 0 or 1, in either position.
template <typename Bool, typename Int, typename Unsigned, typename Out>
void promotionKernel(Bool a, Bool b, Int i, Unsigned u, Out out) {
	const Bool ca = a;
	int slot = 0;
	STORE(+a);
	STORE(-a);
	STORE(-ca);
	STORE(~a);
	STORE(a + b);
	STORE(a - b);
	STORE(a * b);
	STORE(ca / true);
	STORE(ca % true);
	STORE(a << b);
	STORE(a >> b);
	STORE(a + i);
	STORE(i - ca);
	STORE(a * i);
	STORE(a / i);
	STORE(a % i);
	STORE(a + 41);
	STORE(41 - ca);
	STORE(a << 5);
	STORE(3 << ca);
	STORE(64 >> a);
	STORE(a & i);
	STORE(i | ca);
	STORE(a ^ i);
	STORE(ca & 2);
	STORE(a | 2);
	STORE(3 ^ a);
	STORE(a == i);
	STORE(i != ca);
	STORE(a < i);
	STORE(i >= a);
	STORE(a == 1);
	STORE(a == 2); // not a comparison with true
	STORE(2 != ca);
	STORE(ca < 2);
	STORE(-1 < a);
	STORE(a > -1);
	STORE(u + a);
	STORE(ca - u); // wraps
	STORE(a > u);
	STORE(a);
	STORE(i);
}

template <typename Bool, typename Double, typename Out>
void floatKernel(Bool a, Double d, Out out) {
	const Bool ca = a;
	int slot = 0;
	STORE(a + d);
	STORE(d - ca);
	STORE(a * d);
	STORE(ca / 2.0);
	STORE(a + 0.5);
	STORE(0.5f - ca);
	STORE(a == d);
	STORE(d < ca);
	STORE(a != 1.0);
	STORE(0.5 < ca);
}

template <typename Bool, typename Int, typename Out>
void assignmentKernel(Bool a, Bool b, Int i, Out out) {
	const Bool cb = b;
	int slot = 0;
	const auto apply = [&](auto&& operation) {
		Bool x = a;
		operation(x);
		STORE(x);
	};
	apply([&](Bool& x) { x = b; });
	apply([&](Bool& x) { x = cb; });
	apply([&](Bool& x) { x = true; });
	apply([&](Bool& x) { x = false; });
	apply([&](Bool& x) { x = !x; });
	apply([&](Bool& x) { x &= b; });
	apply([&](Bool& x) { x |= b; });
	apply([&](Bool& x) { x ^= cb; });
	apply([&](Bool& x) { x &= true; });
	apply([&](Bool& x) { x &= false; });
	apply([&](Bool& x) { x |= true; });
	apply([&](Bool& x) { x |= false; });
	apply([&](Bool& x) { x ^= true; });
	apply([&](Bool& x) { x ^= false; });
	// with integers: computed as int, then converted to bool
	apply([&](Bool& x) { x &= 2; });
	apply([&](Bool& x) { x |= 2; });
	apply([&](Bool& x) { x ^= 3; });
	apply([&](Bool& x) { x &= i; });
	apply([&](Bool& x) { x |= i; });
	apply([&](Bool& x) { x ^= i; });
	apply([&](Bool& x) { x += b; });
	apply([&](Bool& x) { x -= b; });
	apply([&](Bool& x) { x *= cb; });
	apply([&](Bool& x) { x += 1; });
	apply([&](Bool& x) { x -= i; });
	apply([&](Bool& x) { x *= i; });
	apply([&](Bool& x) { x /= 2; });
	apply([&](Bool& x) { x %= 2; });
	apply([&](Bool& x) { x <<= 3; });
	apply([&](Bool& x) { x >>= 1; });
	apply([&](Bool& x) { x = i; }); // 256 is true, its low byte is not
	// the target itself as operand
	const auto applySelf = [&](auto&& operation) {
		Bool x = a;
		const Bool& self = x;
		operation(x, self);
		STORE(x);
	};
	applySelf([](Bool& x, const Bool& self) { x = self; });
	applySelf([](Bool& x, const Bool& self) { x &= self; });
	applySelf([](Bool& x, const Bool& self) { x |= self; });
	applySelf([](Bool& x, const Bool& self) { x ^= self; });
	applySelf([](Bool& x, const Bool& self) { x += self; });
	// the result is the target
	apply([&](Bool& x) { (x |= b) &= cb; });
	apply([&](Bool& x) { (x ^= true) |= b; });
	apply([&](Bool& x) { (x = b) ^= a; });
	Bool x = a;
	Bool y = b;
	x = y = true;
	STORE(x);
	STORE(y);
	STORE(a);
	STORE(b);
}

#undef STORE_LOGICAL
#undef STORE

template <typename T>
void conversionKernel(val<bool> a, val<T> x, val<T*> out, val<bool*> outBool) {
	const val<bool> ca = a;
	val<T> implicit = ca;
	out[0] = implicit;
	out[1] = static_cast<val<T>>(a);
	val<T> assigned = x;
	assigned = a;
	out[2] = assigned;
	val<bool> fromT = x;
	outBool[0] = fromT;
	outBool[1] = static_cast<val<bool>>(x);
	outBool[2] = static_cast<val<bool>>(static_cast<val<T>>(ca));
	val<bool> target = a;
	target = x;
	outBool[3] = target;
}

constexpr std::array BOOLS {false, true};

/// Runs the val instance of a kernel and the plain one over a truth table and compares what they stored.
template <typename Element, typename... Inputs, typename Run>
void compareKernels(const Run& traced, void (*native)(Inputs..., Element*), Inputs... inputs) {
	std::array<Element, SLOTS> got {};
	std::array<Element, SLOTS> want {};
	traced(inputs..., got.data());
	native(inputs..., want.data());
	std::string operands;
	((operands += Catch::Detail::stringify(inputs) + " "), ...);
	for (size_t slot = 0; slot < SLOTS; ++slot) {
		CAPTURE(slot, operands);
		CHECK(got[slot] == want[slot]);
	}
}

} // namespace

TEST_CASE("val<bool> operators: truth tables", "[bool]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		// bool results stored as bools and, through a conversion, as integers
		auto comparisons = engine.registerFunction(comparisonKernel<val<bool>, val<bool*>>);
		auto comparisonsAsInt = engine.registerFunction(comparisonKernel<val<bool>, val<int32_t*>>);
		auto logic = engine.registerFunction(logicKernel<val<bool>, val<bool*>>);
		auto logical = engine.registerFunction(logicalKernel<val<bool>, val<bool*>>);
		auto conditions = engine.registerFunction(logicalConditions<val<bool>, val<int32_t>>);
		for (bool a : BOOLS) {
			for (bool b : BOOLS) {
				CAPTURE(a, b);
				CHECK(conditions(a, b) == logicalConditions<bool, int32_t>(a, b));
				compareKernels<bool, bool, bool>(comparisons, comparisonKernel<bool, bool*>, a, b);
				compareKernels<int32_t, bool, bool>(comparisonsAsInt, comparisonKernel<bool, int32_t*>, a, b);
				compareKernels<bool, bool, bool>(logic, logicKernel<bool, bool*>, a, b);
				compareKernels<bool, bool, bool>(logical, logicalKernel<bool, bool*>, a, b);
			}
		}
	});
}

TEST_CASE("val<bool> operators: elements in memory", "[bool]") {
	// not only the value: an ordered comparison of bools in the IR is rejected by the verifier
	testing::forEachBackend(
	    [](NautilusEngine& engine) {
		    auto compare = engine.registerFunction(+[](val<bool> a, val<const bool*> p, val<bool*> out) {
			    out[0] = a < p[0];
			    out[1] = a <= p[0];
			    out[2] = a > p[0];
			    out[3] = a >= p[0];
			    out[4] = p[0] < a;
			    out[5] = p[0] <= a;
			    out[6] = p[0] > a;
			    out[7] = p[0] >= a;
			    out[8] = a == p[0];
			    out[9] = p[0] != a;
			    out[10] = p[0] < p[1];
			    out[11] = p[0] >= p[1];
			    out[12] = true > p[0];
			    out[13] = p[0] <= false;
		    });
		    for (bool a : BOOLS) {
			    for (bool b : BOOLS) {
				    CAPTURE(a, b);
				    const std::array<bool, 2> memory {b, a};
				    std::array<bool, 14> got {};
				    compare(a, memory.data(), got.data());
				    CHECK(got == std::array<bool, 14> {a<b, a <= b, a> b, a >= b, b<a, b <= a, b> a, b >= a, a == b,
				                                       b != a, b<a, b >= a, true> b, b <= false});
			    }
		    }
	    },
	    true, [](engine::Options& options) { options.setOption("ir.verifyAfterEachPass", true); });
}

TEST_CASE("val<bool> operators: promotion next to numbers", "[bool]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto promotion =
		    engine.registerFunction(promotionKernel<val<bool>, val<int32_t>, val<uint64_t>, val<int64_t*>>);
		auto floats = engine.registerFunction(floatKernel<val<bool>, val<double>, val<double*>>);
		for (bool a : BOOLS) {
			for (bool b : BOOLS) {
				for (int32_t i : {1, -1, 2, 256, std::numeric_limits<int32_t>::max() - 1}) {
					compareKernels<int64_t, bool, bool, int32_t, uint64_t>(
					    promotion, promotionKernel<bool, int32_t, uint64_t, int64_t*>, a, b, i,
					    static_cast<uint64_t>(i));
				}
			}
			for (double d : {0.0, -0.0, 1.0, 0.25, -1.5, std::numeric_limits<double>::infinity()}) {
				if (a || !std::isinf(d)) { // 0 * inf is NaN, which does not compare
					compareKernels<double, bool, double>(floats, floatKernel<bool, double, double*>, a, d);
				}
			}
		}
	});
}

TEST_CASE("val<bool> operators: assignments", "[bool]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto assignments = engine.registerFunction(assignmentKernel<val<bool>, val<int32_t>, val<bool*>>);
		for (bool a : BOOLS) {
			for (bool b : BOOLS) {
				for (int32_t i : {0, 1, 2, -1, 256, std::numeric_limits<int32_t>::min() + 2}) {
					compareKernels<bool, bool, bool, int32_t>(assignments, assignmentKernel<bool, int32_t, bool*>, a, b,
					                                          i);
				}
			}
		}
	});
}

TEMPLATE_TEST_CASE("val<bool> conversions", "[bool]", char, int8_t, uint8_t, int16_t, uint16_t, int32_t, uint32_t,
                   int64_t, uint64_t, float, double) {
	using T = TestType;
	testing::forEachBackend([](NautilusEngine& engine) {
		auto convert = engine.registerFunction(conversionKernel<T>);
		for (bool a : BOOLS) {
			for (T x : {T {0}, T {1}, T {2}, std::numeric_limits<T>::lowest(), std::numeric_limits<T>::max(),
			            std::numeric_limits<T>::min(), static_cast<T>(-1)}) {
				CAPTURE(a, x);
				std::array<T, 3> out {T {9}, T {9}, T {9}};
				std::array<bool, 4> outBool {};
				convert(a, x, out.data(), outBool.data());
				CHECK(out == std::array<T, 3> {static_cast<T>(a), static_cast<T>(a), static_cast<T>(a)});
				CHECK(outBool == std::array<bool, 4> {x != 0, x != 0, a, x != 0});
			}
		}
	});
}

// ---- control flow ---------------------------------------------------------------------------------------------------

namespace {

val<int32_t> flagsAcrossBranches(val<int32_t> x) {
	val<bool> small = x < 10;
	val<bool> even = x % 2 == 0;
	val<bool> seen = false;
	val<int32_t> result = 0;
	if (small) {
		result += 1;
		seen = even;
	} else {
		small = even; // x is not small, the flag is used for something else from here
		seen |= x > 100;
	}
	if (seen) {
		result += 10;
	}
	if (small) {
		result += 100;
	}
	if (!seen & even) {
		result += 1000;
	}
	return result;
}

int32_t flagsAcrossBranchesNative(int32_t x) {
	bool small = x < 10;
	const bool even = x % 2 == 0;
	bool seen = false;
	int32_t result = 0;
	if (small) {
		result += 1;
		seen = even;
	} else {
		small = even;
		seen |= x > 100;
	}
	return result + (seen ? 10 : 0) + (small ? 100 : 0) + (!seen && even ? 1000 : 0);
}

/// Steps until the flag stored by the body goes off; the flag is loop-carried.
val<int32_t> flagAsLoopCondition(val<int32_t> n) {
	val<bool> running = n > 0;
	val<int32_t> steps = 0;
	while (running) {
		steps += 1;
		n = select(n % 2 == 0, n / 2, n - 1);
		running = n != 0;
	}
	return steps;
}

val<int32_t> toggledInLoop(val<int32_t> n) {
	val<bool> odd = false;
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		if (odd) {
			sum += i;
		}
		odd = !odd;
	}
	return sum * 2 + odd;
}

val<int32_t> doWhile(val<int32_t> n) {
	val<int32_t> count = 0;
	val<bool> again = true;
	do {
		count += 1;
		again &= count < n;
	} while (again);
	return count;
}

/// The ternary operator is a branch on the val<bool>.
val<int32_t> ternary(val<bool> condition, val<int32_t> x, val<int32_t> y) {
	val<int32_t> picked = condition ? x : y;
	val<int32_t> other = condition == false ? x : y;
	return picked * 10 + other;
}

val<bool> isBetween(val<int32_t> x, val<int32_t> low, val<int32_t> high) {
	val<bool> result = low <= x;
	result &= x <= high;
	return result;
}

val<int32_t> resultOfFunction(val<int32_t> x) {
	if (!isBetween(x, 3, 5)) {
		return 0;
	}
	val<bool> isFour = isBetween(x, 4, 4);
	return isFour + 1;
}

/// Reduces a column of bools with one flag per operator.
val<int32_t> reduceColumn(val<bool*> column, val<int64_t> n) {
	val<bool> all = true;
	val<bool> any = false;
	val<bool> parity = false;
	val<int32_t> count = 0;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		val<bool> value = column[i];
		all &= value;
		any |= value;
		parity ^= value;
		count += value;
	}
	return count * 8 + all * 4 + any * 2 + parity;
}

} // namespace

TEST_CASE("val<bool> as condition, flag and result", "[bool]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto flags = engine.registerFunction(flagsAcrossBranches);
		for (int32_t x : {-4, -3, 0, 9, 10, 11, 100, 101, 102}) {
			CAPTURE(x);
			CHECK(flags(x) == flagsAcrossBranchesNative(x));
		}

		auto loop = engine.registerFunction(flagAsLoopCondition);
		CHECK(loop(-1) == 0);
		CHECK(loop(0) == 0);
		CHECK(loop(1) == 1);
		CHECK(loop(12) == 5); // 12 6 3 2 1 0

		auto toggled = engine.registerFunction(toggledInLoop);
		CHECK(toggled(0) == 0);
		CHECK(toggled(1) == 1);
		CHECK(toggled(6) == 2 * (1 + 3 + 5));
		CHECK(toggled(7) == 2 * (1 + 3 + 5) + 1);

		auto repeated = engine.registerFunction(doWhile);
		CHECK(repeated(-5) == 1);
		CHECK(repeated(1) == 1);
		CHECK(repeated(4) == 4);

		auto picked = engine.registerFunction(ternary);
		CHECK(picked(true, 3, 7) == 37);
		CHECK(picked(false, 3, 7) == 73);

		auto called = engine.registerFunction(resultOfFunction);
		CHECK(called(2) == 0);
		CHECK(called(3) == 1);
		CHECK(called(4) == 2);
		CHECK(called(5) == 1);
		CHECK(called(6) == 0);

		auto reduce = engine.registerFunction(reduceColumn);
		std::array column {true, true, false, true};
		CHECK(reduce(column.data(), 0) == 4);
		CHECK(reduce(column.data(), 1) == 8 + 4 + 2 + 1);
		CHECK(reduce(column.data(), 2) == 16 + 4 + 2);
		CHECK(reduce(column.data(), 4) == 24 + 2 + 1);
	});
}

// ---- branch probability ---------------------------------------------------------------------------------------------

TEST_CASE("Probability of a val<bool>", "[bool]") {
	val<bool> likely = true;
	CHECK(val<bool>().getIsTrueProbability() == 0.5);
	CHECK(likely.getIsTrueProbability() == 0.5);
	likely.setIsTrueProbability(0.9);
	CHECK(likely.getIsTrueProbability() == 0.9);

	SECTION("bounds") {
		likely.setIsTrueProbability(0.0);
		CHECK(likely.getIsTrueProbability() == 0.0);
		likely.setIsTrueProbability(1.0);
		CHECK(likely.getIsTrueProbability() == 1.0);
		likely.setIsTrueProbability(-0.25);
		CHECK(likely.getIsTrueProbability() == 0.0);
		likely.setIsTrueProbability(std::numeric_limits<double>::infinity());
		CHECK(likely.getIsTrueProbability() == 1.0);
	}
	SECTION("copies and moves take it along") {
		val<bool> copy = likely;
		CHECK(copy.getIsTrueProbability() == 0.9);
		copy.setIsTrueProbability(0.1);
		CHECK(likely.getIsTrueProbability() == 0.9);
		val<bool> moved = std::move(copy);
		CHECK(moved.getIsTrueProbability() == 0.1);
	}
	SECTION("assignments replace it") {
		val<bool> target = false;
		target.setIsTrueProbability(0.2);
		target = likely;
		CHECK(target.getIsTrueProbability() == 0.9);
		CHECK(static_cast<bool>(target));
		target = std::move(likely);
		CHECK(target.getIsTrueProbability() == 0.9);
		target = false; // a new value: nothing is known about it
		CHECK(target.getIsTrueProbability() == 0.5);
		CHECK_FALSE(static_cast<bool>(target));
	}
	SECTION("the result of an operator has none") {
		CHECK((!likely).getIsTrueProbability() == 0.5);
		CHECK((likely & true).getIsTrueProbability() == 0.5);
		CHECK((likely == false).getIsTrueProbability() == 0.5);
		likely ^= true;
		CHECK(likely.getIsTrueProbability() == 0.5);
	}
	SECTION("swap") {
		val<bool> other = false;
		other.setIsTrueProbability(0.3);
		std::swap(likely, other);
		CHECK(likely.getIsTrueProbability() == 0.3);
		CHECK(other.getIsTrueProbability() == 0.9);
	}
}

TEST_CASE("A probability hint never changes the result", "[bool]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		for (double probability : {-1.0, 0.0, 0.01, 0.5, 0.99, 1.0, 2.0}) {
			CAPTURE(probability);
			std::function<val<int32_t>(val<int32_t>)> count = [probability](val<int32_t> n) {
				val<int32_t> result = 0;
				for (val<int32_t> i = 0; i < n; i = i + 1) {
					val<bool> even = i % 2 == 0;
					even.setIsTrueProbability(probability);
					val<bool> hinted = even; // the copy is hinted too
					if (hinted) {
						result += 1;
					} else {
						result += 100;
					}
				}
				return result;
			};
			auto f = engine.registerFunction(count);
			CHECK(f(0) == 0);
			CHECK(f(5) == 203);
		}
	});
}

} // namespace nautilus::engine
