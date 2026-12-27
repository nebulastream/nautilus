#include "PointerFunctions.hpp"
#include "ProgramTest.hpp"

namespace nautilus::engine {

using namespace nautilus::testing;

namespace {
int32_t values[10] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
} // namespace

PROGRAM_TEST("pointer-tests/pointerAdd", pointerAdd) {
	REQUIRE(f(values, (int32_t) 0) == 1);
	REQUIRE(f(values, (int32_t) 1) == 2);
}

PROGRAM_TEST("pointer-tests/pointerAddConst", pointerAddConst) {
	REQUIRE(f(values) == 3);
}

PROGRAM_TEST("pointer-tests/pointerSub", pointerSub) {
	REQUIRE(f(values, (int32_t) 0) == 1);
	REQUIRE(f(&values[1], (int32_t) 1) == 1);
	REQUIRE(f(&values[2], (int32_t) 2) == 1);
}

PROGRAM_TEST("pointer-tests/pointerSubConst", pointerSubConst) {
	REQUIRE(f(&values[2]) == 1);
	REQUIRE(f(&values[3]) == 2);
}

// pointer arithmetic with different pointer element types (fixed int32_t offset)
PROGRAM_TEST("pointer-tests/pointerAdd_i8_i32", pointerAddInt<int8_t, int32_t>) {
	int8_t data[] = {10, 20, 30, 40, 50};
	REQUIRE(f(data, (int32_t) 0) == 10);
	REQUIRE(f(data, (int32_t) 1) == 20);
	REQUIRE(f(data, (int32_t) 4) == 50);
}

PROGRAM_TEST("pointer-tests/pointerAdd_i16_i32", pointerAddInt<int16_t, int32_t>) {
	int16_t data[] = {100, 200, 300, 400, 500};
	REQUIRE(f(data, (int32_t) 0) == 100);
	REQUIRE(f(data, (int32_t) 1) == 200);
	REQUIRE(f(data, (int32_t) 4) == 500);
}

PROGRAM_TEST("pointer-tests/pointerAdd_i64_i32", pointerAddInt<int64_t, int32_t>) {
	int64_t data[] = {1000, 2000, 3000, 4000, 5000};
	REQUIRE(f(data, (int32_t) 0) == 1000);
	REQUIRE(f(data, (int32_t) 1) == 2000);
	REQUIRE(f(data, (int32_t) 4) == 5000);
}

// pointer arithmetic with different integer offset types (fixed int32_t pointer element)
PROGRAM_TEST("pointer-tests/pointerAdd_i32_i8", pointerAddInt<int32_t, int8_t>) {
	REQUIRE(f(values, (int8_t) 0) == 1);
	REQUIRE(f(values, (int8_t) 1) == 2);
	REQUIRE(f(values, (int8_t) 3) == 4);
}

PROGRAM_TEST("pointer-tests/pointerAdd_i32_i16", pointerAddInt<int32_t, int16_t>) {
	REQUIRE(f(values, (int16_t) 0) == 1);
	REQUIRE(f(values, (int16_t) 1) == 2);
	REQUIRE(f(values, (int16_t) 3) == 4);
}

PROGRAM_TEST("pointer-tests/pointerAdd_i32_i64", pointerAddInt<int32_t, int64_t>) {
	REQUIRE(f(values, (int64_t) 0) == 1);
	REQUIRE(f(values, (int64_t) 1) == 2);
	REQUIRE(f(values, (int64_t) 3) == 4);
}

PROGRAM_TEST("pointer-tests/pointerAdd_i32_ui32", pointerAddInt<int32_t, uint32_t>) {
	REQUIRE(f(values, (uint32_t) 0) == 1);
	REQUIRE(f(values, (uint32_t) 1) == 2);
	REQUIRE(f(values, (uint32_t) 3) == 4);
}

PROGRAM_TEST("pointer-tests/pointerAdd_i32_ui64", pointerAddInt<int32_t, uint64_t>) {
	REQUIRE(f(values, (uint64_t) 0) == 1);
	REQUIRE(f(values, (uint64_t) 1) == 2);
	REQUIRE(f(values, (uint64_t) 3) == 4);
}

// pointer subtraction with different pointer element types
PROGRAM_TEST("pointer-tests/pointerSub_i8_i32", pointerSubInt<int8_t, int32_t>) {
	int8_t data[] = {10, 20, 30, 40, 50};
	REQUIRE(f(data, (int32_t) 0) == 10);
	REQUIRE(f(&data[1], (int32_t) 1) == 10);
	REQUIRE(f(&data[4], (int32_t) 4) == 10);
}

PROGRAM_TEST("pointer-tests/pointerSub_i16_i32", pointerSubInt<int16_t, int32_t>) {
	int16_t data[] = {100, 200, 300, 400, 500};
	REQUIRE(f(data, (int32_t) 0) == 100);
	REQUIRE(f(&data[1], (int32_t) 1) == 100);
	REQUIRE(f(&data[4], (int32_t) 4) == 100);
}

PROGRAM_TEST("pointer-tests/pointerSub_i64_i32", pointerSubInt<int64_t, int32_t>) {
	int64_t data[] = {1000, 2000, 3000, 4000, 5000};
	REQUIRE(f(data, (int32_t) 0) == 1000);
	REQUIRE(f(&data[1], (int32_t) 1) == 1000);
	REQUIRE(f(&data[4], (int32_t) 4) == 1000);
}

// pointer subtraction with different offset integer types
PROGRAM_TEST("pointer-tests/pointerSub_i32_i8", pointerSubInt<int32_t, int8_t>) {
	REQUIRE(f(values, (int8_t) 0) == 1);
	REQUIRE(f(&values[1], (int8_t) 1) == 1);
	REQUIRE(f(&values[3], (int8_t) 3) == 1);
}

PROGRAM_TEST("pointer-tests/pointerSub_i32_i16", pointerSubInt<int32_t, int16_t>) {
	REQUIRE(f(values, (int16_t) 0) == 1);
	REQUIRE(f(&values[1], (int16_t) 1) == 1);
	REQUIRE(f(&values[3], (int16_t) 3) == 1);
}

PROGRAM_TEST("pointer-tests/pointerSub_i32_i64", pointerSubInt<int32_t, int64_t>) {
	REQUIRE(f(values, (int64_t) 0) == 1);
	REQUIRE(f(&values[1], (int64_t) 1) == 1);
	REQUIRE(f(&values[3], (int64_t) 3) == 1);
}

// An unsigned offset steps back like a raw pointer: `p - 2u` is `p - 2`, not `p + (2^32 - 2)`.
PROGRAM_TEST("pointer-tests/pointerSubOffset_ui32", pointerSubOffset<uint32_t>) {
	REQUIRE(f(&values[3], (uint32_t) 3) == values);
	REQUIRE(f(&values[3], (uint32_t) 1) == &values[2]);
}

PROGRAM_TEST("pointer-tests/pointerSub_i32_ui16", pointerSubInt<int32_t, uint16_t>) {
	REQUIRE(f(values, (uint16_t) 0) == 1);
	REQUIRE(f(&values[1], (uint16_t) 1) == 1);
	REQUIRE(f(&values[3], (uint16_t) 3) == 1);
}

PROGRAM_TEST("pointer-tests/pointerSub_i32_ui32", pointerSubInt<int32_t, uint32_t>) {
	REQUIRE(f(values, (uint32_t) 0) == 1);
	REQUIRE(f(&values[1], (uint32_t) 1) == 1);
	REQUIRE(f(&values[3], (uint32_t) 3) == 1);
}

PROGRAM_TEST("pointer-tests/pointerSub_i64_ui32", pointerSubInt<int64_t, uint32_t>) {
	int64_t data[] = {1000, 2000, 3000, 4000, 5000};
	REQUIRE(f(data, (uint32_t) 0) == 1000);
	REQUIRE(f(&data[1], (uint32_t) 1) == 1000);
	REQUIRE(f(&data[4], (uint32_t) 4) == 1000);
}

PROGRAM_TEST("pointer-tests/pointerSub_i32_ui64", pointerSubInt<int32_t, uint64_t>) {
	REQUIRE(f(values, (uint64_t) 0) == 1);
	REQUIRE(f(&values[1], (uint64_t) 1) == 1);
	REQUIRE(f(&values[3], (uint64_t) 3) == 1);
}

// constant pointer arithmetic for different element types
PROGRAM_TEST("pointer-tests/pointerAddConst_i8", pointerAddConstInt<int8_t>) {
	int8_t data[] = {10, 20, 30, 40, 50};
	REQUIRE(f(data) == 30);
	REQUIRE(f(&data[1]) == 40);
}

PROGRAM_TEST("pointer-tests/pointerAddConst_i16", pointerAddConstInt<int16_t>) {
	int16_t data[] = {100, 200, 300, 400, 500};
	REQUIRE(f(data) == 300);
	REQUIRE(f(&data[1]) == 400);
}

PROGRAM_TEST("pointer-tests/pointerAddConst_i64", pointerAddConstInt<int64_t>) {
	int64_t data[] = {1000, 2000, 3000, 4000, 5000};
	REQUIRE(f(data) == 3000);
	REQUIRE(f(&data[1]) == 4000);
}

PROGRAM_TEST("pointer-tests/pointerSubConst_i8", pointerSubConstInt<int8_t>) {
	int8_t data[] = {10, 20, 30, 40, 50};
	REQUIRE(f(&data[2]) == 10);
	REQUIRE(f(&data[3]) == 20);
}

PROGRAM_TEST("pointer-tests/pointerSubConst_i16", pointerSubConstInt<int16_t>) {
	int16_t data[] = {100, 200, 300, 400, 500};
	REQUIRE(f(&data[2]) == 100);
	REQUIRE(f(&data[3]) == 200);
}

PROGRAM_TEST("pointer-tests/pointerSubConst_i64", pointerSubConstInt<int64_t>) {
	int64_t data[] = {1000, 2000, 3000, 4000, 5000};
	REQUIRE(f(&data[2]) == 1000);
	REQUIRE(f(&data[3]) == 2000);
}

// compound assignment: += with different pointer element types
PROGRAM_TEST("pointer-tests/pointerPlusAssign_i32_i32", pointerPlusAssign<int32_t, int32_t>) {
	REQUIRE(f(values, (int32_t) 0) == 1);
	REQUIRE(f(values, (int32_t) 2) == 3);
	REQUIRE(f(values, (int32_t) 4) == 5);
}

PROGRAM_TEST("pointer-tests/pointerPlusAssign_i8_i32", pointerPlusAssign<int8_t, int32_t>) {
	int8_t data[] = {10, 20, 30, 40, 50};
	REQUIRE(f(data, (int32_t) 0) == 10);
	REQUIRE(f(data, (int32_t) 2) == 30);
	REQUIRE(f(data, (int32_t) 4) == 50);
}

PROGRAM_TEST("pointer-tests/pointerPlusAssign_i64_i32", pointerPlusAssign<int64_t, int32_t>) {
	int64_t data[] = {1000, 2000, 3000, 4000, 5000};
	REQUIRE(f(data, (int32_t) 0) == 1000);
	REQUIRE(f(data, (int32_t) 2) == 3000);
	REQUIRE(f(data, (int32_t) 4) == 5000);
}

// compound assignment: += with different offset integer types
PROGRAM_TEST("pointer-tests/pointerPlusAssign_i32_i8", pointerPlusAssign<int32_t, int8_t>) {
	REQUIRE(f(values, (int8_t) 0) == 1);
	REQUIRE(f(values, (int8_t) 2) == 3);
	REQUIRE(f(values, (int8_t) 4) == 5);
}

PROGRAM_TEST("pointer-tests/pointerPlusAssign_i32_i64", pointerPlusAssign<int32_t, int64_t>) {
	REQUIRE(f(values, (int64_t) 0) == 1);
	REQUIRE(f(values, (int64_t) 2) == 3);
	REQUIRE(f(values, (int64_t) 4) == 5);
}

// compound assignment: -= with different pointer element types
PROGRAM_TEST("pointer-tests/pointerMinusAssign_i32_i32", pointerMinusAssign<int32_t, int32_t>) {
	REQUIRE(f(values, (int32_t) 0) == 1);
	REQUIRE(f(&values[2], (int32_t) 2) == 1);
	REQUIRE(f(&values[4], (int32_t) 4) == 1);
}

PROGRAM_TEST("pointer-tests/pointerMinusAssign_i8_i32", pointerMinusAssign<int8_t, int32_t>) {
	int8_t data[] = {10, 20, 30, 40, 50};
	REQUIRE(f(data, (int32_t) 0) == 10);
	REQUIRE(f(&data[2], (int32_t) 2) == 10);
	REQUIRE(f(&data[4], (int32_t) 4) == 10);
}

PROGRAM_TEST("pointer-tests/pointerMinusAssign_i64_i32", pointerMinusAssign<int64_t, int32_t>) {
	int64_t data[] = {1000, 2000, 3000, 4000, 5000};
	REQUIRE(f(data, (int32_t) 0) == 1000);
	REQUIRE(f(&data[2], (int32_t) 2) == 1000);
	REQUIRE(f(&data[4], (int32_t) 4) == 1000);
}

// compound assignment: -= with different offset integer types
PROGRAM_TEST("pointer-tests/pointerMinusAssign_i32_i8", pointerMinusAssign<int32_t, int8_t>) {
	REQUIRE(f(values, (int8_t) 0) == 1);
	REQUIRE(f(&values[2], (int8_t) 2) == 1);
	REQUIRE(f(&values[4], (int8_t) 4) == 1);
}

PROGRAM_TEST("pointer-tests/pointerMinusAssign_i32_i64", pointerMinusAssign<int32_t, int64_t>) {
	REQUIRE(f(values, (int64_t) 0) == 1);
	REQUIRE(f(&values[2], (int64_t) 2) == 1);
	REQUIRE(f(&values[4], (int64_t) 4) == 1);
}

PROGRAM_TEST("pointer-tests/pointerMinusAssign_i32_ui32", pointerMinusAssign<int32_t, uint32_t>) {
	REQUIRE(f(values, (uint32_t) 0) == 1);
	REQUIRE(f(&values[2], (uint32_t) 2) == 1);
	REQUIRE(f(&values[4], (uint32_t) 4) == 1);
}

// pre-increment operator ++ for different pointer element types
PROGRAM_TEST("pointer-tests/pointerPreIncrement_i8", pointerPreIncrement<int8_t>) {
	int8_t data[] = {10, 20, 30, 40, 50};
	REQUIRE(f(data) == 20);
	REQUIRE(f(&data[1]) == 30);
	REQUIRE(f(&data[3]) == 50);
}

PROGRAM_TEST("pointer-tests/pointerPreIncrement_i32", pointerPreIncrement<int32_t>) {
	REQUIRE(f(values) == 2);
	REQUIRE(f(&values[1]) == 3);
	REQUIRE(f(&values[3]) == 5);
}

PROGRAM_TEST("pointer-tests/pointerPreIncrement_i64", pointerPreIncrement<int64_t>) {
	int64_t data[] = {1000, 2000, 3000, 4000, 5000};
	REQUIRE(f(data) == 2000);
	REQUIRE(f(&data[1]) == 3000);
	REQUIRE(f(&data[3]) == 5000);
}

PROGRAM_TEST("pointer-tests/pointerAddNegativeOffset", pointerAddNegativeOffset) {
	// values = {1, 2, 3, 4, 5, 6, 7, 8, 9}
	// &values[3] - 1 should point to values[2] = 3
	REQUIRE(f(&values[3], (int32_t) 1) == 3);
	REQUIRE(f(&values[5], (int32_t) 2) == 4);
	REQUIRE(f(&values[4], (int32_t) 4) == 1);
}

PROGRAM_TEST("pointer-tests/pointerLessThanAfterAdd", pointerLessThanAfterAdd) {
	// base < base + positive_offset should be true
	REQUIRE(f(values, (int32_t) 1) == true);
	REQUIRE(f(values, (int32_t) 5) == true);
}

PROGRAM_TEST("pointer-tests/pointerGreaterThanAfterAdd", pointerGreaterThanAfterAdd) {
	// base + positive_offset > base should be true
	REQUIRE(f(values, (int32_t) 1) == true);
	REQUIRE(f(values, (int32_t) 3) == true);
}

PROGRAM_TEST("pointer-tests/pointerRoundTrip", pointerRoundTrip) {
	// ptr + offset - offset should give back ptr
	REQUIRE(f(values, (int32_t) 3) == 1);
	REQUIRE(f(&values[2], (int32_t) 2) == 3);
	REQUIRE(f(&values[4], (int32_t) 0) == 5);
}

PROGRAM_TEST("pointer-tests/pointerMultiStep", pointerMultiStep) {
	// ptr + 1 + 1 + 1 = ptr + 3
	REQUIRE(f(values) == 4);     // values[3] = 4
	REQUIRE(f(&values[1]) == 5); // values[4] = 5
	REQUIRE(f(&values[5]) == 9); // values[8] = 9
}

PROGRAM_TEST("pointer-tests/constPointerAddStatic-gh_#502", constPointerAddStatic) {
	REQUIRE(f(values) == 2 + 3 + 4);
}

PROGRAM_TEST("pointer-tests/constPointerAddInt-gh_#502", constPointerAddInt) {
	REQUIRE(f(values) == 3);
}

PROGRAM_TEST("pointer-tests/constPointerSubInt-gh_#502", constPointerSubInt) {
	REQUIRE(f(&values[3]) == 2);
}

PROGRAM_TEST("pointer-tests/rvaluePointerAdd-gh_#502", rvaluePointerAdd) {
	REQUIRE(f(values) == 4);
}

PROGRAM_TEST("pointer-tests/offsetPlusPointer", offsetPlusPointer) {
	REQUIRE(f(values) == 3);
}

PROGRAM_TEST("pointer-tests/pointerDifference", pointerDifference) {
	REQUIRE(f(values, &values[7]) == 7);
	REQUIRE(f(&values[7], values) == -7);
}

PROGRAM_TEST("pointer-tests/pointerPostIncrement", pointerPostIncrement) {
	REQUIRE(f(values) == 12);
}

PROGRAM_TEST("pointer-tests/pointerPostDecrement", pointerPostDecrement) {
	REQUIRE(f(&values[4]) == 53);
}

PROGRAM_TEST("pointer-tests/negativeIndex", negativeIndex) {
	REQUIRE(f(&values[4], (int8_t) -2) == 3);
	REQUIRE(f(&values[4], (int8_t) 3) == 8);
}

PROGRAM_TEST("pointer-tests/storeMaxViaTernary-gh_#95", storeMaxViaTernary) {
	int32_t a = 100;
	int32_t b = 5;
	f(&a, &b);
	REQUIRE(a == 100); // max(100, 5), "greater" arm taken
	a = 5;
	b = 100;
	f(&a, &b);
	REQUIRE(a == 100); // max(5, 100), "lesser" arm taken -- previously miscompiled to 5
}

// Issue #517: folded offsets and pointer arithmetic without copies.
PROGRAM_TEST("pointer-tests/pointerAddZero", pointerAddZero) {
	REQUIRE(f(&values[3]) == 4);
}

PROGRAM_TEST("pointer-tests/derefPointerTemporary", derefPointerTemporary) {
	REQUIRE(f(values) == 3);
}

PROGRAM_TEST("pointer-tests/pointerSubUnsignedConst", pointerSubUnsignedConst) {
	REQUIRE(f(&values[4]) == 3);
}

PROGRAM_TEST("pointer-tests/bytePointerIndexSizeT", bytePointerIndexSizeT) {
	int8_t data[] = {10, 20, 30, 40};
	REQUIRE(f(data, (size_t) 0) == 10);
	REQUIRE(f(data, (size_t) 3) == 40);
}

PROGRAM_TEST("pointer-tests/staticOffsetLoop", staticOffsetLoop) {
	REQUIRE(f(&values[1]) == 2 + 3 + 4);
}

PROGRAM_TEST("pointer-tests/getSecondField", getSecondField) {
	TwoFieldStruct s {7, 11};
	REQUIRE(f(&s) == 11);
}

PROGRAM_TEST("pointer-tests/storeThroughStaleReference", storeThroughStaleReference) {
	int32_t data[] = {0, 0, 0};
	f(data, 5);
	REQUIRE(data[0] == 5);
	REQUIRE(data[1] == 6);
	REQUIRE(data[2] == 0);
}

PROGRAM_TEST("pointer-tests/assignToZeroOffset", assignToZeroOffset) {
	REQUIRE(f(&values[2]) == 34);
}

PROGRAM_TEST("pointer-tests/moveThenReassign", moveThenReassign) {
	REQUIRE(f(&values[2]) == 34);
}

PROGRAM_TEST("pointer-tests/addToAllInLoop", addToAllInLoop) {
	int32_t data[] = {1, 2, 3, 4};
	f(data, 3, 10);
	REQUIRE(data[0] == 11);
	REQUIRE(data[1] == 12);
	REQUIRE(data[2] == 13);
	REQUIRE(data[3] == 4);
}

PROGRAM_TEST("pointer-tests/getField", getField) {
	FieldStruct object {21};
	REQUIRE(f(&object) == 42);
}

PROGRAM_TEST("pointer-tests/setFieldConst", setFieldConst) {
	FieldStruct object {};
	f(&object);
	REQUIRE(object.x == 42);
}

PROGRAM_TEST("pointer-tests/setFieldIndirect", setFieldIndirect) {
	FieldStruct object {};
	f(&object, 7);
	REQUIRE(object.x == 7);
}

PROGRAM_TEST("pointer-tests/customPointerAdd", customPointerAdd) {
	CustomClass objects[3];
	REQUIRE(f(objects, 0) == objects);
	REQUIRE(f(objects, 2) == &objects[2]);
	REQUIRE(f(&objects[2], -1) == &objects[1]);
}

PROGRAM_TEST("pointer-tests/ptrAssignment", ptrAssignment) {
	int32_t a = 40, b = 2;
	REQUIRE(f(&a, &b) == 42);
}

PROGRAM_TEST("pointer-tests/load", load) {
	REQUIRE(f(values, 0) == 1);
	REQUIRE(f(values, 4) == 5);
}

PROGRAM_TEST("pointer-tests/loadConst", loadConst) {
	globalPtr = 42;
	REQUIRE(f() == 42);
	globalPtr = -1;
	REQUIRE(f() == -1);
}

PROGRAM_TEST("pointer-tests/castVoidPtr", castVoidPtr) {
	REQUIRE(f(&values[2]) == 3);
}

PROGRAM_TEST("pointer-tests/isNullptr_i8", isNullptr<int8_t>) {
	int8_t value = 0;
	REQUIRE(f(nullptr) == true);
	REQUIRE(f(&value) == false);
}

PROGRAM_TEST("pointer-tests/ptrEquals_i8", ptrEquals<int8_t>) {
	int8_t data[2] = {};
	REQUIRE(f(&data[0], &data[0]) == true);
	REQUIRE(f(&data[0], &data[1]) == false);
	REQUIRE(f(&data[1], &data[0]) == false);
}

PROGRAM_TEST("pointer-tests/ptrNotEquals_i8", ptrNotEquals<int8_t>) {
	int8_t data[2] = {};
	REQUIRE(f(&data[0], &data[0]) == false);
	REQUIRE(f(&data[0], &data[1]) == true);
	REQUIRE(f(&data[1], &data[0]) == true);
}

PROGRAM_TEST("pointer-tests/ptrLessThan_i8", ptrLessThan<int8_t>) {
	int8_t data[2] = {};
	REQUIRE(f(&data[0], &data[0]) == false);
	REQUIRE(f(&data[0], &data[1]) == true);
	REQUIRE(f(&data[1], &data[0]) == false);
}

PROGRAM_TEST("pointer-tests/ptrLessThanEquals_i8", ptrLessThanEquals<int8_t>) {
	int8_t data[2] = {};
	REQUIRE(f(&data[0], &data[0]) == true);
	REQUIRE(f(&data[0], &data[1]) == true);
	REQUIRE(f(&data[1], &data[0]) == false);
}

PROGRAM_TEST("pointer-tests/ptrGreaterThan_i8", ptrGreaterThan<int8_t>) {
	int8_t data[2] = {};
	REQUIRE(f(&data[0], &data[0]) == false);
	REQUIRE(f(&data[0], &data[1]) == false);
	REQUIRE(f(&data[1], &data[0]) == true);
}

PROGRAM_TEST("pointer-tests/ptrGreaterThanEquals_i8", ptrGreaterThanEquals<int8_t>) {
	int8_t data[2] = {};
	REQUIRE(f(&data[0], &data[0]) == true);
	REQUIRE(f(&data[0], &data[1]) == false);
	REQUIRE(f(&data[1], &data[0]) == true);
}

PROGRAM_TEST("pointer-tests/castPtrAndGetValue_i8", castPtrAndGetValue<int8_t, int16_t>) {
	alignas(int16_t) int8_t data[] = {0x11, 0x11};
	REQUIRE(f(data) == 0x1111);
}

PROGRAM_TEST("pointer-tests/sumArray", sumArray) {
	REQUIRE(f(values, 0) == 0);
	REQUIRE(f(values, 9) == 45);
}

PROGRAM_TEST("pointer-tests/addArray_i8", addArray<int8_t>) {
	int8_t left[] = {1, 2, 3}, right[] = {10, 127, -3};
	f(left, right, 2);
	REQUIRE(left[0] == 11);
	REQUIRE(left[1] == int8_t(-127));
	REQUIRE(left[2] == 3);
}

PROGRAM_TEST("pointer-tests/callMemcpy", callMemcpy) {
	// copies nothing
	int32_t source = 1, target = 2;
	f(&source, &target);
	REQUIRE(target == 2);
}

PROGRAM_TEST("pointer-tests/passCustomClass", passCustomClass) {
	CustomClass object;
	object.x = 42;
	REQUIRE(f(&object) == 42);
}

PROGRAM_TEST("pointer-tests/castCustomClass", castCustomClass) {
	CustomClass object;
	object.x = 42;
	REQUIRE(f(&object) == 42);
}

PROGRAM_TEST("pointer-tests/specializeType", specializeType) {
	CustomStruct2 object {42};
	REQUIRE(f(&object) == 42);
}

PROGRAM_TEST("pointer-tests/useWrapper", useWrapper) {
	CustomStruct2 a {40}, b {2};
	REQUIRE(f(&a, &b) == 42);
}

PROGRAM_TEST("pointer-tests/isNullptr_i32", isNullptr<int32_t>) {
	REQUIRE(f(nullptr) == true);
	REQUIRE(f(values) == false);
}

PROGRAM_TEST("pointer-tests/isNotNullptr_i32", isNotNullptr<int32_t>) {
	REQUIRE(f(nullptr) == false);
	REQUIRE(f(values) == true);
}

PROGRAM_TEST("pointer-tests/ptrEquals_i32", ptrEquals<int32_t>) {
	REQUIRE(f(&values[0], &values[0]) == true);
	REQUIRE(f(&values[0], &values[1]) == false);
	REQUIRE(f(&values[1], &values[0]) == false);
}

PROGRAM_TEST("pointer-tests/ptrNotEquals_i32", ptrNotEquals<int32_t>) {
	REQUIRE(f(&values[0], &values[0]) == false);
	REQUIRE(f(&values[0], &values[1]) == true);
	REQUIRE(f(&values[1], &values[0]) == true);
}

PROGRAM_TEST("pointer-tests/ptrLessThan_i32", ptrLessThan<int32_t>) {
	REQUIRE(f(&values[0], &values[0]) == false);
	REQUIRE(f(&values[0], &values[1]) == true);
	REQUIRE(f(&values[1], &values[0]) == false);
}

PROGRAM_TEST("pointer-tests/ptrLessThanEquals_i32", ptrLessThanEquals<int32_t>) {
	REQUIRE(f(&values[0], &values[0]) == true);
	REQUIRE(f(&values[0], &values[1]) == true);
	REQUIRE(f(&values[1], &values[0]) == false);
}

PROGRAM_TEST("pointer-tests/ptrGreaterThan_i32", ptrGreaterThan<int32_t>) {
	REQUIRE(f(&values[0], &values[0]) == false);
	REQUIRE(f(&values[0], &values[1]) == false);
	REQUIRE(f(&values[1], &values[0]) == true);
}

PROGRAM_TEST("pointer-tests/ptrGreaterThanEquals_i32", ptrGreaterThanEquals<int32_t>) {
	REQUIRE(f(&values[0], &values[0]) == true);
	REQUIRE(f(&values[0], &values[1]) == false);
	REQUIRE(f(&values[1], &values[0]) == true);
}

PROGRAM_TEST("pointer-tests/castPtrAndGetValue_void_i32", castPtrAndGetValue<void, int32_t>) {
	REQUIRE(f(&values[2]) == 3);
}

PROGRAM_TEST("pointer-tests/copyWithin_bool", copyWithin<bool>) {
	bool flags[] = {false, true};
	f(flags, 0, 1);
	REQUIRE(flags[0]);
}

PROGRAM_TEST("pointer-tests/copyWithin_double", copyWithin<double>) {
	double doubles[] = {0.0, 2.5, 3.5};
	f(doubles, 0, 2);
	REQUIRE(doubles[0] == 3.5);
}

PROGRAM_TEST("pointer-tests/copyElement", copyElement<int64_t, int32_t>) {
	const int32_t source[] = {-1, -2};
	int64_t wide[] = {0, 0};
	f(wide, source, 1);
	REQUIRE(wide[0] == 0);
	REQUIRE(wide[1] == -2);
}

#ifdef ENABLE_TRACING
TEST_CASE("Pointer programs without static constant folding", "[program]") {
	checkProgramsWith("pointer-tests",
	                  [](engine::Options& options) { options.setOption("engine.foldStaticConstants", false); });
}
#endif

} // namespace nautilus::engine
