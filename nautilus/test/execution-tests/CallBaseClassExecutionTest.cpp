#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_func.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdint>

// A val<Derived*> passed for a Base* where the base class lies at another address than the object: the call converts
// the pointer as C++ does. A null pointer stays null.

namespace nautilus::engine {

namespace {

struct Named {
	int32_t name = 11;
};
struct Counted {
	int32_t count = 22;
	int32_t next(int8_t step) {
		return count += step;
	}
	int32_t current() const noexcept {
		return count;
	}
};
struct Tagged {
	int32_t tag = 33;
};
struct Item : Named, Counted, virtual Tagged {
	int32_t own = 44;
};
struct Plain : Named, Counted {};

int32_t countOf(const Counted* counted) {
	return counted == nullptr ? -1 : counted->count;
}
int32_t countOfNoexcept(Counted* counted) noexcept {
	return counted == nullptr ? -1 : counted->count;
}
int32_t nameOf(const Named* named) {
	return named == nullptr ? -1 : named->name;
}
int32_t tagOf(Tagged* tagged) {
	return tagged->tag;
}

auto addressOf = NautilusFunction {"base_class_address",
                                   [](val<const Counted*> counted) { return static_cast<val<const void*>>(counted); }};

} // namespace

TEST_CASE("Pointers to a base class as arguments of a call", "[call-argument]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f =
		    engine.registerFunction(+[](val<Plain*> item, val<int32_t (*)(const Counted*)> callee, val<int32_t*> out) {
			    out[0] = invoke(countOf, item);
			    out[1] = invoke(countOfNoexcept, item);
			    out[2] = invoke(nameOf, item);
			    out[3] = callee(item);
			    out[4] = invoke(+[](Plain* p) { return countOf(p); }, item); // the pointer itself is unchanged
			    return addressOf(item);
		    });
		Plain item;
		std::array<int32_t, 5> out {};
		CHECK(f(&item, countOf, out.data()) == static_cast<const Counted*>(&item));
		CHECK(out == std::array<int32_t, 5> {22, 22, 11, 22, 22});
		CHECK(f(nullptr, countOf, out.data()) == nullptr);
		CHECK(out == std::array<int32_t, 5> {-1, -1, -1, -1, -1});

		auto elements = engine.registerFunction(+[](val<Plain**> items, val<int32_t> i) {
			return invoke(countOf, items[i]) * 100 + invoke(nameOf, *items);
		});
		std::array<Plain*, 2> items {&item, nullptr};
		CHECK(elements(items.data(), 0) == 2211);
		CHECK(elements(items.data(), 1) == -89);

		auto virtualBase = engine.registerFunction(
		    +[](val<Item*> i) { return invoke(tagOf, i) * 1000 + invoke(countOf, i) + invoke(nameOf, i); });
		Item derived;
		CHECK(virtualBase(&derived) == 33033);
	});
}

TEST_CASE("Member functions of a base class", "[call-argument][member-function]") {
	testing::forEachBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(+[](val<Item*> item, val<int32_t> step) {
			memberFunc<&Counted::next>()(item, step);
			val<int32_t> next = memberFunc<&Counted::next>()(item, 1);
			return next * 100 + memberFunc<&Counted::current>()(item);
		});
		Item item;
		CHECK(f(&item, 256 + 2) == 2525);
		CHECK(item.count == 25);
		CHECK(item.name == 11);
	});
}

} // namespace nautilus::engine
