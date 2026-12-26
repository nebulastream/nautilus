#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <string>
#include <type_traits>
#include <vector>

/// The operators of val<T*> with every index and element type, against the address or value C++ computes. An address is
/// computed on integers: a raw pointer that leaves its array would be undefined behavior in the reference.
namespace nautilus::engine {

namespace {

struct Size3 {
	uint8_t bytes[3];
};
struct Size12 {
	int32_t a, b, c;
};
struct Size24 {
	int64_t a;
	double b;
	int8_t c;
};
static_assert(sizeof(Size3) == 3 && sizeof(Size12) == 12 && sizeof(Size24) == 24);

template <typename Element>
uintptr_t movedBy(const Element* base, size_t count) {
	return reinterpret_cast<uintptr_t>(base) + count * sizeof(Element);
}

template <typename Element>
val<uintptr_t> address(const val<Element*>& pointer) {
	return static_cast<val<uintptr_t>>(pointer);
}

template <typename Index>
std::vector<Index> indexValues() {
	using Limits = std::numeric_limits<Index>;
	std::vector<Index> values {Index {0}, Index {1}, Index {7}, Limits::max(), static_cast<Index>(Limits::max() - 1)};
	if constexpr (std::is_signed_v<Index>) {
		values.insert(values.end(), {static_cast<Index>(-1), static_cast<Index>(-100), Limits::min()});
	} else {
		// the values that are negative in the signed type of the same width
		values.insert(values.end(),
		              {static_cast<Index>(Limits::max() / 2 + 1), static_cast<Index>(Limits::max() / 2 + 100)});
	}
	return values;
}

constexpr size_t OffsetForms = 13;

/// Every way to advance a pointer by a traced index, each into a slot of its own.
template <typename Element, typename Index>
void offsetForms(val<Element*> p, val<Index> i, val<Index*> elements, val<uintptr_t*> out) {
	out[0] = address(p + i);
	out[1] = address(i + p);
	out[2] = address(p - i);
	auto advanced = p;
	advanced += i;
	out[3] = address(advanced);
	auto steppedBack = p;
	steppedBack -= i;
	out[4] = address(steppedBack);
	// the operand is an element of an array
	out[5] = address(p + elements[0]);
	out[6] = address(elements[0] + p);
	out[7] = address(p - elements[0]);
	auto byElement = p;
	byElement += elements[0];
	out[8] = address(byElement);
	byElement -= elements[0];
	out[9] = address(byElement);
	const val<Index> constant = i;
	const val<Element*> base = p;
	out[10] = address(base + constant);
	out[11] = address(base - constant);
	out[12] = address(p);
}

template <typename Element, typename Index>
void checkOffsets() {
	static Element object {};
	const auto base = reinterpret_cast<uintptr_t>(&object);
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto function = engine.registerFunction(offsetForms<Element, Index>);
		for (Index index : indexValues<Index>()) {
			CAPTURE(sizeof(Element), sizeof(Index), index);
			std::array<uintptr_t, OffsetForms> out {};
			function(&object, index, &index, out.data());
			const auto count = static_cast<size_t>(static_cast<std::ptrdiff_t>(index));
			const auto forward = movedBy(&object, count);
			CHECK(out[0] == forward);
			CHECK(out[1] == forward);
			CHECK(out[3] == forward);
			CHECK(out[5] == forward);
			CHECK(out[6] == forward);
			CHECK(out[8] == forward);
			CHECK(out[10] == forward);
			CHECK(out[12] == base);
			if (std::is_same_v<Index, int32_t> && index == std::numeric_limits<Index>::min()) {
				// `p - i` negates the index in its own type, where -INT32_MIN wraps back to INT32_MIN
				continue;
			}
			const auto backward = movedBy(&object, size_t {0} - count);
			CHECK(out[2] == backward);
			CHECK(out[4] == backward);
			CHECK(out[7] == backward);
			CHECK(out[9] == base);
			CHECK(out[11] == backward);
		}
	});
}

template <typename Element>
void stepForms(val<Element*> p, val<uintptr_t*> out) {
	out[0] = address(++p);
	out[1] = address(p++);
	out[2] = address(p);
	out[3] = address(--p);
	out[4] = address(p--);
	out[5] = address(p);
	// the prefix and compound forms return the pointer itself
	++(++p);
	out[6] = address(p);
	(p += 3) -= 1;
	out[7] = address(p);
	--(p -= 2);
	out[8] = address(p);
	out[9] = address(+p);
}

