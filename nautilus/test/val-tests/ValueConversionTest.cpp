// What val<T> does beyond the value tests of 0.3 (../api-compat).
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <type_traits>

namespace nautilus {

// val<bool> converts to bool only explicitly (in conditions, static_cast): a C++ bool that holds a traced condition
// is not part of the trace and gives wrong results when it is used after another traced operation.
static_assert(!std::is_convertible_v<val<bool>, bool>);
static_assert(std::is_constructible_v<bool, val<bool>>);
// ... but it converts to arithmetic vals without a branch
static_assert(std::is_convertible_v<val<bool>, val<int32_t>>);
static_assert(std::is_convertible_v<val<bool>, val<double>>);

TEST_CASE("an element is copied to another place") {
	int ints[] = {1, 2, 3};
	const int constants[] = {7, 8, 9};
	bool bools[] = {false, true};
	int64_t wide[] = {0};
	val<int*> i(ints);
	val<const int*> c(constants);
	val<bool*> b(bools);
	val<int64_t*> w(wide);
	i[0] = i[2];
	REQUIRE(ints[0] == 3);
	i[1] = c[1];
	REQUIRE(ints[1] == 8);
	b[0] = b[1]; // compiled before 0.4, and stored nothing
	REQUIRE(bools[0]);
	w[0] = i[1];
	REQUIRE(wide[0] == 8);
	*i = *c;
	REQUIRE(ints[0] == 7);
	REQUIRE(static_cast<bool>(static_cast<val<float>>(i[1]) == val<float>(8.0f)));
}

TEST_CASE("a traced unsigned offset steps back like the built-in one") {
	int values[] = {1, 2, 3, 4, 5};
	const val<int*> p(&values[4]);
	REQUIRE(static_cast<bool>(p - val<uint8_t>(2) == val<int*>(&values[2])));
	REQUIRE(static_cast<bool>(p - val<uint16_t>(2) == val<int*>(&values[2])));
	REQUIRE(static_cast<bool>(p - val<uint32_t>(2) == val<int*>(&values[2])));
	REQUIRE(static_cast<bool>(p - val<uint64_t>(2) == val<int*>(&values[2])));
	uint32_t rawTwo = 2;
	val<uint32_t*> twoPtr = &rawTwo;
	REQUIRE(static_cast<bool>(p - twoPtr[0] == val<int*>(&values[2])));
	val<int*> q(&values[4]);
	q -= val<uint32_t>(1);
	REQUIRE(static_cast<bool>(q == val<int*>(&values[3])));
	q += val<uint32_t>(1);
	REQUIRE(static_cast<bool>(q == p));
}

} // namespace nautilus
