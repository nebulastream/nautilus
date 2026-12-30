#include "CastMatrix.hpp"

namespace nautilus::engine {

TEMPLATE_TEST_CASE("Casts of every type to every type", "[program]", uint8_t, uint16_t, uint32_t, uint64_t) {
	castsToEveryType<TestType>();
}

} // namespace nautilus::engine
