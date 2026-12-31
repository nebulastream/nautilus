#include "ProgramTest.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <utility>

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {
void store_missing_downcast(val<unsigned int*> v) {
	*v = (val<long>) -1;
}

// Regression (issue #95): a native C++ ternary selecting between two
// pre-existing val<int32_t> lvalues (as opposed to fresh literals) hit both
// arms via the same copy-construction call site. The tracer's tag-based
// control-flow-merge detection treated the second arm's copy as a revisit of
// the first arm's already-recorded copy (same tag, since both arms reach the
// identical call site) and silently dropped it instead of recording it,
// so the STORE below always used the "true" arm's value regardless of the
// branch actually taken ("double jump" miscompilation).
void ternary_double_jump_gh_95(val<int32_t*> x, val<int32_t*> y) {
	val<int32_t> a {*x};
	val<int32_t> b {*y};
	*x = (val<int32_t>) (a > b ? a : b);
}

#ifdef ENABLE_TRACING // the references are those of the tracer
struct Pair {
	int32_t first, second;
};

/// Pointers that share one traced value, which is alive once per reference that a val holds.
template <size_t N>
struct Aliases {
	explicit Aliases(val<Pair*>& p) : Aliases(p + 1, std::make_index_sequence<N> {}) {
	}
	template <size_t... I>
	Aliases(const val<Pair*>& next, std::index_sequence<I...>)
	    : pointers {val<Pair*>((static_cast<void>(I), nullptr),
	                           ::nautilus::details::StateResolver<const val<Pair*>&>::getState(next))...} {
	}
	std::array<val<Pair*>, N> pointers;
};

// Regression: the hash of the values that are alive was linear, so that a value with two references looked like one
// with twice its number and one reference. The arms of the `if` leave behind either, and were merged after it: the path
// that C++ takes in `aliases ? 100 : 200` was then the same for both. `before` moves the numbers until they collide.
template <size_t N>
val<int32_t> merge_of_different_alive_values(val<int32_t> x, val<Pair*> p, int before, int after) {
	for (static_val<int> i = 0; i < before; ++i) {
		val<int32_t> unused = x;
	}
	std::optional<Aliases<N>> aliases;
	std::optional<val<int32_t>> value;
	if (x > 5) {
		aliases.emplace(p);
	} else {
		value.emplace(x * 2 + 7);
	}
	val<int32_t> y = x + 3;
	y = y + (aliases ? 100 : 200);
	for (static_val<int> i = 0; i < after; ++i) {
		val<int32_t> unused = x;
	}
	return y;
}

template <size_t N>
void checkMerge(testing::Stage& stage) {
	Pair pair {1, 2};
	for (int before = 0; before < 4; ++before) {
		for (int after = 0; after < 14; ++after) {
			CAPTURE(N, before, after);
			auto f = stage.registerFunction(std::function([before, after](val<int32_t> x, val<Pair*> p) {
				return merge_of_different_alive_values<N>(x, p, before, after);
			}));
			REQUIRE(f(1, &pair) == 204);
			REQUIRE(f(50, &pair) == 153);
		}
	}
}
#endif
} // namespace

#ifdef ENABLE_TRACING
TEST_CASE("Paths with different values alive are not merged") {
	// (the backends make no difference, and a system compiler or LLVM would take long)
	testing::forEachStage(
	    [](testing::Stage& stage) {
		    checkMerge<2>(stage);
		    checkMerge<3>(stage);
	    },
	    {.notOn = {"cpp", "mlir"}, .image = false});
}
#endif

/// The loop is left in its first iteration, which only the conversion finds out: until then the first difference is
/// that of a loop variable, and afterwards that of a constant.
static val<int32_t> subtractTwiceFromConstant(val<int32_t> x) {
	val<int32_t> left = 20;
	val<int32_t> flag = 1;
	while (true) {
		left = left - 1;
		if (flag == 1) {
			left = left - 1;
			break;
		}
		x = x + 1;
	}
	return x + left;
}

PROGRAM_TEST("regressions/subtractTwiceFromConstant", subtractTwiceFromConstant) {
	REQUIRE(f(0) == 18); // was 22: 20 - (-1 + -1)
	REQUIRE(f(-18) == 0);
}

/// The loop starts with an `if` that only chooses between a constant and the value that the loop carries. The asmjit
/// backend makes it a conditional move, so its two sides are no blocks that the end of the loop could jump to.
static val<int32_t> constantOrCarriedInLoop(val<int32_t> x) {
	val<int32_t> c = x * 2, f = 25;
	while (true) {
		if (c >= 3) {
			c = 9;
		}
		f = f - 1;
		if (f < 0) {
			break;
		}
	}
	return c * 5;
}

PROGRAM_TEST("regressions/constantOrCarriedInLoop", constantOrCarriedInLoop) {
	REQUIRE(f(0) == 0);
	REQUIRE(f(1) == 10);
	REQUIRE(f(2) == 45);
	REQUIRE(f(100) == 45);
	REQUIRE(f(-7) == -70);
}

/// The same in a function with a bool that decides a branch behind another one, which the backend lowers differently.
static val<int32_t> constantOrCarriedInLoopAndFlag(val<int32_t> x, val<int32_t> y) {
	val<int32_t> c = x * 2, f = 25;
	while (true) {
		if (c >= 3) {
			c = 9;
		}
		f = f - 1;
		if (f < 0) {
			break;
		}
	}
	val<bool> both = false;
	if (x > 3) {
		both = y > 3;
	}
	if (both) {
		return c * y;
	}
	return c - y * 7;
}

PROGRAM_TEST("regressions/constantOrCarriedInLoopAndFlag", constantOrCarriedInLoopAndFlag) {
	REQUIRE(f(1, 1) == -5);
	REQUIRE(f(1, 10) == -68);
	REQUIRE(f(5, 1) == 2);
	REQUIRE(f(5, 10) == 90);
}

PROGRAM_TEST("regressions/store_mising_downcast-gh_#90", store_missing_downcast) {
	unsigned int value = 0;
	f(&value);
	REQUIRE(value == UINT_MAX);
}

PROGRAM_TEST("regressions/ternary_double_jump-gh_#95", ternary_double_jump_gh_95) {
	int32_t a = 100, b = 5;
	f(&a, &b);
	REQUIRE(a == 100); // the "greater" arm

	a = 5;
	b = 100;
	f(&a, &b);
	REQUIRE(a == 100); // the "lesser" arm
}

} // namespace nautilus::engine
