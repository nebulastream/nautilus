#include "EnumTestTypes.hpp"
#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/select.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_std.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

namespace nautilus::engine {

using namespace testing;

namespace {

template <typename E>
struct Record {
	int8_t before = 11;
	E first {};
	E second {};
	int8_t between = 22;
	E last {};
	int8_t after = 33;
};

/// Rotates the enum fields, and stores an enumerator, a parameter and an element of an array.
template <typename E>
void fieldKernel(val<Record<E>*> record, val<Record<E>*> stored, val<E*> array, val<E> x) {
	val<E> first = record.get(&Record<E>::first);
	val<E> second = record.get(&Record<E>::second);
	record.set(&Record<E>::first, second);
	record.get(&Record<E>::second) = record.get(&Record<E>::last);
	record.set(&Record<E>::last, first);

	stored.set(&Record<E>::first, Constant<E>);
	stored.set(&Record<E>::second, x);
	stored.get(&Record<E>::last) = array[1];

	*array = x;
	array[1] = Constant<E>;
	array[val<int32_t>(2)] = array[3];
	array[3] = val<E>(Constant<E>);
}

/// A record as a val, which is an object of the traced function.
template <typename E>
val<E> recordKernel(val<E> x, val<bool> takeFirst) {
	val<Record<E>> record;
	record.set(&Record<E>::first, x);
	record.set(&Record<E>::second, Constant<E>);
	record.get(&Record<E>::last) = record.get(&Record<E>::second);
	val<Record<E>> copy = record;
	record.set(&Record<E>::first, Constant<E>);
	val<E> result = copy.get(&Record<E>::last);
	if (takeFirst) {
		result = copy.get(&Record<E>::first);
	}
	return result;
}

template <typename E>
void selectKernel(val<bool> condition, val<E> x, val<E> y, val<E*> results) {
	results[0] = select(condition, x, y);
	results[1] = select(condition, x, Constant<E>);
	results[2] = select(condition, Constant<E>, y);
	results[3] = select(condition, Constant<E>, valuesOf<E>()[1]);
	results[4] = select(x < y, x, y);
	val<E> chained = select(x == y, Constant<E>, select(condition, x, y));
	results[5] = chained;
}

template <typename E>
auto compileMemory(NautilusEngine& engine) {
	auto module = engine.createModule();
	module.registerFunction("fields", fieldKernel<E>);
	module.registerFunction("record", recordKernel<E>);
	module.registerFunction("select", selectKernel<E>);
	return module.compile();
}

template <typename E>
void checkMemory(CompiledModule& module) {
	constexpr auto values = valuesOf<E>();
	constexpr E a = values[0];
	constexpr E b = values[1];
	constexpr E c = values.back();
	const auto untouched = [](const Record<E>& record) {
		return record.before == 11 && record.between == 22 && record.after == 33;
	};
	auto fields = module.getFunction<void(Record<E>*, Record<E>*, E*, E)>("fields");
	auto record = module.getFunction<E(E, bool)>("record");
	for (E x : values) {
		Record<E> rotated;
		rotated.first = a;
		rotated.second = b;
		rotated.last = c;
		Record<E> stored;
		std::array<E, 6> array {b, c, a, b, a, c};
		fields(&rotated, &stored, array.data(), x);
		CHECK((rotated.first == b && rotated.second == c && rotated.last == a && untouched(rotated)));
		CHECK((stored.first == Constant<E> && stored.second == x && stored.last == c && untouched(stored)));
		CHECK(array == std::array<E, 6> {x, Constant<E>, b, Constant<E>, a, c});
		CHECK(record(x, true) == x);
		CHECK(record(x, false) == Constant<E>);
	}
}

template <typename E>
void checkSelect(CompiledModule& module) {
	auto function = module.getFunction<void(bool, E, E, E*)>("select");
	constexpr E k = Constant<E>;
	for (E x : valuesOf<E>()) {
		for (E y : valuesOf<E>()) {
			for (bool condition : {false, true}) {
				std::array<E, 6> results {};
				function(condition, x, y, results.data());
				const E chosen = condition ? x : y;
				const std::array<E, 6> expected {
				    chosen,        condition ? x : k,  condition ? k : y, condition ? k : valuesOf<E>()[1],
				    x < y ? x : y, x == y ? k : chosen};
				CHECK(results == expected);
			}
		}
	}
}

} // namespace

TEMPLATE_TEST_CASE("Elements, fields and selects of val<enum>", "[enum]", I8, U8, I16, U16, I32, U32, I64, U64, Flag,
                   Plain, Fixed) {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto module = compileMemory<TestType>(engine);
		checkMemory<TestType>(module);
		checkSelect<TestType>(module);
	});
}

