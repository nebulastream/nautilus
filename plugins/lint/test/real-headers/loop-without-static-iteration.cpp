// Cases of nautilus-loop-without-static-iteration against the real Nautilus headers. Lines that must produce a warning
// end with `// WARN`.
#include <cstdint>
#include <nautilus/core.hpp>
#include <nautilus/static.hpp>
#include <vector>

namespace nautilus::lint::test {

val<int64_t> absOf(val<int64_t> x) {
	val<int64_t> result = x;
	if (x < val<int64_t>(0)) {
		result = x * val<int64_t>(-1);
	}
	return result;
}

// Traced with n = 2: "Invalid trace: no Return operation was recorded"
val<int64_t> plainCounter(val<int64_t> x, int n) {
	val<int64_t> r = x;
	for (int i = 0; i < n; ++i) { // WARN
		r = absOf(r - val<int64_t>(5)) + val<int64_t>(1);
	}
	return r;
}

// Traced correctly
val<int64_t> staticValCounter(val<int64_t> x, int n) {
	val<int64_t> r = x;
	for (static_val<int> i = 0; i < n; ++i) {
		r = absOf(r - val<int64_t>(5)) + val<int64_t>(1);
	}
	return r;
}

// Traced correctly
val<int64_t> staticIterable(val<int64_t> x, std::vector<int64_t>& offsets) {
	val<int64_t> r = x;
	for (const auto offset : static_iterable(offsets)) {
		r = absOf(r - val<int64_t>(offset));
	}
	return r;
}

// A traced loop: stays a loop in the trace
val<int64_t> tracedLoop(val<int64_t> x, val<int64_t> n) {
	val<int64_t> r = x;
	for (val<int64_t> i = 0; i < n; i = i + 1) {
		r = absOf(r - val<int64_t>(5));
	}
	return r;
}

} // namespace nautilus::lint::test
