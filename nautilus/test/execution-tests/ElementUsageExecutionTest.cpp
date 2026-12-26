#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/function.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_ptr.hpp"
#ifdef ENABLE_TRACING
#include "nautilus/CompilableFunction.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#endif
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <functional>
#include <limits>
#include <list>
#include <string>
#include <type_traits>
#include <utility>

/// Elements (`p[i]`, a `val<T&>`) of type bool and of pointer type, and elements where C++ allows any lvalue: as a
/// condition, an argument, a select() operand, an index and a result. The bodies are templates that also run on native
/// pointers and values, where C++ computes the expected results.
namespace nautilus::engine {

namespace {

enum Unscoped { One = 1, ThreeHundred = 300 };

constexpr size_t maxResults = 80;
using Results = std::array<int64_t, maxResults>;

template <typename Results>
struct Sink {
	Results results;
	int next = 0;

	template <typename T>
	void operator()(const T& value) {
		if constexpr (std::is_arithmetic_v<T>) {
			results[next++] = static_cast<int64_t>(value);
		} else {
			results[next++] = static_cast<val<int64_t>>(value);
		}
	}
};

// ---- bool -----------------------------------------------------------------------------------------------------------

template <typename Pointer, typename ConstPointer, typename Value, typename Out>
void boolOperators(Pointer p, ConstPointer c, Value x, Value y, Out out) {
	Sink<Out> sink {out};
	const auto& ref = p[0];
	const auto& constRef = c[1];
#define BOOL_OPERATORS(L, R)                                                                                           \
	sink(L == R);                                                                                                      \
	sink(L != R);                                                                                                      \
	sink(L& R);                                                                                                        \
	sink(L | R);                                                                                                       \
	sink(L ^ R);
	BOOL_OPERATORS(p[0], y)
	BOOL_OPERATORS(x, p[1])
	BOOL_OPERATORS(p[0], p[1])
	BOOL_OPERATORS(ref, constRef)
	BOOL_OPERATORS(x, constRef)
	BOOL_OPERATORS(p[0], true)
	BOOL_OPERATORS(false, p[1])
	BOOL_OPERATORS(c[0], y)
	sink(!p[0]);
	sink(!ref);
	sink(!constRef);
	sink(!!p[1]);
#ifndef ENABLE_SHORT_CIRCUIT_BOOL
	sink(p[0] && p[1]);
	sink(p[0] || y);
	sink(x && p[1]);
	sink(false || p[1]);
	sink(constRef && true);
#endif
	// as in C++, a bool takes part in arithmetic as an int
	sink(p[0] + p[1]);
	sink(p[0] + 41);
	sink(10 - p[1]);
	sink(p[0] * 3);
	sink(p[0] << 3);
	sink(4 >> p[1]);
	sink(p[0] | 6);
}

template <typename Pointer, typename Ints, typename Value>
void boolAssignments(Pointer p, Ints ints, Value x, Value y, Pointer out) {
	int n = 0;
#define BOOL_ASSIGNMENT(OP, R)                                                                                         \
	out[n] = x;                                                                                                        \
	out[n++] OP R;
#define BOOL_ASSIGNMENTS(R)                                                                                            \
	BOOL_ASSIGNMENT(=, R)                                                                                              \
	BOOL_ASSIGNMENT(&=, R)                                                                                             \
	BOOL_ASSIGNMENT(|=, R)                                                                                             \
	BOOL_ASSIGNMENT(^=, R)
	BOOL_ASSIGNMENTS(y)
	BOOL_ASSIGNMENTS(p[1])
	BOOL_ASSIGNMENTS(true)
	BOOL_ASSIGNMENTS(false)
	BOOL_ASSIGNMENTS(ints[0])
	BOOL_ASSIGNMENTS(2)
	BOOL_ASSIGNMENT(+=, 1)
	BOOL_ASSIGNMENT(-=, 1)
	Value local = x;
	local &= p[1];
	out[n++] = local;
	local = x;
	local |= p[1];
	out[n++] = local;
	local = x;
	local ^= p[1];
	out[n++] = local;
	local = p[0];
	out[n++] = local;
	(out[n] = x) = y;
}

/// `&&`, `||` and `!` as conditions, in groups: with ENABLE_SHORT_CIRCUIT_BOOL, each operand is a branch of the trace,
/// and the result a native bool that must not be stored.
#define LOGICAL(CONDITION)                                                                                             \
	if (CONDITION) {                                                                                                   \
		out[n++] = 1;                                                                                                  \
	} else {                                                                                                           \
		out[n++] = 2;                                                                                                  \
	}
template <int Group, typename Bools, typename Doubles, typename Value, typename Out>
void logicalOperators(Bools b, Doubles d, Value x, Out out) {
	int n = 0;
	if constexpr (Group == 0) {
		LOGICAL(b[0] && b[1])
		LOGICAL(b[0] || b[1])
	} else if constexpr (Group == 1) {
		LOGICAL(b[0] && x)
		LOGICAL(x || b[1])
	} else if constexpr (Group == 2) {
		LOGICAL(true && b[0])
		LOGICAL(b[1] || false)
	} else if constexpr (Group == 3) {
		LOGICAL(d[0] && d[1])
		LOGICAL(d[0] || b[1])
	} else if constexpr (Group == 4) {
		LOGICAL(x && d[1])
		LOGICAL(d[0] || x)
	} else if constexpr (Group == 5) {
		LOGICAL(2 && d[0])
		LOGICAL(d[1] || 0)
	} else {
		(void) x;
		LOGICAL(!d[0])
		LOGICAL(!d[1] && !b[0])
	}
}

/// One branch each: the number of conditions, and which ones hold.
template <typename Bools, typename T, typename Out>
void conditions(Bools b, T d, Out out) {
	out[0] = 0;
	if (b[0]) {
		out[0] += 1;
	}
	if (!b[1]) {
		out[0] += 2;
	}
	if (d[0]) {
		out[0] += 4;
	} else {
		out[0] += 8;
	}
	const auto& ref = d[1];
	if (ref) {
		out[1] = 5;
	} else {
		out[1] = 6;
	}
	out[2] = 0;
	while (d[2]) {
		d[2] -= 1;
		out[2]++;
	}
}

// ---- pointers -------------------------------------------------------------------------------------------------------

template <typename Pointers, typename Pointer, typename ConstPointer, typename Index, typename Out>
void pointerElements(Pointers pp, Pointer r, Index i, Out out) {
	Sink<Out> sink {out};
	const auto& first = pp[0];
	// comparisons: pp[0] and pp[1] point into one array, pp[2] is null
	sink(pp[2] == nullptr);
	sink(nullptr == pp[0]);
	sink(pp[i] != nullptr);
	sink(nullptr != pp[2]);
	sink(pp[0] == r);
	sink(r == pp[1]);
	sink(pp[0] != pp[1]);
	sink(first == pp[0]);
	sink(first < pp[1]);
	sink(pp[1] <= r);
	sink(r > pp[0]);
	sink(pp[0] >= pp[1]);
	ConstPointer constant = pp[1];
	sink(constant == pp[1]);
	sink(pp[0] == constant);
	// arithmetic
	sink(*(pp[0] + 1));
	sink(*(1 + pp[0]));
	sink(*(pp[0] + i));
	sink(*(pp[1] - 1));
	sink(pp[1] - pp[0]);
	sink(pp[0] - r);
	sink(r - pp[1]);
	sink(*(pp[0] + *pp[0]));
	// dereferencing twice
	sink(**pp);
	sink(*pp[1]);
	sink(pp[0][i]);
	sink(first[2]);
	sink(pp[0][1] + pp[1][0]);
	pp[0][3] = 77;
	**pp += 1;
	pp[1][1] *= 2;
	// assignments
	pp[3] = r;
	pp[4] = nullptr;
	pp[5] = pp[1];
	pp[5] = pp[5];
	pp[6] = pp[0]++;
	pp[7] = ++pp[0];
	pp[1] += 2;
	pp[1] -= i;
	pp[3]--;
	--pp[5];
	pp[8] += *pp[8];
}

struct Node {
	int32_t value;
	Node* next;
};

val<int32_t> sumOfList(val<Node*> head) {
	val<int32_t> sum = 0;
	for (val<Node*> node = head; node != nullptr; node = node.get(&Node::next)) {
		sum += node.get(&Node::value);
		node.get(&Node::value) <<= 1;
		if (node.get(&Node::next) == nullptr) {
			node.get(&Node::value)++;
		}
	}
	return sum;
}

// ---- other places ---------------------------------------------------------------------------------------------------

int64_t combine(int32_t a, uint8_t b, double c, bool d, const int32_t* e) {
	return a * 1000 + b * 100 + static_cast<int64_t>(c * 10) + d + *e;
}

/// How often the compiled function branches on a condition.
#ifdef ENABLE_TRACING
template <typename Body>
size_t branchesOf(Body body) {
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", std::function<void()> {details::createFunctionWrapper(body)});
	common::Arena arena;
	const auto text = nir::print(tracing::nirtrace::NirTracer::Trace(functions, engine::Options(), arena).module);
	size_t count = 0;
	for (auto at = text.find(" condbr "); at != std::string::npos; at = text.find(" condbr ", at + 1)) {
		count++;
	}
	return count;
}
#endif

} // namespace

TEST_CASE("Elements: bool operators", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto operators =
		    engine.registerFunction(&boolOperators<val<bool*>, val<const bool*>, val<bool>, val<int64_t*>>);
		auto assignments = engine.registerFunction(&boolAssignments<val<bool*>, val<int32_t*>, val<bool>>);
		for (bool a : {false, true}) {
			for (bool b : {false, true}) {
				CAPTURE(a, b);
				std::array<bool, 2> data {a, b};
				Results got {}, expected {};
				operators(data.data(), data.data(), a, b, got.data());
				boolOperators<bool*, const bool*, bool, int64_t*>(data.data(), data.data(), a, b, expected.data());
				REQUIRE(got == expected);
				for (int32_t number : {0, 1, 2, 256, -1}) {
					CAPTURE(number);
					std::array<bool, 40> gotBools {}, expectedBools {};
					assignments(data.data(), &number, a, b, gotBools.data());
					boolAssignments<bool*, int32_t*, bool>(data.data(), &number, a, b, expectedBools.data());
					REQUIRE(gotBools == expectedBools);
				}
			}
		}
	});
}

