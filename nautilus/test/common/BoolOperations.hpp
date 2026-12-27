#pragma once

#include "../api-compat/common/BoolOperations.hpp"

namespace nautilus::engine {

// Negated ordered float comparisons. With a NaN operand every ordered
// comparison is false, so each of these returns true; `!(a < b)` must not be
// rewritten to `a >= b`.
template <typename T>
val<bool> notLessThan(val<T> a, val<T> b) {
	return !(a < b);
}

template <typename T>
val<bool> notLessEquals(val<T> a, val<T> b) {
	return !(a <= b);
}

// A condition kept in a val<bool> and used again after other traced operations. Each use is a traced branch of
// its own. (A C++ bool would not be part of the trace: tracing merges both paths at the first store and the false
// path would run the second branch too. val<bool> no longer converts to bool implicitly, so `bool c = x > y;` does
// not compile.)
val<int32_t> boolStoredUsedTwice(val<int32_t> x, val<int32_t> y) {
	val<bool> c = x > y;
	val<int32_t> result = 0;
	if (c) {
		result = result + 1;
	}
	result = result + 100;
	if (c) {
		result = result + 10;
	}
	return result;
}

// val<bool> to an arithmetic val: 1 or 0, traced as a select, not as a branch
val<int32_t> boolToIntArithmetic(val<int32_t> x, val<int32_t> y) {
	val<bool> c = x > y;
	val<int32_t> asInt = c;
	return asInt * 10 + y;
}

template <typename T>
val<bool> notGreaterThan(val<T> a, val<T> b) {
	return !(a > b);
}

template <typename T>
val<bool> notGreaterEquals(val<T> a, val<T> b) {
	return !(a >= b);
}

template <typename T>
val<int32_t> branchOnNotLessThan(val<T> a, val<T> b) {
	if (!(a < b)) {
		return 1;
	}
	return 0;
}

} // namespace nautilus::engine
