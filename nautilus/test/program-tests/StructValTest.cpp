#include "ProgramTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/function.hpp"
#include "nautilus/region.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_ptr.hpp"
#include "nautilus/val_std.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

/// Fields of val<S*> and val<S>, and the life of a val<S>: every object is constructed and destroyed once, and is
/// independent of the ones it was copied to or moved to.
namespace nautilus::engine {

namespace {

struct Fields {
	bool flag;
	int8_t i8;
	uint8_t u8;
	int16_t i16;
	uint16_t u16;
	int32_t i32;
	uint32_t u32;
	int64_t i64;
	uint64_t u64;
	float f32;
	double f64;
	int32_t* pointer;
	const char* text;
	void* erased;
	Fields* next;
	char gap[70000];
	int32_t far; // no 16 bit immediate holds its offset
	bool last;
};

struct Pod {
	int32_t x;
	int64_t y;
};

struct Outer {
	int64_t before;
	Pod inner;
	int32_t values[4];
	const int32_t constant = 17;
};

/// Not trivially copyable. Knows which addresses hold a live object: constructing over one, and copying or destroying
/// what is not one, is a violation.
struct Counted {
	static inline int constructed = 0;
	static inline int destroyed = 0;
	static inline int violations = 0;
	static inline std::set<const Counted*> live {};

	static void reset() {
		constructed = destroyed = violations = 0;
		live.clear();
	}

	int32_t id;
	int32_t extra = 0;