TEST_CASE("Elements: logical operators", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		const auto check = [&]<int Group>(std::integral_constant<int, Group>) {
			auto f =
			    engine.registerFunction(&logicalOperators<Group, val<bool*>, val<double*>, val<bool>, val<int64_t*>>);
			for (double number : {0.0, -0.0, 0.5, std::numeric_limits<double>::quiet_NaN()}) {
				for (int bits = 0; bits < 8; bits++) {
					std::array<bool, 2> bools {(bits & 1) != 0, (bits & 2) != 0};
					std::array<double, 2> doubles {number, bits < 4 ? 0.0 : -2.0};
					const bool x = bits % 3 == 0;
					Results got {}, expected {};
					f(bools.data(), doubles.data(), x, got.data());
					logicalOperators<Group, bool*, double*, bool, int64_t*>(bools.data(), doubles.data(), x,
					                                                        expected.data());
					CAPTURE(Group, number, bits);
					REQUIRE(got == expected);
				}
			}
		};
		[&]<int... Groups>(std::integer_sequence<int, Groups...>) {
			(check(std::integral_constant<int, Groups> {}), ...);
		}(std::make_integer_sequence<int, 7> {});
	});
}

TEMPLATE_TEST_CASE("Elements: conditions", "[element]", int8_t, uint16_t, int32_t, uint64_t, float, double) {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(&conditions<val<bool*>, val<TestType*>, val<int64_t*>>);
		std::vector<TestType> values {TestType(0), TestType(1), std::numeric_limits<TestType>::max()};
		if constexpr (std::is_floating_point_v<TestType>) {
			values.insert(values.end(), {TestType(-0.0), std::numeric_limits<TestType>::quiet_NaN(),
			                             std::numeric_limits<TestType>::denorm_min()});
		}
		for (TestType value : values) {
			for (bool flag : {false, true}) {
				std::array<bool, 2> bools {flag, !flag};
				std::array<TestType, 3> data {value, value, 3}, expectedData = data;
				std::array<int64_t, 3> got {}, expected {};
				f(bools.data(), data.data(), got.data());
				conditions<bool*, TestType*, int64_t*>(bools.data(), expectedData.data(), expected.data());
				CAPTURE(+value, flag);
				REQUIRE(got == expected);
			}
		}
	});
}

