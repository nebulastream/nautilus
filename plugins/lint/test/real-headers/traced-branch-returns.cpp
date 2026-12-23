// Cases of nautilus-traced-branch-returns against the real Nautilus headers. Lines that must produce a warning end with
// `// WARN`. With ten calls whose results stay alive, absTwoReturns traced 2047 blocks, the other two 31.
#include <cstdint>
#include <nautilus/core.hpp>

namespace nautilus::lint::test {

val<int64_t> absTwoReturns(val<int64_t> x) {
	if (x < val<int64_t>(0)) {
		return x * val<int64_t>(-1); // WARN
	}
	return x;
}

val<int64_t> absOneValue(val<int64_t> x) {
	val<int64_t> result = x;
	if (x < val<int64_t>(0)) {
		result = x * val<int64_t>(-1);
	}
	return result;
}

val<int64_t> absStaticReturn(val<int64_t> x, bool isUnsigned) {
	if (isUnsigned) {
		return x;
	}
	val<int64_t> result = x;
	if (x < val<int64_t>(0)) {
		result = x * val<int64_t>(-1);
	}
	return result;
}

} // namespace nautilus::lint::test
