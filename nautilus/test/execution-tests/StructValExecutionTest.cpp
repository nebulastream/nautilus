#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/function.hpp"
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
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

/// Fields of val<S*> and val<S>, and the construction of a val<S>.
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

} // namespace

// ---------------------------------------------------------------------------------------------------------------------
// Fields
// ---------------------------------------------------------------------------------------------------------------------

namespace {

template <auto Member>
void checkField(NautilusEngine& engine, auto first, auto second) {
	static Fields object {};
	static Fields other {};
	object = {};
	other = {};
	using Field = std::remove_cvref_t<decltype(object.*Member)>;
	const Field a = static_cast<Field>(first);
	const Field b = static_cast<Field>(second);
	auto set = engine.registerFunction(+[](val<Fields*> p, val<Field> value) { p.set(Member, value); });
	auto get = engine.registerFunction(+[](val<const Fields*> p) { return val<Field>(p.get(Member)); });
	auto assign = engine.registerFunction(+[](val<Fields*> p, val<Field> value) { p.get(Member) = value; });
	auto copy = engine.registerFunction(+[](val<Fields*> to, val<const Fields*> from) {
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
	testing::forEachBackend([&](NautilusEngine& engine) {
		checkField<&Fields::flag>(engine, true, false);
		checkField<&Fields::i8>(engine, INT8_MIN, INT8_MAX);
		checkField<&Fields::u8>(engine, 200, UINT8_MAX);
		checkField<&Fields::i16>(engine, INT16_MIN, -1);
		checkField<&Fields::u16>(engine, 40000, UINT16_MAX);
		checkField<&Fields::i32>(engine, INT32_MIN, INT32_MAX);
		checkField<&Fields::u32>(engine, 3000000000u, UINT32_MAX);
		checkField<&Fields::i64>(engine, INT64_MIN, INT64_MAX);
		checkField<&Fields::u64>(engine, uint64_t {1} << 63, UINT64_MAX);
		checkField<&Fields::f32>(engine, -1.5f, std::numeric_limits<float>::infinity());
		checkField<&Fields::f64>(engine, -1.5, std::numeric_limits<double>::denorm_min());
		checkField<&Fields::pointer>(engine, &object, nullptr);
		checkField<&Fields::text>(engine, "text", nullptr);
		checkField<&Fields::erased>(engine, static_cast<void*>(&object), nullptr);
		checkField<&Fields::next>(engine, &next, nullptr);
		checkField<&Fields::far>(engine, -5, 5);
		checkField<&Fields::last>(engine, false, true);
	});
}

TEST_CASE("Setting a field converts the value like an assignment in C++", "[struct]") {
	static int32_t object = 0;
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto literals = engine.registerFunction(+[](val<Fields*> p) {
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

		auto traced = engine.registerFunction(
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
	testing::forEachBackend([&](NautilusEngine& engine) {
		std::array<Pod, 4> pods {{{1, 10}, {2, 20}, {3, 30}, {4, 40}}};
		auto sum = engine.registerFunction(+[](val<const Pod*> p, val<int32_t> n) {
			val<int64_t> result = 0;
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				result =
				    result * 100 + val<int64_t>((p + i).get(&Pod::y)) + static_cast<val<int64_t>>((p + i).get(&Pod::x));
			}
			return result;
		});
		CHECK(sum(pods.data(), 4) == 11223344);
		CHECK(sum(pods.data(), 0) == 0);

		auto update = engine.registerFunction(+[](val<Pod*> p, val<Pod*> end) {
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
	testing::forEachBackend([&](NautilusEngine& engine) {
		nodes[0].next = &nodes[1];
		nodes[1].next = &nodes[2];
		nodes[2].next = nullptr;
		for (int32_t i = 0; i < 3; ++i) {
			nodes[i].far = i + 1;
		}
		auto walk = engine.registerFunction(+[](val<const Fields*> node) {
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

		auto unlink = engine.registerFunction(+[](val<Fields*> node) {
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
	testing::forEachBackend([&](NautilusEngine& engine) {
		Outer outer {1, {2, 3}, {4, 5, 6, 7}};
		auto access = engine.registerFunction(+[](val<Outer*> p, val<int32_t> i) {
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

TEST_CASE("Fields of a const val", "[struct]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto read = engine.registerFunction(+[](val<int32_t> x) {
			val<Pod> object;
			object.set(&Pod::x, x);
			object.set(&Pod::y, object.get(&Pod::x));
			const val<Pod>& constant = object;
			static_assert(std::is_same_v<decltype(constant.get(&Pod::x)), val<const int32_t&>>);
			const val<Pod*> pointer = &object;
			pointer.get(&Pod::y) += 1;
			return static_cast<val<int64_t>>(constant.get(&Pod::x)) * 10 + val<int64_t>(constant.get(&Pod::y));
		});
		CHECK(read(4) == 45);
	});
}

// ---------------------------------------------------------------------------------------------------------------------
// Construction
// ---------------------------------------------------------------------------------------------------------------------

TEST_CASE("Constructor arguments are vals, elements, plain values and static_vals", "[struct]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		std::array<float, 2> floats {0.5f, 2.5f};
		auto number = engine.registerFunction(+[](val<float*> p, val<int32_t> i, val<int32_t> form) {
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

		auto mixed = engine.registerFunction(+[](val<int8_t> narrow, val<Converted*> out) {
			val<Converted> object(1.5, narrow, "text", Kind::Some);
			invoke(+[](Converted* to, Converted* from) noexcept { *to = *from; }, out, &object);
		});
		Converted out(0.0);
		mixed(-128, &out);
		CHECK(out.number == 1.5);
		CHECK(out.integer == -128);
		CHECK(std::string(out.text) == "text");
		CHECK(out.kind == Kind::Some);

		auto strings = engine.registerFunction(+[](val<int32_t> n) {
			val<Text> fromLiteral("literal");
			val<Text> repeated(n, 'x');
			val<Text> defaulted;
			return length(fromLiteral) * 1000 + length(repeated) * 10 + length(defaulted);
		});
		CHECK(strings(4) == 7040);
		CHECK(strings(50) == 7500);
	});
}

} // namespace nautilus::engine