	Counted() noexcept : id(-1) {
		begin();
	}
	explicit Counted(int32_t id) noexcept : id(id) {
		begin();
	}
	Counted(const Counted& other) noexcept : id(other.id), extra(other.extra) {
		violations += live.count(&other) == 0;
		begin();
	}
	Counted& operator=(const Counted& other) noexcept {
		violations += live.count(&other) == 0 || live.count(this) == 0;
		id = other.id;
		extra = other.extra;
		return *this;
	}
	~Counted() {
		violations += live.erase(this) == 0;
		++destroyed;
		id = -1000;
	}

private:
	void begin() noexcept {
		violations += !live.insert(this).second;
		++constructed;
	}
};

/// Holds a pointer into itself while the string is short: such an object cannot be moved by copying its bytes.
struct Text {
	std::string text;
	Text() = default;
	explicit Text(const char* text) : text(text) {
	}
	Text(int32_t count, char character) : text(static_cast<size_t>(count), character) {
	}
};

enum class Kind : uint8_t { None, Some = 7 };

struct Converted {
	double number;
	int64_t integer;
	const char* text;
	Kind kind;
	explicit Converted(double number) : number(number), integer(-1), text(nullptr), kind(Kind::None) {
	}
	Converted(double number, int64_t integer, const char* text, Kind kind)
	    : number(number), integer(integer), text(text), kind(kind) {
	}
};

val<int32_t> length(val<Text>& text) {
	return invoke(+[](Text* t) noexcept { return static_cast<int32_t>(t->text.size()); }, &text);
}

/// Runs @p body and checks that it left no object behind and never touched a dead one.
template <typename Body>
void checkBalanced(int expectedConstructed, Body&& body) {
	Counted::reset();
	body();
	CHECK(Counted::constructed == expectedConstructed);
	CHECK(Counted::destroyed == expectedConstructed);
	CHECK(Counted::violations == 0);
	CHECK(Counted::live.empty());
}

val<int32_t> idOf(val<Counted>& object) {
	return object.get(&Counted::id);
}

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Fields
// ---------------------------------------------------------------------------------------------------------------------

namespace {

template <auto Member>
void checkField(testing::Stage& stage, auto first, auto second) {
	static Fields object {};
	static Fields other {};
	object = {};
	other = {};
	using Field = std::remove_cvref_t<decltype(object.*Member)>;
	const Field a = static_cast<Field>(first);
	const Field b = static_cast<Field>(second);
	auto set = stage.registerFunction(+[](val<Fields*> p, val<Field> value) { p.set(Member, value); });
	auto get = stage.registerFunction(+[](val<const Fields*> p) { return val<Field>(p.get(Member)); });
	auto assign = stage.registerFunction(+[](val<Fields*> p, val<Field> value) { p.get(Member) = value; });
	auto copy = stage.registerFunction(+[](val<Fields*> to, val<const Fields*> from) {
		// the field of another object is the value
		to.set(Member, from.get(Member));
	});
	set(&object, a);
	CHECK(object.*Member == a);
	CHECK(get(&object) == a);
	assign(&object, b);
	CHECK(object.*Member == b);
	CHECK(get(&object) == b);
	copy(&other, &object);
	CHECK(other.*Member == b);
	// nothing next to it was written
	object.*Member = Field {};
	Fields untouched {};
	CHECK(std::memcmp(&object.gap, &untouched.gap, sizeof(untouched.gap)) == 0);
	CHECK(object.i32 == 0);
	CHECK(object.u8 == 0);
}

} // namespace

TEST_CASE("Fields of every type through a pointer", "[struct]") {
	static int32_t object = 0;
	static Fields next {};
	testing::forEachStage([&](testing::Stage& stage) {
		checkField<&Fields::flag>(stage, true, false);
		checkField<&Fields::i8>(stage, INT8_MIN, INT8_MAX);
		checkField<&Fields::u8>(stage, 200, UINT8_MAX);
		checkField<&Fields::i16>(stage, INT16_MIN, -1);
		checkField<&Fields::u16>(stage, 40000, UINT16_MAX);
		checkField<&Fields::i32>(stage, INT32_MIN, INT32_MAX);
		checkField<&Fields::u32>(stage, 3000000000u, UINT32_MAX);
		checkField<&Fields::i64>(stage, INT64_MIN, INT64_MAX);
		checkField<&Fields::u64>(stage, uint64_t {1} << 63, UINT64_MAX);
		checkField<&Fields::f32>(stage, -1.5f, std::numeric_limits<float>::infinity());
		checkField<&Fields::f64>(stage, -1.5, std::numeric_limits<double>::denorm_min());
		checkField<&Fields::pointer>(stage, &object, nullptr);
		checkField<&Fields::text>(stage, "text", nullptr);
		checkField<&Fields::erased>(stage, static_cast<void*>(&object), nullptr);
		checkField<&Fields::next>(stage, &next, nullptr);
		checkField<&Fields::far>(stage, -5, 5);
		checkField<&Fields::last>(stage, false, true);
	});
}

TEST_CASE("Setting a field converts the value like an assignment in C++", "[struct]") {
	static int32_t object = 0;
	testing::forEachStage([&](testing::Stage& stage) {
		auto literals = stage.registerFunction(+[](val<Fields*> p) {
			p.set(&Fields::i64, 3);
			p.set(&Fields::i32, 7L);
			p.set(&Fields::u8, 200);
			p.set(&Fields::i8, 'c');
			p.set(&Fields::i16, true);
			p.set(&Fields::f32, 1.5);
			p.set(&Fields::f64, 2);
			p.set(&Fields::flag, 5);
			p.set(&Fields::u64, -1);
			p.set(&Fields::pointer, &object);
			p.set(&Fields::erased, &object);
			p.set(&Fields::text, "literal");
			p.set(&Fields::next, nullptr);
			static_val<int32_t> known = -9;
			p.set(&Fields::far, known);
		});
		Fields fields {};
		fields.next = &fields;
		literals(&fields);
		CHECK(fields.i64 == 3);
		CHECK(fields.i32 == 7);
		CHECK(fields.u8 == 200);
		CHECK(fields.i8 == 'c');
		CHECK(fields.i16 == 1);
		CHECK(fields.f32 == 1.5f);
		CHECK(fields.f64 == 2.0);
		CHECK(fields.flag);
		CHECK(fields.u64 == UINT64_MAX);
		CHECK(fields.pointer == &object);
		CHECK(fields.erased == &object);
		CHECK(std::string(fields.text) == "literal");
		CHECK(fields.next == nullptr);
		CHECK(fields.far == -9);

		auto traced = stage.registerFunction(
		    +[](val<Fields*> p, val<int32_t> i, val<double> d, val<int32_t*> pointer, val<bool*> flags) {
			    p.set(&Fields::i64, i);
			    p.set(&Fields::u8, i);
			    p.set(&Fields::f64, i);
			    p.set(&Fields::i16, d);
			    p.set(&Fields::f32, d);
			    p.set(&Fields::flag, flags[1]);
			    p.set(&Fields::i32, pointer[0]);
			    p.set(&Fields::u64, pointer[1]);
			    p.set(&Fields::erased, pointer);
		    });
		std::array<int32_t, 2> values {-7, -8};
		const bool flags[] = {false, true};
		fields = {};
		traced(&fields, -300, -2.75, values.data(), const_cast<bool*>(flags));
		CHECK(fields.i64 == -300);
		CHECK(fields.u8 == static_cast<uint8_t>(-300));
		CHECK(fields.f64 == -300.0);
		CHECK(fields.i16 == -2);
		CHECK(fields.f32 == -2.75f);
		CHECK(fields.flag);
		CHECK(fields.i32 == -7);
		CHECK(fields.u64 == static_cast<uint64_t>(int64_t {-8}));
		CHECK(fields.erased == values.data());
	});
}

TEST_CASE("Fields of the elements of an array of structs", "[struct]") {
	testing::forEachStage([&](testing::Stage& stage) {
		std::array<Pod, 4> pods {{{1, 10}, {2, 20}, {3, 30}, {4, 40}}};
		auto sum = stage.registerFunction(+[](val<const Pod*> p, val<int32_t> n) {
			val<int64_t> result = 0;
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				result =
				    result * 100 + val<int64_t>((p + i).get(&Pod::y)) + static_cast<val<int64_t>>((p + i).get(&Pod::x));
			}
			return result;
		});
		CHECK(sum(pods.data(), 4) == 11223344);
		CHECK(sum(pods.data(), 0) == 0);

		auto update = stage.registerFunction(+[](val<Pod*> p, val<Pod*> end) {
			for (; p != end; ++p) {
				p.get(&Pod::x) += 1;
				p.get(&Pod::x) *= p.get(&Pod::x);
				p.set(&Pod::y, p.get(&Pod::x));
				(p - 0).set(&Pod::x, p.get(&Pod::x) + 1);
			}
		});
		update(pods.data(), pods.data() + 3);
		CHECK(pods[0].x == 5);
		CHECK(pods[0].y == 4);
		CHECK(pods[2].x == 17);
		CHECK(pods[2].y == 16);
		CHECK(pods[3].x == 4);
		CHECK(pods[3].y == 40);
	});
}

TEST_CASE("A walk along pointer fields", "[struct]") {
	static Fields nodes[3];
	testing::forEachStage([&](testing::Stage& stage) {
		nodes[0].next = &nodes[1];
		nodes[1].next = &nodes[2];
		nodes[2].next = nullptr;
		for (int32_t i = 0; i < 3; ++i) {
			nodes[i].far = i + 1;
		}
		auto walk = stage.registerFunction(+[](val<const Fields*> node) {
			val<int32_t> result = 0;
			while (node != nullptr) {
				result = result * 10 + node.get(&Fields::far);
				val<const Fields*> next = val<Fields*>(node.get(&Fields::next));
				node = next;
			}
			return result;
		});
		CHECK(walk(&nodes[0]) == 123);
		CHECK(walk(nullptr) == 0);

		auto unlink = stage.registerFunction(+[](val<Fields*> node) {
			val<Fields*> next = node.get(&Fields::next);
			node.set(&Fields::next, next.get(&Fields::next));
			next.set(&Fields::next, nullptr);
		});
		unlink(&nodes[0]);
		CHECK(nodes[0].next == &nodes[2]);
		CHECK(nodes[1].next == nullptr);
		CHECK(walk(&nodes[0]) == 13);
	});
}

TEST_CASE("Nested structs, arrays and constant members", "[struct]") {
	testing::forEachStage([&](testing::Stage& stage) {
		Outer outer {1, {2, 3}, {4, 5, 6, 7}};
		auto access = stage.registerFunction(+[](val<Outer*> p, val<int32_t> i) {
			// there is no val of a member that is a class or an array: a pointer to it is cast from the address
			auto bytes = static_cast<val<uint8_t*>>(p);
			auto inner = static_cast<val<Pod*>>(bytes + offsetof(Outer, inner));
			auto values = static_cast<val<int32_t*>>(bytes + offsetof(Outer, values));
			inner.set(&Pod::x, inner.get(&Pod::x) + 100);
			values[i] = values[i] * 10;
			return p.get(&Outer::constant) + 0;
		});
		CHECK(access(&outer, 2) == 17);
		CHECK(outer.before == 1);
		CHECK(outer.inner.x == 102);
		CHECK(outer.inner.y == 3);
		CHECK(outer.values[1] == 5);
		CHECK(outer.values[2] == 60);
	});
}

namespace {

auto fieldsOfConstVal(val<int32_t> x) {
	val<Pod> object;
	object.set(&Pod::x, x);
	object.set(&Pod::y, object.get(&Pod::x));
	const val<Pod>& constant = object;
	static_assert(std::is_same_v<decltype(constant.get(&Pod::x)), val<const int32_t&>>);
	const val<Pod*> pointer = &object;
	pointer.get(&Pod::y) += 1;
	return static_cast<val<int64_t>>(constant.get(&Pod::x)) * 10 + val<int64_t>(constant.get(&Pod::y));
}

} // namespace

// Fields of a const val.
PROGRAM_TEST("struct-tests/fieldsOfConstVal", fieldsOfConstVal) {
	CHECK(f(4) == 45);
}

// ---------------------------------------------------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("Constructor arguments are vals, elements, plain values and static_vals", "[struct]") {
	testing::forEachStage([](testing::Stage& stage) {
		std::array<float, 2> floats {0.5f, 2.5f};
		auto number = stage.registerFunction(+[](val<float*> p, val<int32_t> i, val<int32_t> form) {
			if (form == 0) {
				val<Converted> object(p[1]);
				return val<double>(object.get(&Converted::number));
			}
			if (form == 1) {
				val<Converted> object(i);
				return val<double>(object.get(&Converted::number));
			}
			if (form == 2) {
				val<Converted> object(3);
				return val<double>(object.get(&Converted::number));
			}
			static_val<int64_t> known = -4;
			val<Converted> object(known);
			return val<double>(object.get(&Converted::number));
		});
		CHECK(number(floats.data(), -9, 0) == 2.5);
		CHECK(number(floats.data(), -9, 1) == -9.0);
		CHECK(number(floats.data(), -9, 2) == 3.0);
		CHECK(number(floats.data(), -9, 3) == -4.0);

		auto mixed = stage.registerFunction(+[](val<int8_t> narrow, val<Converted*> out) {
			val<Converted> object(1.5, narrow, "text", Kind::Some);
			invoke(+[](Converted* to, Converted* from) noexcept { *to = *from; }, out, &object);
		});
		Converted out(0.0);
		mixed(-128, &out);
		CHECK(out.number == 1.5);
		CHECK(out.integer == -128);
		CHECK(std::string(out.text) == "text");
		CHECK(out.kind == Kind::Some);

		auto strings = stage.registerFunction(+[](val<int32_t> n) {
			val<Text> fromLiteral("literal");
			val<Text> repeated(n, 'x');
			val<Text> defaulted;
			return length(fromLiteral) * 1000 + length(repeated) * 10 + length(defaulted);
		});
		CHECK(strings(4) == 7040);
		CHECK(strings(50) == 7500);
	});
}

