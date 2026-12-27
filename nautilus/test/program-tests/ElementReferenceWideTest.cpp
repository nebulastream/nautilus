#include "ElementReferenceBodies.hpp"
#include <cstdint>

namespace nautilus::engine {

TEMPLATE_TEST_CASE("Elements: reading operators, 64-bit integers and floating point", "[element]", int64_t, uint64_t,
                   float, double) {
	checkReads<TestType>();
}

TEMPLATE_TEST_CASE("Elements: shifts of 64-bit elements", "[element]", int64_t, uint64_t) {
	testing::forEachStage([](testing::Stage& stage) {
		using T = TestType;
		// the amounts are above the width of an int, and of a type of their own
		auto left = stage.registerFunction(+[](val<const T*> p, val<const uint8_t*> n) { return p[0] << n[0]; });
		auto right = stage.registerFunction(+[](val<const T*> p, val<const uint8_t*> n) { return p[0] >> n[0]; });
		auto literal = stage.registerFunction(+[](val<const uint8_t*> n) { return T(-3) << n[0]; });
		auto assigned = stage.registerFunction(+[](val<T*> p, val<const uint8_t*> n) {
			p[0] <<= n[0];
			p[0] >>= 40;
		});
		for (T value : edgeValues<T>()) {
			for (uint8_t amount : {31, 32, 33, 63}) {
				CAPTURE(value, +amount);
				CHECK(left(&value, &amount) == static_cast<T>(value << amount));
				CHECK(right(&value, &amount) == static_cast<T>(value >> amount));
				CHECK(literal(&amount) == static_cast<T>(T(-3) << amount));
				T stored = value;
				assigned(&stored, &amount);
				CHECK(stored == static_cast<T>(static_cast<T>(value << amount) >> 40));
			}
		}
	});
}

} // namespace nautilus::engine