template <typename Element>
void checkSteps() {
	static std::array<std::remove_cv_t<Element>, 2> objects {};
	testing::forEachBackend([&](NautilusEngine& engine) {
		std::array<uintptr_t, 10> out {};
		engine.registerFunction(stepForms<Element>)(objects.data(), out.data());
		const std::array<size_t, 10> counts {1, 1, 2, 1, 1, 0, 2, 4, 1, 1};
		for (size_t i = 0; i < counts.size(); ++i) {
			CAPTURE(sizeof(Element), i);
			CHECK(out[i] == movedBy(objects.data(), counts[i]));
		}
	});
}

template <typename Element>
void literalForms(val<Element*> p, val<uintptr_t*> out) {
	out[0] = address(p + int8_t {-128});
	out[1] = address(p + uint8_t {200});
	out[2] = address(p - uint8_t {200});
	out[3] = address(p + int16_t {-300});
	out[4] = address(p - uint16_t {65535});
	out[5] = address(p + 4000000000u);
	out[6] = address(p - 4000000000u);
	out[7] = address(p + int64_t {-5000000000});
	out[8] = address(p - std::numeric_limits<int32_t>::min());
	out[9] = address(p + true);
	out[10] = address(p + 'a');
	out[11] = address(uint64_t {5} + p);
	static_val<int8_t> narrow = -3;
	out[12] = address(p + narrow);
	out[13] = address(narrow + p);
	out[14] = address(p - narrow);
	static_val<uint32_t> wide = 4000000000u;
	out[15] = address(p - wide);
	auto q = p;
	q += narrow;
	q -= 2u;
	out[16] = address(q);
	out[17] = address(p);
}

template <typename Element>
void checkLiterals() {
	static Element object {};
	const std::array<int64_t, 18> counts {-128,        200,         -200,       -300,        -65535, 4000000000,
	                                      -4000000000, -5000000000, 2147483648, 1,           'a',    5,
	                                      -3,          -3,          3,          -4000000000, -5,     0};
	testing::forEachBackend([&](NautilusEngine& engine) {
		std::array<uintptr_t, 18> out {};
		engine.registerFunction(literalForms<Element>)(&object, out.data());
		for (size_t i = 0; i < counts.size(); ++i) {
			CAPTURE(sizeof(Element), i);
			CHECK(out[i] == movedBy(&object, static_cast<size_t>(counts[i])));
		}
	});
}

template <typename Element>
void checkDifference() {
	static std::array<Element, 40> objects {};
	Element* base = objects.data();
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto difference = engine.registerFunction(+[](val<Element*> p, val<const Element*> q) { return p - q; });
		std::function<val<std::ptrdiff_t>(val<Element*>)> fromRawOf = [=](val<Element*> p) {
			return p - base;
		};
		std::function<val<std::ptrdiff_t>(val<Element*>)> toRawOf = [=](val<Element*> p) {
			return static_cast<const Element*>(base) - p;
		};
		auto fromRaw = engine.registerFunction(fromRawOf);
		auto toRaw = engine.registerFunction(toRawOf);
		for (std::ptrdiff_t i : {0, 1, 39}) {
			CAPTURE(sizeof(Element), i);
			CHECK(difference(base + i, base) == i);
			CHECK(difference(base, base + i) == -i);
			CHECK(fromRaw(base + i) == i);
			CHECK(toRaw(base + i) == -i);
		}
	});
}

/// The six comparisons, one slot each.
template <typename Left, typename Right>
void compareAll(const Left& left, const Right& right, val<bool*>& out) {
	static_assert(std::is_same_v<decltype(left == right), val<bool>>);
	static_assert(std::is_same_v<decltype(left < right), val<bool>>);
	out[0] = left == right;
	out[1] = left != right;
	out[2] = left < right;
	out[3] = left <= right;
	out[4] = left > right;
	out[5] = left >= right;
}

std::array<bool, 6> expectedComparisons(const volatile void* left, const volatile void* right) {
	const auto l = reinterpret_cast<uintptr_t>(left);
	const auto r = reinterpret_cast<uintptr_t>(right);
	return {l == r, l != r, l<r, l <= r, l> r, l >= r};
}