// ---- copies and assignments ----------------------------------------------------------------------------------------

namespace {

/// Each copy is a variable of its own, whatever it was copied from.
void copyKernel(val<I8> x, val<I8> y, val<I8*> results) {
	const val<I8> source = x;
	val<I8> copy = source;
	val<I8> direct(source);
	copy = y;
	results[0] = source;
	results[1] = copy;
	results[2] = direct;

	val<I8> moved = std::move(direct);
	direct = I8 {-7};
	results[3] = moved;
	results[4] = direct;

	val<I8> self = x;
	auto& alias = self;
	self = alias;
	results[5] = self;
	(self = y) = x; // the assignment returns the variable
	results[6] = self;

	val<I8> defaulted;
	results[7] = defaulted;
	defaulted = x;
	results[8] = defaulted;
	val<I8> zero;
	results[9] = zero;

	std::swap(copy, moved); // x and y
	results[10] = copy;
	results[11] = moved;

	// the underlying value and the enum made from it are copies too
	val<int8_t> raw = x;
	val<I8> fromRaw = raw;
	raw = 5;
	results[12] = fromRaw;
	fromRaw = y;
	results[13] = static_cast<val<I8>>(raw);
}

} // namespace

TEST_CASE("Copies of a val<enum> are independent", "[enum]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto function = engine.registerFunction(copyKernel);
		constexpr I8 x {-128};
		constexpr I8 y {127};
		std::array<I8, 14> results {};
		results.fill(I8 {42});
		function(x, y, results.data());
		CHECK(results == std::array<I8, 14> {x, y, x, x, I8 {-7}, x, x, I8 {}, x, I8 {}, x, y, x, I8 {5}});
	});
}

// ---- control flow --------------------------------------------------------------------------------------------------

