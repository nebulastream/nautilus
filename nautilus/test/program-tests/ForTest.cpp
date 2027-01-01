// The bounds of the counted `For` of nautilus/control_flow.hpp that are not vals of one type.
#include "ProgramTest.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <cstdint>
#include <type_traits>

namespace nautilus::engine {

namespace {

/// A body that checks the type of its index and adds it to @p sum.
template <typename Expected>
auto add(val<int64_t>& sum) {
	return [&sum](auto& i) {
		static_assert(std::is_same_v<decltype(i), val<Expected>&>);
		sum = sum + static_cast<val<int64_t>>(i);
	};
}

val<int64_t> literalAndVal(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(0, n, add<int64_t>(sum));
	For(n, 10, add<int64_t>(sum));
	return sum;
}

val<int64_t> literalAndUnsignedVal(val<uint32_t> n) {
	val<int64_t> sum = 0;
	For(0, n, add<uint32_t>(sum));
	return sum;
}

val<int64_t> hostValues() {
	const uint64_t entries = 3;
	val<int64_t> sum = 0;
	For(0, 2 * entries, add<uint64_t>(sum));
	For(2, 5, add<int>(sum));
	return sum;
}

val<int64_t> steps(val<int64_t> n) {
	val<int64_t> sum = 0;
	For(0, n, 3, add<int64_t>(sum));
	For(val<int64_t>(0), n, 4, add<int64_t>(sum));
	For(1, 9, n, add<int64_t>(sum));
	return sum;
}

val<int64_t> twoWidths(val<int32_t> begin, val<int64_t> end) {
	val<int64_t> sum = 0;
	For(begin, end, add<int64_t>(sum));
	return sum;
}

val<int64_t> smallType(val<uint8_t> n) {
	val<int64_t> sum = 0;
	For(0, n, add<int>(sum));                   // the common type of int and uint8_t
	For(val<uint8_t>(0), n, add<uint8_t>(sum)); // vals of one type keep it
	return sum;
}

val<int64_t> elements(val<int32_t*> bounds) {
	val<int64_t> sum = 0;
	For(bounds[0], bounds[1], add<int32_t>(sum));
	For(0, *bounds, add<int32_t>(sum));
	return sum;
}

val<int64_t> staticVals(val<int32_t> n) {
	val<int64_t> sum = 0;
	for (static_val<int32_t> begin = 0; begin < 3; ++begin) {
		For(begin, n, add<int32_t>(sum));
	}
	return sum;
}

val<int64_t> endIsReadOnce(val<int64_t> n) {
	val<int64_t> times = 0;
	For(0, n,
	    [&](val<int64_t>) {
		    n = 0;
		    times = times + 1;
	    },
	    {.unroll = 1});
	return times;
}

} // namespace

PROGRAM_TEST("for-tests/literalAndVal", literalAndVal) {
	CHECK(f(4) == 6 + 39);
	CHECK(f(0) == 45);
	CHECK(f(-1) == 44);
	CHECK(f(12) == 66);
}

PROGRAM_TEST("for-tests/literalAndUnsignedVal", literalAndUnsignedVal) {
	CHECK(f(5) == 10);
	CHECK(f(0) == 0);
}

PROGRAM_TEST("for-tests/hostValues", hostValues) {
	CHECK(f() == 15 + 9);
}

PROGRAM_TEST("for-tests/steps", steps) {
	CHECK(f(8) == 9 + 4 + 1);
	CHECK(f(3) == 0 + 0 + 12);
}

PROGRAM_TEST("for-tests/twoWidths", twoWidths) {
	CHECK(f(2, 5) == 9);
	CHECK(f(-3, 2) == -5);
}

PROGRAM_TEST("for-tests/smallType", smallType) {
	CHECK(f(4) == 12);
	CHECK(f(255) == 2 * 32385);
}

PROGRAM_TEST("for-tests/elements", elements) {
	std::array<int32_t, 2> bounds {2, 5};
	CHECK(f(bounds.data()) == 9 + 1);
}

PROGRAM_TEST("for-tests/staticVals", staticVals) {
	CHECK(f(4) == 6 + 6 + 5);
	CHECK(f(1) == 0);
}

PROGRAM_TEST("for-tests/endIsReadOnce", endIsReadOnce) {
	CHECK(f(3) == 3);
}

} // namespace nautilus::engine