// ---------------------------------------------------------------------------------------------------------------------
// Trivially copyable structs
// ---------------------------------------------------------------------------------------------------------------------

namespace {

val<Pod> makePod(val<int32_t> x, val<int64_t> y) {
	val<Pod> result;
	result.set(&Pod::x, x);
	result.set(&Pod::y, y);
	return result;
}

/// Reads both fields of its argument after it wrote its result.
val<Pod> swapFields(const val<Pod>& pod) {
	val<Pod> result;
	result.set(&Pod::x, static_cast<val<int32_t>>(pod.get(&Pod::y)));
	result.set(&Pod::y, static_cast<val<int64_t>>(pod.get(&Pod::x)));
	return result;
}

val<int64_t> digits(const val<Pod>& pod) {
	return static_cast<val<int64_t>>(pod.get(&Pod::x)) * 10 + val<int64_t>(pod.get(&Pod::y));
}

} // namespace

TEST_CASE("Copies of a trivially copyable struct are independent", "[struct]") {
	static_assert(std::is_trivially_copyable_v<Pod>);
	testing::forEachStage([](testing::Stage& stage) {
		auto copied = stage.registerFunction(+[](val<int32_t> x) {
			val<Pod> a = makePod(x, 2);
			val<Pod> b = a;
			val<Pod> c;
			c = a;
			a.set(&Pod::x, 9);
			b.set(&Pod::y, 8);
			return digits(a) * 10000 + digits(b) * 100 + digits(c);
		});
		CHECK(copied(1) == 921812);

		auto moved = stage.registerFunction(+[](val<int32_t> x) {
			val<Pod> a = makePod(x, 2);
			val<Pod> b = std::move(a);
			a = makePod(9, 2);
			val<Pod> c;
			c = std::move(b);
			b.set(&Pod::y, 8);
			return digits(a) * 10000 + digits(b) * 100 + digits(c);
		});
		CHECK(moved(1) == 921812);

		auto self = stage.registerFunction(+[](val<int32_t> x) {
			val<Pod> a = makePod(x, 2);
			val<Pod>& alias = a;
			a = alias;
			a = std::move(alias);
			std::swap(a, alias);
			return digits(a);
		});
		CHECK(self(3) == 32);
	});
}