TEST_CASE("Elements: a pointer to pointers", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(
		    &pointerElements<val<int32_t**>, val<int32_t*>, val<const int32_t*>, val<int32_t>, val<int64_t*>>);
		const auto run = [](auto&& function, std::array<int32_t, 8>& data, std::array<int64_t, 9>& offsets) {
			std::array<int32_t*, 9> pointers {&data[0], &data[4], nullptr, nullptr, &data[1],
			                                  nullptr,  nullptr,  nullptr, &data[1]};
			Results results {};
			function(pointers.data(), &data[4], 1, results.data());
			for (size_t i = 0; i < offsets.size(); i++) {
				offsets[i] = pointers[i] == nullptr ? -1 : pointers[i] - data.data();
			}
			return results;
		};
		std::array<int32_t, 8> data {2, 1, 30, 40, 50, 60, 70, 80}, expectedData = data;
		std::array<int64_t, 9> offsets {}, expectedOffsets {};
		const auto got = run(f, data, offsets);
		const auto expected = run(&pointerElements<int32_t**, int32_t*, const int32_t*, int32_t, int64_t*>,
		                          expectedData, expectedOffsets);
		CHECK(got == expected);
		CHECK(data == expectedData);
		CHECK(offsets == expectedOffsets);
	});
}

TEST_CASE("Elements: the fields of a linked list", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(sumOfList);
		Node third {30, nullptr}, second {20, &third}, first {10, &second};
		CHECK(f(&first) == 60);
		CHECK(first.value == 20);
		CHECK(second.value == 40);
		CHECK(third.value == 61);
		CHECK(f(nullptr) == 0);
	});
}