namespace {

enum class State : int8_t { Start = -2, Number = -1, Space = 0, Error = 100 };

/// A tokenizer whose state is carried around the loop: counts the numbers of a text of digits and spaces.
template <bool Traced>
V<Traced, int32_t> countNumbers(V<Traced, const char*> text, V<Traced, int32_t> length, V<Traced, State*> last) {
	V<Traced, State> state = State::Start;
	V<Traced, int32_t> count = 0;
	V<Traced, int32_t> i = 0;
	while (i < length && state != State::Error) {
		V<Traced, char> c = text[i];
		V<Traced, State> following = State::Error;
		if (c == ' ') {
			following = State::Space;
		} else if (c >= '0' && c <= '9') {
			following = State::Number;
		}
		if (following == State::Number && state != State::Number) {
			count = count + 1;
		}
		state = following;
		i = i + 1;
	}
	*last = state;
	return count;
}

/// A switch, as traced code writes it.
val<int32_t> dispatch(val<State> state) {
	if (state == State::Start) {
		return 1;
	} else if (state == State::Number) {
		return 2;
	} else if (State::Space == state) {
		return 3;
	} else if (state == State::Error) {
		return 4;
	}
	return -1;
}

/// The enum itself is the counter of the loop, and the condition compares it as a signed value.
val<int32_t> countStates(val<State> first, val<State> last) {
	val<int32_t> count = 0;
	for (val<State> state = first; state < last;
	     state = static_cast<val<State>>(static_cast<val<int32_t>>(state) + 1)) {
		count = count + 1;
	}
	return count;
}

/// Vals in a container: the largest, by an insertion sort of three.
void sortStates(val<State> a, val<State> b, val<State> c, val<State*> sorted) {
	std::vector<val<State>> states {a, b};
	states.push_back(c);
	for (static_val<int> i = 1; i < 3; ++i) {
		for (static_val<int> j = static_cast<int>(i); j > 0; --j) {
			if (states[static_cast<size_t>(j)] < states[static_cast<size_t>(j) - 1]) {
				std::swap(states[static_cast<size_t>(j)], states[static_cast<size_t>(j) - 1]);
			}
		}
	}
	for (static_val<int> i = 0; i < 3; ++i) {
		sorted[i] = states[static_cast<size_t>(i)];
	}
	std::vector<val<State>> zeros(2);
	sorted[3] = zeros[1];
}

enum class Permission : uint8_t { None = 0, Read = 1, Write = 2, Execute = 128, All = 131 };

/// The operators a program defines for its flags, on the enum and on its val.
constexpr Permission operator|(Permission a, Permission b) {
	return static_cast<Permission>(static_cast<uint8_t>(a) | static_cast<uint8_t>(b));
}
val<Permission> operator|(const val<Permission>& a, const val<Permission>& b) {
	return static_cast<val<Permission>>(static_cast<val<uint8_t>>(a) | static_cast<val<uint8_t>>(b));
}
val<Permission> operator&(const val<Permission>& a, const val<Permission>& b) {
	return static_cast<val<Permission>>(static_cast<val<uint8_t>>(a) & static_cast<val<uint8_t>>(b));
}

val<Permission> addPermissions(val<Permission> x, val<bool*> executable) {
	*executable = (x & val<Permission>(Permission::Execute)) != Permission::None;
	return x | val<Permission>(Permission::Read | Permission::Write);
}

} // namespace

TEST_CASE("Control flow over a val<enum>", "[enum]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto count = engine.registerFunction(countNumbers<true>);
		for (const std::string text : {"", " ", "7", "12 345  6", " 1 x 2", "x", "1 2 3 "}) {
			State last {};
			State expectedLast {};
			const auto length = static_cast<int32_t>(text.size());
			const int32_t expected = countNumbers<false>(text.data(), length, &expectedLast);
			CHECK(count(text.data(), length, &last) == expected);
			CHECK(last == expectedLast);
		}

		auto dispatched = engine.registerFunction(dispatch);
		CHECK(dispatched(State::Start) == 1);
		CHECK(dispatched(State::Number) == 2);
		CHECK(dispatched(State::Space) == 3);
		CHECK(dispatched(State::Error) == 4);
		CHECK(dispatched(State {-128}) == -1);

		auto states = engine.registerFunction(countStates);
		CHECK(states(State::Start, State::Error) == 102);
		CHECK(states(State::Error, State::Start) == 0);
		CHECK(states(State {-128}, State {127}) == 255);

		auto sort = engine.registerFunction(sortStates);
		for (auto [a, b, c] : {std::array {State::Error, State::Number, State::Start},
		                       std::array {State::Space, State::Error, State::Space},
		                       std::array {State {-128}, State {127}, State::Number}}) {
			std::array<State, 4> expected {a, b, c, State::Space};
			std::sort(expected.begin(), expected.begin() + 3);
			std::array<State, 4> sorted {};
			sorted.fill(State::Error);
			sort(a, b, c, sorted.data());
			CHECK(sorted == expected);
		}
	});
}

TEST_CASE("Flags of an enum class", "[enum]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto function = engine.registerFunction(addPermissions);
		bool executable = false;
		CHECK(function(Permission::Execute, &executable) == static_cast<uint8_t>(Permission::All));
		CHECK(executable);
		CHECK(function(Permission::None, &executable) == 3);
		CHECK(!executable);
	});
}

} // namespace nautilus::engine