TEST_CASE("A trivially copyable struct that a loop moves outlives the loop body", "[struct]") {
	testing::forEachStage([](testing::Stage& stage) {
		// the body constructs the source anew, in the storage of the previous iteration
		auto largest = stage.registerFunction(+[](val<const int32_t*> p, val<int32_t> n) {
			val<Pod> best = makePod(-1, -1);
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				val<Pod> candidate = makePod(p[i], i);
				if (candidate.get(&Pod::x) > best.get(&Pod::x)) {
					best = std::move(candidate);
				}
			}
			return digits(best);
		});
		const std::array<int32_t, 6> values {3, 5, 4, 9, 1, 2};
		CHECK(largest(values.data(), 6) == 93);
		CHECK(largest(values.data(), 1) == 30);
		CHECK(largest(values.data(), 0) == -11);

		auto alternating = stage.registerFunction(+[](val<int32_t> n) {
			val<Pod> pod = makePod(1, 2);
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				pod = swapFields(pod);
			}
			return digits(pod);
		});
		CHECK(alternating(0) == 12);
		CHECK(alternating(1) == 21);
		CHECK(alternating(2) == 12);
		CHECK(alternating(5) == 21);

		auto swapped = stage.registerFunction(+[](val<int32_t> n) {
			val<Pod> a = makePod(1, 2);
			val<Pod> b = makePod(3, 4);
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				std::swap(a, b);
				a.get(&Pod::x) += 1;
			}
			return digits(a) * 100 + digits(b);
		});
		CHECK(swapped(0) == 1234);
		CHECK(swapped(1) == 4412);
		CHECK(swapped(3) == 5422);
	});
}