TEST_CASE("Elements: arguments of a call", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(
		    +[](val<int32_t*> a, val<uint8_t*> b, val<const double*> c, val<bool*> d, val<const int32_t**> e) {
			    const auto& last = a[1];
			    return invoke(combine, a[0], b[0], c[0], d[0], e[0]) + invoke(combine, last, b[0], c[0], d[0], e[0]);
		    });
		std::array<int32_t, 2> a {7, -3};
		uint8_t b = 200;
		double c = 2.5;
		bool d = true;
		int32_t pointee = 9;
		const int32_t* e = &pointee;
		CHECK(f(a.data(), &b, &c, &d, &e) == combine(a[0], b, c, d, e) + combine(a[1], b, c, d, e));
	});
}

TEST_CASE("Elements: assigned to a val of another type", "[element]") {
	int8_t bytes[] = {-128, 127, -1};
	uint32_t words[] = {0, 0xFFFFFFFFu, 300};
	double doubles[] = {-2.75, 0.0, 1e9};
	bool flags[] = {false, true, true};
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto widened = engine.registerFunction(+[](val<int8_t*> p, val<int32_t> i) {
			val<int64_t> x = 5;
			x = p[i];
			return x;
		});
		auto narrowed = engine.registerFunction(+[](val<const uint32_t*> p, val<int32_t> i) {
			val<uint8_t> x = uint8_t {5};
			x = p[i];
			return x;
		});
		auto truncated = engine.registerFunction(+[](val<double*> p, val<int32_t> i) {
			val<int32_t> x = 5;
			x = p[i];
			return x;
		});
		auto fromBool = engine.registerFunction(+[](val<bool*> p, val<int32_t> i) {
			val<float> x = 5.0f;
			x = p[i];
			return x;
		});
		for (int32_t i = 0; i < 3; ++i) {
			CHECK(widened(bytes, i) == int64_t {bytes[i]});
			CHECK(narrowed(words, i) == static_cast<uint8_t>(words[i]));
			CHECK(truncated(doubles, i) == static_cast<int32_t>(doubles[i]));
			CHECK(fromBool(flags, i) == static_cast<float>(flags[i]));
		}
	});
}