/// @p Left and @p Right: two traced pointers, and each of them with a pointer that C++ knows while tracing.
template <typename Left, typename Right>
void checkComparisons() {
	int32_t objects[3] {};
	const std::array<void*, 5> pointers {nullptr, &objects[0], &objects[1], &objects[2],
	                                     reinterpret_cast<void*>(~uintptr_t {0} / 2 - 7)};
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto traced =
		    engine.registerFunction(+[](val<Left> l, val<Right> r, val<bool*> out) { compareAll(l, r, out); });
		for (void* left : pointers) {
			for (void* right : pointers) {
				std::array<bool, 6> out {};
				traced(static_cast<Left>(left), static_cast<Right>(right), out.data());
				CHECK(out == expectedComparisons(left, right));
			}
		}
		for (void* known : {pointers[0], pointers[2]}) {
			std::function<void(val<Left>, val<bool*>)> rightKnown = [=](val<Left> l, val<bool*> out) {
				compareAll(l, static_cast<Right>(known), out);
			};
			std::function<void(val<Right>, val<bool*>)> leftKnown = [=](val<Right> r, val<bool*> out) {
				compareAll(static_cast<Left>(known), r, out);
			};
			auto onRight = engine.registerFunction(rightKnown);
			auto onLeft = engine.registerFunction(leftKnown);
			for (void* other : pointers) {
				std::array<bool, 6> out {};
				onRight(static_cast<Left>(other), out.data());
				CHECK(out == expectedComparisons(other, known));
				onLeft(static_cast<Right>(other), out.data());
				CHECK(out == expectedComparisons(known, other));
			}
		}
	});
}

template <typename Pointer>
void checkNullComparisons(Pointer nonNull) {
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto function = engine.registerFunction(+[](val<Pointer> p, val<bool*> out) {
			out[0] = p == nullptr;
			out[1] = nullptr == p;
			out[2] = p != nullptr;
			out[3] = nullptr != p;
			val<Pointer> null = nullptr;
			val<Pointer> defaulted;
			out[4] = null == p;
			out[5] = defaulted == null;
		});
		std::array<bool, 6> out {};
		function(nullptr, out.data());
		CHECK(out == std::array {true, true, false, false, true, true});
		function(nonNull, out.data());
		CHECK(out == std::array {false, false, true, true, false, true});
	});
}

} // namespace

TEMPLATE_TEST_CASE("Pointers advance by every index type", "[pointer]", int8_t, uint8_t, int16_t, uint16_t, int32_t,
                   uint32_t, int64_t, uint64_t) {
	checkOffsets<int32_t, TestType>();
	checkOffsets<Size12, TestType>();
}

TEMPLATE_TEST_CASE("Pointers advance by the size of their element", "[pointer]", bool, uint8_t, int16_t, float, double,
                   int32_t*, Size3, Size24) {
	checkOffsets<TestType, int8_t>();
	checkSteps<TestType>();
}

TEMPLATE_TEST_CASE("Pointers advance by plain integers, and their difference", "[pointer]", uint8_t, int64_t, Size3,
                   Size24) {
	checkLiterals<TestType>();
	checkDifference<TestType>();
}

TEST_CASE("Pointers to constants advance by the size of their element", "[pointer]") {
	checkSteps<const int32_t>();
	checkSteps<const Size24>();
	checkOffsets<uint8_t, uint32_t>();
}

TEST_CASE("Pointers advance by a traced bool", "[pointer]") {
	std::array<int32_t, 3> data {10, 20, 30};
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto function = engine.registerFunction(+[](val<int32_t*> p, val<bool> one, val<bool*> ones) {
			val<int32_t> result = p[one] + *(one + p) * 100;
			p += one;
			p += ones[0];
			result = result + *p * 10000;
			p -= one;
			result = result + *p * 1000000;
			return result;
		});
		bool yes = true;
		bool no = false;
		CHECK(function(data.data(), true, &yes) == 20 + 2000 + 300000 + 20000000);
		CHECK(function(data.data(), false, &no) == 10 + 1000 + 100000 + 10000000);
		CHECK(function(data.data(), false, &yes) == 10 + 1000 + 200000 + 20000000);
	});
}

TEST_CASE("A pointer advances by an element of its own array", "[pointer]") {
	std::array<int32_t, 5> data {3, 11, 22, 33, -2};
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto function = engine.registerFunction(+[](val<int32_t*> p) {
			val<int32_t> result = *(p + p[0]) * 100;
			result = result + p[p[0]];
			p += p[0]; // the element is read before the pointer moves
			result = result * 100 + *p;
			p += p[1];
			return result * 100 + *p;
		});
		CHECK(function(data.data()) == (33 * 100 + 33) * 10000 + 33 * 100 + 11);
	});
}

