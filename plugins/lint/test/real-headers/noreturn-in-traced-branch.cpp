// Cases of nautilus-noreturn-in-traced-branch against the real Nautilus headers. Lines that must produce a warning end
// with `// WARN`. Assertions are enabled here; in a build with NDEBUG and without _GLIBCXX_ASSERTIONS they do not
// exist.
#undef NDEBUG
#ifndef _GLIBCXX_ASSERTIONS
#define _GLIBCXX_ASSERTIONS 1
#endif
#include <algorithm>
#include <cassert>
#include <cstdint>
#include <cstdlib>
#include <nautilus/core.hpp>
#include <stdexcept>

namespace nautilus::lint::test {

// assert on a traced condition: tracing takes the failing direction and aborts
val<int64_t> assertTraced(val<int64_t> x) {
	assert(x > val<int64_t>(0)); // WARN
	return x;
}

// assert on a plain C++ condition: decided while tracing
val<int64_t> assertPlain(val<int64_t> x, int64_t limit) {
	assert(limit > 0);
	return x + val<int64_t>(limit);
}

val<int64_t> abortOnTracedCondition(val<int64_t> x) {
	if (x < val<int64_t>(0)) {
		std::abort(); // WARN
	}
	return x;
}

val<int64_t> throwOnTracedCondition(val<int64_t> x) {
	if (x < val<int64_t>(0)) {
		throw std::runtime_error("negative"); // WARN
	}
	return x;
}

// thrown when the compiled code runs
val<int64_t> throwInsideInvoke(val<int64_t> x) {
	if (x < val<int64_t>(0)) {
		invoke(+[] { throw std::runtime_error("negative"); });
	}
	return x;
}

// a plain C++ condition
val<int64_t> throwOnPlainCondition(val<int64_t> x, bool valid) {
	if (!valid) {
		throw std::runtime_error("invalid");
	}
	return x;
}

// a plain C++ condition inside a traced loop: plain data decides, also when the function runs directly
val<int64_t> throwOnPlainConditionInTracedLoop(val<int64_t> n, bool supported) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + val<int64_t>(1)) {
		if (supported) {
			sum = sum + i;
		} else {
			throw std::runtime_error("unsupported");
		}
	}
	return sum;
}

// the body of a traced loop
val<int64_t> exitInTracedLoop(val<int64_t> n) {
	val<int64_t> sum = 0;
	for (val<int64_t> i = 0; i < n; i = i + val<int64_t>(1)) {
		if (i > val<int64_t>(100)) {
			std::exit(1); // WARN
		}
		sum = sum + i;
	}
	return sum;
}

// std::clamp on vals asserts !(hi < lo) (measured: all backends abort while tracing, direct execution is correct)
val<int64_t> clampOnVals(val<int64_t> x) {
	const val<int64_t> lo = -1;
	const val<int64_t> hi = 1;
	return std::clamp(x, lo, hi); // WARN
}

// std::clamp inside invoke, on plain values
val<int64_t> clampInsideInvoke(val<int64_t> x) {
	return invoke(+[](int64_t v) { return std::clamp(v, int64_t {-1}, int64_t {1}); }, x);
}

// a helper of the project is reported in its own body, not at its callers
void checkPositive(val<int64_t> x) {
	if (x < val<int64_t>(0)) {
		std::terminate(); // WARN
	}
}
val<int64_t> callsCheckPositive(val<int64_t> x) {
	checkPositive(x);
	return x;
}

} // namespace nautilus::lint::test