TEST_CASE("Elements: enums and conditions of select", "[element]") {
	enum class State : int32_t { Open = 1, Done = 2 };
	int32_t numbers[] = {0, 5};
	State states[] = {State::Open, State::Done};
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto elements = engine.registerFunction(+[](val<int32_t*> c, val<State*> p) {
			val<State> chosen = select(c[0], p[0], p[1]);
			return static_cast<val<int32_t>>(chosen);
		});
		CHECK(elements(&numbers[0], states) == 2);
		CHECK(elements(&numbers[1], states) == 1);
		auto enumerator = engine.registerFunction(+[](val<bool> c, val<State*> p) {
			val<State> chosen = select(c, State::Done, p[0]);
			return static_cast<val<int32_t>>(chosen);
		});
		CHECK(enumerator(true, states) == 2);
		CHECK(enumerator(false, states) == 1);
		auto constOperands = engine.registerFunction(+[](val<int32_t> x, val<int32_t*> p) {
			const val<int32_t> value = x;
			const auto element = p[1];
			const val<bool> condition = x < 3;
			return select(condition, element, value);
		});
		CHECK(constOperands(1, numbers) == 5);
		CHECK(constOperands(9, numbers) == 9);
	});
}

TEST_CASE("Elements: operands of select", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto both = engine.registerFunction(+[](val<bool> c, val<const float*> p) { return select(c, p[0], p[1]); });
		auto left =
		    engine.registerFunction(+[](val<bool> c, val<int8_t*> p, val<int8_t> x) { return select(c, p[0], x); });
		auto right = engine.registerFunction(+[](val<int8_t> x, val<int8_t*> p) { return select(x < p[0], x, p[0]); });
		auto condition =
		    engine.registerFunction(+[](val<bool*> c, val<int64_t> x, val<int64_t> y) { return select(c[0], x, y); });
		auto number =
		    engine.registerFunction(+[](val<double*> c, val<int64_t*> p) { return select(c[0], p[0], p[1]); });
		auto pointer = engine.registerFunction(
		    +[](val<bool*> c, val<int32_t**> pp, val<int32_t*> other) { return select(c[0], pp[0], other); });
		std::array<float, 2> floats {1.5f, -2.5f};
		CHECK(both(true, floats.data()) == 1.5f);
		CHECK(both(false, floats.data()) == -2.5f);
		std::array<int8_t, 1> bytes {-128};
		CHECK(left(true, bytes.data(), 5) == -128);
		CHECK(left(false, bytes.data(), 5) == 5);
		CHECK(right(5, bytes.data()) == -128);
		bytes[0] = 127;
		CHECK(right(5, bytes.data()) == 5);
		std::array<int64_t, 2> longs {1, 2};
		int32_t target = 0, other = 0;
		int32_t* targetPointer = &target;
		for (bool c : {false, true}) {
			CHECK(condition(&c, 1, 2) == (c ? 1 : 2));
			CHECK(pointer(&c, &targetPointer, &other) == (c ? &target : &other));
		}
		for (double c : {0.0, -0.0, 0.25, std::numeric_limits<double>::quiet_NaN()}) {
			CAPTURE(c);
			CHECK(number(&c, longs.data()) == (c ? 1 : 2));
		}
	});
}