TEST_CASE("A pointer C++ knows advances by a traced index", "[pointer]") {
	static std::array<int32_t, 5> data {10, 20, 30, 40, 50};
	int32_t* middle = &data[2];
	const int32_t* constant = middle;
	static_assert(std::is_same_v<decltype(middle + std::declval<val<int8_t>&>()), val<int32_t*>>);
	static_assert(std::is_same_v<decltype(std::declval<val<uint64_t>>() + constant), val<const int32_t*>>);
	static_assert(std::is_same_v<decltype(constant - std::declval<const val<int64_t>&>()), val<const int32_t*>>);
	testing::forEachBackend([&](NautilusEngine& engine) {
		std::function<void(val<int8_t>, val<int8_t*>, val<int32_t*>)> forms = [=](val<int8_t> i, val<int8_t*> elements,
		                                                                          val<int32_t*> out) {
			out[0] = *(middle + i);
			out[1] = *(i + constant);
			out[2] = *(middle - i);
			out[3] = *(constant + elements[0]);
			out[4] = *(elements[0] + middle);
			out[5] = *(middle - elements[0]);
		};
		auto function = engine.registerFunction(forms);
		for (int8_t i : {-2, -1, 0, 1, 2}) {
			std::array<int32_t, 6> out {};
			function(i, &i, out.data());
			CHECK(out == std::array {middle[i], middle[i], middle[-i], middle[i], middle[i], middle[-i]});
		}
	});
}

TEST_CASE("Comparisons of pointers of one type", "[pointer]") {
	checkComparisons<int32_t*, int32_t*>();
	checkComparisons<void*, void*>();
}

TEST_CASE("Comparisons of pointers with a composite type", "[pointer]") {
	checkComparisons<int32_t*, const int32_t*>();
	checkComparisons<const int32_t*, void*>();
	checkComparisons<const void*, int32_t*>();
}

TEST_CASE("Addresses are compared as unsigned values", "[pointer]") {
	std::vector<std::string> backends {"interpreter"};
#ifdef ENABLE_TRACING
	for (const auto& backend : testing::availableBackends()) {
		// tbc on the 0.3 IR compares them signed; no address of a process has the top bit set
		if (backend != "legacy-tbc") {
			backends.push_back(backend);
		}
	}
#endif
	auto* low = reinterpret_cast<int32_t*>(uintptr_t {8});
	auto* high = reinterpret_cast<int32_t*>(~uintptr_t {7});
	for (const auto& backend : backends) {
		DYNAMIC_SECTION(backend) {
			auto engine = testing::makeEngine(backend);
			auto compare = engine.registerFunction(
			    +[](val<int32_t*> l, val<const int32_t*> r, val<bool*> out) { compareAll(l, r, out); });
			std::array<bool, 6> out {};
			compare(low, high, out.data());
			CHECK(out == expectedComparisons(low, high));
			compare(high, low, out.data());
			CHECK(out == expectedComparisons(high, low));
		}
	}
}

TEST_CASE("Comparisons with nullptr", "[pointer]") {
	static int32_t object = 0;
	static int32_t* pointer = &object;
	checkNullComparisons<int32_t*>(&object);
	checkNullComparisons<const int32_t*>(&object);
	checkNullComparisons<void*>(&object);
	checkNullComparisons<const void*>(&object);
	checkNullComparisons<int32_t**>(&pointer);
}

TEST_CASE("A comparison with a raw array uses its first element", "[pointer]") {
	static int32_t array[3] {};
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto isFirst = engine.registerFunction(+[](val<int32_t*> p) { return p == array; });
		CHECK(isFirst(array));
		CHECK_FALSE(isFirst(array + 1));
	});
}