TEST_CASE("Trivially copyable structs in branches, helpers and vectors", "[struct]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto selected = stage.registerFunction(+[](val<bool> first) {
			val<Pod> a = makePod(1, 2);
			val<Pod> b = makePod(3, 4);
			val<Pod> result;
			if (first) {
				result = a;
			} else {
				result = std::move(b);
			}
			invoke(+[](Pod* p) noexcept { p->x += 5; }, &result);
			return digits(result) * 100 + digits(a);
		});
		CHECK(selected(true) == 6212);
		CHECK(selected(false) == 8412);

		auto grown = stage.registerFunction(+[](val<int32_t> x) {
			std::vector<val<Pod>> pods;
			for (static_val<int> i = 0; i < 5; ++i) {
				pods.push_back(makePod(x + i, 0));
			}
			pods.erase(pods.begin() + 1);
			pods.insert(pods.begin(), makePod(9, 0));
			val<int32_t> result = 0;
			for (static_val<size_t> i = 0; i < pods.size(); ++i) {
				result = result * 10 + pods[i].get(&Pod::x);
			}
			return result;
		});
		CHECK(grown(1) == 91345);
	});
}

// ---------------------------------------------------------------------------------------------------------------------
// Structs with constructors and a destructor
// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("A struct with a destructor is constructed and destroyed once", "[struct]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto constructed = stage.registerFunction(+[](val<int32_t> x) {
			val<Counted> defaulted;
			val<Counted> object(x);
			val<Counted> copy = object;
			object.set(&Counted::id, 5);
			copy.set(&Counted::extra, 6);
			return idOf(defaulted) * 1000 + idOf(object) * 100 + idOf(copy) * 10 + object.get(&Counted::extra);
		});
		checkBalanced(3, [&] { CHECK(constructed(2) == -1000 + 500 + 20); });

		auto assigned = stage.registerFunction(+[](val<int32_t> x) {
			val<Counted> a(x);
			val<Counted> b(x + 1);
			val<Counted>& alias = a;
			a = alias;
			b = a;
			a.set(&Counted::id, 7);
			return idOf(a) * 10 + idOf(b);
		});
		checkBalanced(2, [&] { CHECK(assigned(3) == 73); });

		auto moved = stage.registerFunction(+[](val<int32_t> x) {
			val<Counted> a(x);
			val<Counted> b = std::move(a);
			val<Counted> c(x + 1);
			c = std::move(b);
			val<Counted>& alias = c;
			c = std::move(alias);
			return idOf(c);
		});
		checkBalanced(3, [&] { CHECK(moved(3) == 3); });
	});
}