TEST_CASE("Elements: an index, an offset and a result", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		std::array<int32_t, 5> data {3, 4, 1, 2, 50};
		std::array<int8_t, 2> bytes {-1, 4};
		auto nested = engine.registerFunction(+[](val<int32_t*> p) { return val<int32_t>(p[p[p[0]]]); });
		CHECK(nested(data.data()) == data[data[data[0]]]);
		auto narrow = engine.registerFunction(+[](val<int32_t*> p, val<const int8_t*> b) {
			p = p + 2;
			return p[b[0]] * 100 + *(p + b[0]) * 10 + *(p - b[0]) + *(b[0] + p);
		});
		CHECK(narrow(data.data(), bytes.data()) == 4 * 100 + 4 * 10 + 2 + 4);
		auto stored = engine.registerFunction(+[](val<int32_t*> p, val<const int8_t*> b) { p[b[1]] = p[p[2]]; });
		stored(data.data(), bytes.data());
		CHECK(data == std::array<int32_t, 5> {3, 4, 1, 2, 4});
		auto result = engine.registerFunction(+[](val<const int8_t*> b) -> val<int8_t> { return b[0]; });
		CHECK(result(bytes.data()) == -1);
		auto pointerResult = engine.registerFunction(+[](val<int32_t**> pp) -> val<int32_t*> { return *pp; });
		int32_t* pointer = &data[3];
		CHECK(pointerResult(&pointer) == &data[3]);
	});
}

TEST_CASE("Elements: static_val and enumerator operands", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(+[](val<uint8_t*> p) {
			val<int32_t> sum = 0;
			for (static_val<int> i = 0; i < 3; ++i) {
				sum += i * p[i] + (p[i] << i);
				p[i] = i;
				p[i] += i;
			}
			p[3] = One;
			p[4] += One;
			return sum + (p[4] + ThreeHundred) + (ThreeHundred - p[4]);
		});
		std::array<uint8_t, 5> data {200, 250, 100, 9, 255};
		CHECK(f(data.data()) == 200 + 250 + 500 + 200 + 400 + 300 + 300);
		CHECK(data == std::array<uint8_t, 5> {0, 2, 4, 1, 0});
	});
}

TEST_CASE("Elements: loops over elements", "[element]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		// the bound and the counter are in memory, and the bound changes in the loop
		auto f = engine.registerFunction(
		    +[](val<int32_t*> counter, val<int32_t*> bound, val<const int16_t*> values, val<int64_t*> sums) {
			    val<int64_t> sum = 0;
			    for (counter[0] = 0; counter[0] < bound[0]; ++counter[0]) {
				    if (values[counter[0]] < 0) {
					    sum -= values[counter[0]];
					    sums[1]++;
				    } else {
					    sum += values[counter[0]];
					    sums[2] += 2;
				    }
				    if (sum >= 40000) {
					    bound[0]--;
				    }
			    }
			    sums[0] = sum;
			    return sum;
		    });
		const std::array<int16_t, 6> values {1, -32768, 32767, 5, -6, 7};
		int32_t counter = 100, bound = 6;
		std::array<int64_t, 3> sums {-1, 0, 0};
		// 1 + 32768 + 32767 reaches the limit: from there on, every iteration lowers the bound
		CHECK(f(&counter, &bound, values.data(), sums.data()) == 65541);
		CHECK(counter == 4);
		CHECK(bound == 4);
		CHECK(sums == std::array<int64_t, 3> {65541, 1, 6});
	});
}

#ifdef ENABLE_TRACING
TEST_CASE("Elements: logical operators are not branches, conditions are", "[element]") {
	using P = val<double*>;
	using B = val<bool*>;
	CHECK(branchesOf(+[](P p, B) { return !p[0]; }) == 0);
	CHECK(branchesOf(+[](P, B b) { return !b[0]; }) == 0);
#ifndef ENABLE_SHORT_CIRCUIT_BOOL
	CHECK(branchesOf(+[](P p, B b) { return p[0] && b[0]; }) == 0);
	CHECK(branchesOf(+[](P p, B b) { return (b[0] || b[1]) || !p[0]; }) == 0);
	CHECK(branchesOf(+[](P p, val<double> x) { return x && p[0]; }) == 0);
	CHECK(branchesOf(+[](P p, val<bool> x) { return p[0] || x; }) == 0);
	CHECK(branchesOf(+[](P p, B b) { return (true && p[0]) || (b[0] && 1); }) == 0);
#endif
	CHECK(branchesOf(+[](P p, B) -> val<int32_t> {
		      if (p[0]) {
			      return 1;
		      }
		      return 2;
	      }) == 1);
}
#endif

} // namespace nautilus::engine