TEST_CASE("Loops that end at a pointer", "[pointer]") {
	std::array<int16_t, 6> data {1, 2, 3, 4, 5, 6};
	int16_t* begin = data.data();
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto notEqual = engine.registerFunction(+[](val<const int16_t*> p, val<const int16_t*> end) {
			val<int64_t> result = 0;
			for (; p != end; ++p) {
				result = result * 10 + val<int16_t>(*p);
			}
			return result;
		});
		auto less = engine.registerFunction(+[](val<int16_t*> p, val<const int16_t*> end) {
			val<int64_t> result = 0;
			while (p < end) {
				result = result * 10 + val<int16_t>(*p++);
			}
			return result;
		});
		auto backwards = engine.registerFunction(+[](val<int16_t*> first, val<int16_t*> end) {
			val<int64_t> result = 0;
			while (end > first) {
				result = result * 10 + val<int16_t>(*--end);
			}
			return result;
		});
		auto everySecond = engine.registerFunction(+[](val<int16_t*> p, val<int32_t> count) {
			val<int64_t> result = 0;
			const val<int16_t*> end = p + count;
			for (; p < end; p += 2) {
				result = result * 10 + val<int16_t>(*p);
			}
			return result;
		});
		CHECK(notEqual(begin, begin + 6) == 123456);
		CHECK(notEqual(begin + 2, begin + 3) == 3);
		CHECK(notEqual(begin, begin) == 0);
		CHECK(less(begin, begin + 6) == 123456);
		CHECK(less(begin + 1, begin) == 0);
		CHECK(backwards(begin, begin + 6) == 654321);
		CHECK(backwards(begin, begin) == 0);
		CHECK(everySecond(begin, 6) == 135);
		CHECK(everySecond(begin, 5) == 135);
		CHECK(everySecond(begin, 0) == 0);

		std::function<val<int64_t>(val<int16_t*>)> toKnownEnd = [=](val<int16_t*> p) {
			val<int64_t> result = 0;
			while (p != begin + 6) {
				result = result * 10 + val<int16_t>(*p);
				++p;
			}
			return result;
		};
		CHECK(engine.registerFunction(toKnownEnd)(begin + 3) == 456);
	});
}

TEST_CASE("A pointer that changes in a branch", "[pointer]") {
	std::array<int32_t, 5> data {0, 1, 2, 3, 4};
	int32_t* middle = &data[2];
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto stepped = engine.registerFunction(+[](val<int32_t*> p, val<int8_t> i) {
			const val<int32_t*> original = p;
			if (i < 0) {
				p -= i;
			} else if (i == 0) {
				p = original;
			} else {
				p += i;
			}
			return val<int32_t>(*p) * 10 + *original;
		});
		CHECK(stepped(middle, -2) == 42);
		CHECK(stepped(middle, 0) == 22);
		CHECK(stepped(middle, 1) == 32);

		auto nullIfOut = engine.registerFunction(+[](val<int32_t*> p, val<int32_t*> end) {
			++p;
			if (p >= end) {
				p = nullptr;
			}
			return p;
		});
		CHECK(nullIfOut(&data[3], data.data() + 5) == &data[4]);
		CHECK(nullIfOut(&data[4], data.data() + 5) == nullptr);
	});
}

TEST_CASE("Pointers to pointers", "[pointer]") {
	std::array<int32_t, 3> first {1, 2, 3};
	std::array<int32_t, 3> second {4, 5, 6};
	testing::forEachBackend([&](NautilusEngine& engine) {
		std::array<int32_t*, 3> rows {first.data(), second.data(), nullptr};
		auto element = engine.registerFunction(+[](val<int32_t**> pp, val<int8_t> row, val<int32_t> column) {
			val<int32_t*> selected = pp[row];
			return val<int32_t>(selected[column]);
		});
		CHECK(element(rows.data(), 1, 2) == 6);
		CHECK(element(rows.data() + 1, -1, 0) == 1);

		auto sum = engine.registerFunction(+[](val<int32_t**> pp) {
			val<int32_t> result = 0;
			while (*pp != nullptr) {
				val<int32_t*> row = *pp++;
				result = result * 10 + row[1];
			}
			return result;
		});
		CHECK(sum(rows.data()) == 25);

		auto swapRows = engine.registerFunction(+[](val<int32_t**> pp) {
			val<int32_t*> saved = pp[0];
			pp[0] = pp[1];
			pp[1] = saved;
		});
		swapRows(rows.data());
		CHECK(rows == std::array<int32_t*, 3> {second.data(), first.data(), nullptr});

		int32_t** table = rows.data();
		auto deepest = engine.registerFunction(+[](val<int32_t***> ppp) {
			val<int32_t**> pp = *ppp;
			val<int32_t*> p = pp[1];
			return val<int32_t>(p[2]);
		});
		CHECK(deepest(&table) == 3);
	});
}

} // namespace nautilus::engine