TEST_CASE("A moved-from struct is assigned again", "[struct]") {
	testing::forEachStage([](testing::Stage& stage) {
		// by a copy: the source gets storage of its own, and does not write into the object it was moved to
		auto copied = stage.registerFunction(+[](val<int32_t> x) {
			val<Counted> a(x);
			val<Counted> other(x + 1);
			val<Counted> b = std::move(a);
			a = other;
			a.set(&Counted::extra, 9);
			return idOf(a) * 1000 + idOf(b) * 100 + idOf(other) * 10 + b.get(&Counted::extra);
		});
		checkBalanced(3, [&] { CHECK(copied(1) == 2120); });

		auto movedInto = stage.registerFunction(+[](val<int32_t> x) {
			val<Counted> a(x);
			val<Counted> other(x + 1);
			val<Counted> b = std::move(a);
			a = std::move(other);
			a.set(&Counted::extra, 9);
			return idOf(a) * 100 + idOf(b) * 10 + b.get(&Counted::extra);
		});
		checkBalanced(3, [&] { CHECK(movedInto(1) == 210); });

		auto swapped = stage.registerFunction(+[](val<int32_t> n) {
			val<Counted> a(val<int32_t>(1));
			val<Counted> b(val<int32_t>(2));
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				std::swap(a, b);
				a.get(&Counted::id) += 2;
			}
			return idOf(a) * 10 + idOf(b);
		});
		checkBalanced(2, [&] { CHECK(swapped(0) == 12); });
		checkBalanced(3, [&] { CHECK(swapped(1) == 41); });
		checkBalanced(6, [&] { CHECK(swapped(4) == 56); });
	});
}

namespace {

val<Counted> makeCounted(val<int32_t> id) {
	val<Counted> result(id);
	result.set(&Counted::extra, id * 2);
	return result;
}

val<Counted> largerOf(val<int32_t> x, val<int32_t> y) {
	val<Counted> first(x);
	val<Counted> second(y);
	if (x > y) {
		return first;
	}
	return second;
}

} // namespace

TEST_CASE("Structs with a destructor in loops, branches and helpers", "[struct]") {
	testing::forEachStage([](testing::Stage& stage) {
		auto inLoop = stage.registerFunction(+[](val<int32_t> n) {
			val<Counted> last;
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				val<Counted> current = makeCounted(i);
				if (i % 2 == 0) {
					last = current;
				} else {
					val<Counted> moved = std::move(current);
					last.get(&Counted::extra) += moved.get(&Counted::extra);
				}
			}
			return idOf(last) * 100 + last.get(&Counted::extra);
		});
		checkBalanced(1, [&] { CHECK(inLoop(0) == -100); });
		checkBalanced(2, [&] { CHECK(inLoop(1) == 0); });
		checkBalanced(7, [&] { CHECK(inLoop(4) == 200 + 4 + 6); });

		auto inBranch = stage.registerFunction(+[](val<int32_t> x) {
			val<int32_t> result = 0;
			if (x > 0) {
				val<Counted> object(x);
				result = idOf(object);
			} else if (x < 0) {
				val<Counted> object = makeCounted(x);
				val<Counted> copy = object;
				result = copy.get(&Counted::extra);
			}
			return result;
		});
		checkBalanced(1, [&] { CHECK(inBranch(3) == 3); });
		checkBalanced(2, [&] { CHECK(inBranch(-3) == -6); });
		checkBalanced(0, [&] { CHECK(inBranch(0) == 0); });

		auto returned = stage.registerFunction(+[](val<int32_t> x, val<int32_t> y) {
			val<Counted> larger = largerOf(x, y);
			return idOf(larger);
		});
		checkBalanced(3, [&] { CHECK(returned(3, 8) == 8); });
		checkBalanced(3, [&] { CHECK(returned(8, 3) == 8); });
	});
}

