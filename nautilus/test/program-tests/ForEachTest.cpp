// What `ForEach` of nautilus/control_flow.hpp computes, over a range and over iterators. How it is traced is in
// tracing-tests/ForEachTraceTest.cpp.
#include "ForEachFunctions.hpp"
#include "ProgramTest.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <cstdint>

namespace nautilus::engine {

using testing::Column;
using testing::List;
using testing::ListNode;

namespace {

val<int64_t> sumOfRange(val<int64_t*> data, val<int64_t> size) {
	val<int64_t> sum = 0;
	const Column column(data, size);
	ForEach(column, [&](const val<int64_t>& element) { sum = sum + element; });
	return sum;
}

val<int64_t> sumOfTemporaryRange(val<int64_t*> data, val<int64_t> size) {
	val<int64_t> sum = 0;
	ForEach(Column(data, size), [&](auto element) {
		element = element * 2; // a value of its own
		sum = sum + element;
	});
	return sum;
}

val<int64_t> digitsOfList(val<ListNode*> head) {
	val<int64_t> digits = 0;
	ForEach(List {head}, [&](val<ListNode*> node) { digits = digits * 10 + node.get(&ListNode::value); });
	return digits;
}

val<int64_t> breakAndContinue(val<int64_t*> data, val<int64_t> size, val<int64_t> limit) {
	val<int64_t> sum = 0;
	ForEach(Column(data, size), [&](val<int64_t> element) {
		If(element < 0, [&] { Continue(); }); // goes on with the next element
		If(element > limit, [&] { Break(); });
		sum = sum + element;
	});
	return sum;
}

val<int64_t> indexOf(val<int64_t*> data, val<int64_t> size, val<int64_t> wanted) {
	const Column column(data, size);
	ForEach(column.begin(), column.end(),
	        [&](const Column::Iterator& iterator) { If(*iterator == wanted, [&] { Return(iterator.position); }); });
	return -1;
}

val<int64_t> pairsWithSum(val<int64_t*> data, val<int64_t> size, val<int64_t> sum) {
	val<int64_t> pairs = 0;
	const Column column(data, size);
	ForEach(column.begin(), column.end(), [&](auto& first) {
		auto second = first;
		++second;
		// starts behind the element of the outer loop, and does not move that one
		ForEach(second, column.end(), [&](auto& other) { If(*first + *other == sum, [&] { pairs = pairs + 1; }); });
	});
	return pairs;
}

val<int64_t> everySecond(val<int64_t*> data, val<int64_t> size) {
	val<int64_t> sum = 0;
	const Column column(data, size);
	auto start = column.begin();
	ForEach(start, column.end(), [&](auto& iterator) {
		sum = sum + *iterator;
		++iterator; // the loop steps once more
	});
	return sum * 100 + start.position;
}

val<int64_t> nativeBranchInBody(val<int64_t*> data, val<int64_t> size) {
	val<int64_t> negative = 0;
	val<int64_t> other = 0;
	ForEach(Column(data, size), [&](val<int64_t> element) {
		if (element < 0) {
			negative = negative + 1;
		} else {
			other = other + 1;
		}
	});
	return negative * 100 + other;
}

val<int64_t> withAttributes(val<int64_t*> data, val<int64_t> size) {
	val<int64_t> sum = 0;
	const Column column(data, size);
	ForEach(column, [&](val<int64_t> element) { sum = sum + element; }, {.unroll = 2});
	ForEach(column.begin(), column.end(), [&](auto& iterator) { sum = sum + *iterator; },
	        {.vectorize = LoopAttributes::Vectorize::Disable});
	return sum;
}

std::array<int64_t, 6> numbers {4, -3, 7, 1, -5, 9};

} // namespace

PROGRAM_TEST("for-each-tests/sumOfRange", sumOfRange) {
	CHECK(f(numbers.data(), 6) == 13);
	CHECK(f(numbers.data(), 1) == 4);
	CHECK(f(numbers.data(), 0) == 0);
	CHECK(f(nullptr, 0) == 0);
}

PROGRAM_TEST("for-each-tests/sumOfTemporaryRange", sumOfTemporaryRange) {
	CHECK(f(numbers.data(), 6) == 26);
	CHECK(numbers[0] == 4);
}

PROGRAM_TEST("for-each-tests/digitsOfList", digitsOfList) {
	ListNode third {3, nullptr};
	ListNode second {2, &third};
	ListNode first {1, &second};
	CHECK(f(&first) == 123);
	CHECK(f(&third) == 3);
	CHECK(f(nullptr) == 0);
}

PROGRAM_TEST("for-each-tests/breakAndContinue", breakAndContinue) {
	CHECK(f(numbers.data(), 6, 100) == 21);
	CHECK(f(numbers.data(), 6, 8) == 12);
	CHECK(f(numbers.data(), 6, 0) == 0);
}

PROGRAM_TEST("for-each-tests/indexOf", indexOf) {
	CHECK(f(numbers.data(), 6, 4) == 0);
	CHECK(f(numbers.data(), 6, 9) == 5);
	CHECK(f(numbers.data(), 5, 9) == -1);
	CHECK(f(numbers.data(), 0, 4) == -1);
}

PROGRAM_TEST("for-each-tests/pairsWithSum", pairsWithSum) {
	CHECK(f(numbers.data(), 6, 4) == 2); // -3 + 7 and -5 + 9
	CHECK(f(numbers.data(), 6, 8) == 1); // 7 + 1, and not 4 with itself
	CHECK(f(numbers.data(), 1, 8) == 0);
}

PROGRAM_TEST("for-each-tests/everySecond", everySecond) {
	CHECK(f(numbers.data(), 6) == 600); // 4 + 7 - 5, and `start` is where it was
}

PROGRAM_TEST("for-each-tests/nativeBranchInBody", nativeBranchInBody) {
	CHECK(f(numbers.data(), 6) == 204);
	CHECK(f(numbers.data(), 0) == 0);
}

PROGRAM_TEST("for-each-tests/withAttributes", withAttributes) {
	CHECK(f(numbers.data(), 6) == 26);
	CHECK(f(numbers.data(), 0) == 0);
}

} // namespace nautilus::engine
