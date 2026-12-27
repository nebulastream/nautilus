// How each assumption looks in LLVM IR, as a hint of the compiler and as nothing.
#include "ProgramTest.hpp"
#include "nautilus/specialization/assume.hpp"
#include "nautilus/specialization/plugin.hpp"

namespace nautilus::testing {

namespace {

// Test function that uses nautilus_assume
val<int32_t> assumeFunction(val<int32_t> x) {
	val<bool> condition = x > 0;
	nautilus_assume(condition);
	return x + 1;
}

// Test function that uses nautilus_assume with a more complex condition
val<int32_t> assumeComplexCondition(val<int32_t> x, val<int32_t> y) {
	val<bool> condition = (x > 0) && (y > 0);
	nautilus_assume(condition);
	return x + y;
}

// Test function that uses nautilus_assume_aligned
val<int32_t> assumeAlignedFunction(val<int32_t*> ptr) {
	nautilus_assume_aligned((val<void*>) ptr, 16);
	return *ptr;
}

// Test function that uses nautilus_assume_noalias (separate storage)
val<int32_t> noaliasFunction(val<int32_t*> a, val<int32_t*> b) {
	nautilus_assume_noalias((val<void*>) a, (val<void*>) b);
	*a = 1;
	return *b;
}

} // namespace

PROGRAM_TEST("assume/assumeFunction", assumeFunction) {
	REQUIRE(f(41) == 42);
}
PROGRAM_TEST("assume/assumeComplexCondition", assumeComplexCondition) {
	REQUIRE(f(1, 2) == 3);
}
PROGRAM_TEST("assume/assumeAlignedFunction", assumeAlignedFunction) {
	alignas(16) int32_t value = 7;
	REQUIRE(f(&value) == 7);
}
PROGRAM_TEST("assume/noaliasFunction", noaliasFunction) {
	int32_t a = 0, b = 7;
	REQUIRE(f(&a, &b) == 7);
	REQUIRE(a == 1);
}

} // namespace nautilus::testing