namespace {

auto vectorOfStructs(val<int32_t> x) {
	std::vector<val<Counted>> objects;
	for (static_val<int> i = 0; i < 5; ++i) {
		objects.emplace_back(x + i);
	}
	objects.pop_back();
	objects.erase(objects.begin());
	objects.push_back(makeCounted(x + 8));
	val<int32_t> result = 0;
	for (static_val<size_t> i = 0; i < objects.size(); ++i) {
		result = result * 10 + objects[i].get(&Counted::id);
	}
	return result;
}

} // namespace

// A vector of structs with a destructor. It is moved 7 times by the growth to 8 elements, and made and moved by the
// push_back.
PROGRAM_TEST("struct-tests/vectorOfStructs", vectorOfStructs) {
	checkBalanced(5 + 7 + 2, [&] { CHECK(f(1) == 2349); });
}

namespace {

/// Its move can throw, so a std::vector that grows copies its elements.
struct Copied : Counted {
	Copied(int32_t id) noexcept : Counted(id) {
	}
	Copied(const Copied& other) noexcept(false) = default;
	Copied& operator=(const Copied& other) noexcept(false) = default;
};
static_assert(std::is_nothrow_move_constructible_v<val<Counted>>);
static_assert(!std::is_nothrow_move_constructible_v<val<Copied>>);

/// The vector moves or copies, and destroys, all its elements at one call site each, in loops that are not unrolled.
template <typename T>
auto growingVector(val<int32_t> x) {
	std::vector<val<T>> objects;
	for (static_val<int> i = 0; i < 9; ++i) {
		objects.emplace_back(x + i);
	}
	std::vector<val<T>> copies = objects;
	copies.erase(copies.begin() + 1, copies.begin() + 3);
	val<int32_t> result = 0;
	for (static_val<size_t> i = 0; i < copies.size(); ++i) {
		result = result * 10 + copies[i].get(&T::id);
	}
	return result;
}

} // namespace

PROGRAM_TEST("struct-tests/growingVectorMoves", growingVector<Counted>) {
	checkBalanced(9 + 15 + 9, [&] { CHECK(f(1) == 1456789); });
}

PROGRAM_TEST("struct-tests/growingVectorCopies", growingVector<Copied>) {
	checkBalanced(9 + 15 + 9, [&] { CHECK(f(1) == 1456789); });
}

namespace {

/// The body of a loop has one stack slot for `candidate`: an object that outlives the iteration cannot take it over.
auto moveOutOfLoop(val<int32_t> n) {
	val<Counted> best(val<int32_t>(-1));
	for (val<int32_t> i = 0; i < n; i = i + 1) {
		val<Counted> candidate((i * 7) % 5);
		if (candidate.get(&Counted::id) > best.get(&Counted::id)) {
			best = std::move(candidate);
		}
	}
	return idOf(best);
}

auto moveOnOnePath(val<int32_t> x) {
	val<Counted> a(x);
	val<Counted> b(x + 1);
	if (x > 5) {
		a = std::move(b);
	}
	if (x > 10) {
		val<Counted> c = std::move(a);
		b = c;
	}
	return idOf(a) * 100 + idOf(b);
}

auto moveInExplicitIf(val<int32_t> x) {
	val<Counted> a(x);
	val<Counted> b(x + 1);
	If(x > 5, [&] { a = std::move(b); }, [&] { val<Counted> c = std::move(a); });
	return idOf(a) * 100 + idOf(b);
}

auto moveInRegion(val<int32_t> x) {
	val<Counted> a(x);
	val<Counted> b(x + 1);
	region("move", [&] {
		if (x > 5) {
			a = std::move(b);
		} else {
			val<Counted> c = std::move(b);
			a = std::move(c);
			a.set(&Counted::extra, 1);
		}
	});
	return idOf(a) * 100 + idOf(b) + a.get(&Counted::extra);
}

} // namespace

PROGRAM_TEST("struct-tests/moveOutOfLoop", moveOutOfLoop) {
	checkBalanced(1, [&] { CHECK(f(0) == -1); });
	checkBalanced(2, [&] { CHECK(f(1) == 0); });
	checkBalanced(5, [&] { CHECK(f(4) == 4); });
	checkBalanced(9, [&] { CHECK(f(8) == 4); });
}

