#include "CApiTestUtil.hpp"
#include "nautilus/c/builder.h"
#include "nautilus/c/simd.h"
#include <catch2/catch_test_macros.hpp>
#include <string>

namespace nautilus::capi::test {

TEST_CASE("simd C API: the width of a vector", "[simd][c-api]") {
	const auto bytes = nautilus_simd_vector_bytes();
	CHECK((bytes == 16 || bytes == 32 || bytes == 64));
}

} // namespace nautilus::capi::test
