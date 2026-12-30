#include "CastMatrix.hpp"

namespace nautilus::engine {

TEMPLATE_TEST_CASE("Casts of every type to every type", "[program]", float, double, bool) {
	castsToEveryType<TestType>();
}

} // namespace nautilus::engine