PROGRAM_TEST("struct-tests/moveOnOnePath", moveOnOnePath) {
	checkBalanced(2, [&] { CHECK(f(3) == 304); });
	checkBalanced(2, [&] { CHECK(f(7) == 808); });
	checkBalanced(3, [&] { CHECK(f(20) == 2121); });
}

PROGRAM_TEST("struct-tests/moveInExplicitIf", moveInExplicitIf) {
	checkBalanced(3, [&] { CHECK(f(3) == 304); });
	checkBalanced(2, [&] { CHECK(f(7) == 808); });
}

PROGRAM_TEST("struct-tests/moveInRegion", moveInRegion) {
	checkBalanced(3, [&] { CHECK(f(3) == 405); });
	checkBalanced(2, [&] { CHECK(f(7) == 808); });
}

namespace {

struct Unique {
	std::unique_ptr<int32_t> value;
	explicit Unique(int32_t value) : value(std::make_unique<int32_t>(value)) {
	}
};

auto moveOnlyStruct(val<int32_t> x) {
	val<Unique> a(x);
	val<Unique> b = std::move(a);
	a = val<Unique>(x + 1);
	std::swap(a, b);
	const auto read = +[](Unique* u) noexcept {
		return *u->value;
	};
	return invoke(read, &a) * 100 + invoke(read, &b);
}

} // namespace

// A type without a copy constructor.
PROGRAM_TEST("struct-tests/moveOnlyStruct", moveOnlyStruct) {
	CHECK(f(3) == 304);
}

namespace {

auto selfPointingStructMoved(val<int32_t> n) {
	val<Text> text(n, 'a');
	val<Text> moved = std::move(text);
	val<Text> copy = moved;
	invoke(+[](Text* t) { t->text += "bc"; }, &copy);
	std::swap(moved, copy);
	val<Text> assigned;
	assigned = copy;
	text = moved;
	return length(assigned) * 10000 + length(copy) * 100 + length(text);
}

} // namespace

// A struct that points into itself is moved.
PROGRAM_TEST("struct-tests/selfPointingStructMoved", selfPointingStructMoved) {
	CHECK(f(3) == 30305);
	CHECK(f(40) == 404042);
}

TEST_CASE("A moved struct is destroyed once when a later call throws", "[struct]") {
	testing::forEachStage([](testing::Stage& stage) {
		constexpr auto throwIf = +[](bool fails) {
			if (fails) {
				throw std::runtime_error("expected");
			}
		};
		auto movedOnce = stage.registerFunction(+[](val<int32_t> x, val<bool> fails) {
			val<Counted> a(x);
			val<Counted> b = std::move(a);
			invoke(throwIf, fails);
			return idOf(b);
		});
		checkBalanced(2, [&] { CHECK_THROWS_AS(movedOnce(1, true), std::runtime_error); });
		checkBalanced(2, [&] { CHECK(movedOnce(1, false) == 1); });

		auto reassigned = stage.registerFunction(+[](val<int32_t> x, val<bool> fails) {
			val<Counted> other(x + 1);
			val<Counted> a(x);
			val<Counted> b = std::move(a);
			a = other;
			invoke(throwIf, fails);
			return idOf(a) * 10 + idOf(b);
		});
		checkBalanced(3, [&] { CHECK_THROWS_AS(reassigned(1, true), std::runtime_error); });
		checkBalanced(3, [&] { CHECK(reassigned(1, false) == 21); });

		auto swapped = stage.registerFunction(+[](val<int32_t> x, val<bool> fails) {
			val<Counted> a(x);
			val<Counted> b(x + 1);
			std::swap(a, b);
			invoke(throwIf, fails);
			return idOf(a) * 10 + idOf(b);
		});
		checkBalanced(3, [&] { CHECK_THROWS_AS(swapped(1, true), std::runtime_error); });
		checkBalanced(3, [&] { CHECK(swapped(1, false) == 21); });

		auto inLoop = stage.registerFunction(+[](val<int32_t> n, val<int32_t> failing) {
			val<Counted> outer(n);
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				val<Counted> a(i);
				val<Counted> b = std::move(a);
				a = b;
				invoke(throwIf, i == failing);
			}
			return idOf(outer);
		});
		checkBalanced(5, [&] { CHECK_THROWS_AS(inLoop(4, 1), std::runtime_error); });
		checkBalanced(9, [&] { CHECK(inLoop(4, 4) == 4); });
	});
}

} // namespace nautilus::engine
