#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/function.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <type_traits>

/// Conversions of val<T*>: between pointer types, to and from integers, and between a class and its base classes, where
/// C++ moves the address by the offset of the base.
namespace nautilus::engine {

namespace {

struct FirstBase {
	int32_t first;
};
struct SecondBase {
	int32_t second;
	int64_t wide;
};
struct ThirdBase {
	int32_t third;
	int32_t* pointer;
	bool flag;
};
struct Middle : FirstBase, SecondBase {
	int32_t middle;
};
struct Derived : Middle, ThirdBase {
	int32_t own;
};

struct EmptyBase {};
struct WithEmptyBase : EmptyBase, SecondBase {
	int32_t own;
};

/// A base without a virtual function lies behind the virtual table pointer.
struct Polymorphic : FirstBase {
	virtual ~Polymorphic() = default;
	int32_t own = 0;
};

struct Root {
	int32_t root = 0;
};
struct VirtualLeft : virtual Root {
	int32_t left = 0;
};
struct VirtualRight : virtual Root {
	int32_t right = 0;
};
struct Diamond : VirtualLeft, VirtualRight {
	int32_t own = 0;
};

struct Incomplete;

template <typename To, typename From>
val<To> implicitCast(val<From> pointer) {
	val<To> result = pointer;
	return result;
}

template <typename To, typename From>
val<To> explicitCast(val<From> pointer) {
	return static_cast<val<To>>(pointer);
}

/// The conversion of @p From to @p To, traced, for an object and for a null pointer.
template <typename To, typename From>
void checkCast(NautilusEngine& engine, From pointer) {
	auto cast = engine.registerFunction(explicitCast<To, From>);
	CHECK(cast(pointer) == static_cast<To>(pointer));
	CHECK(cast(nullptr) == nullptr);
	static_assert(std::is_convertible_v<val<From>, val<To>> == std::is_convertible_v<From, To>);
	if constexpr (std::is_convertible_v<From, To>) {
		auto convert = engine.registerFunction(implicitCast<To, From>);
		CHECK(convert(pointer) == pointer);
		CHECK(convert(nullptr) == nullptr);
	}
}

Derived makeDerived() {
	Derived derived {};
	derived.first = 1;
	derived.second = 2;
	derived.wide = 3;
	derived.middle = 4;
	derived.third = 5;
	derived.own = 6;
	return derived;
}

} // namespace

TEST_CASE("Casts between pointer types keep the address", "[pointer][cast]") {
	int32_t object = 0x01020304;
	int32_t* pointer = &object;
	testing::forEachBackend([&](NautilusEngine& engine) {
		checkCast<void*>(engine, pointer);
		checkCast<const void*>(engine, pointer);
		checkCast<const int32_t*>(engine, pointer);
		checkCast<int32_t*>(engine, static_cast<void*>(pointer));
		checkCast<const int32_t*>(engine, static_cast<const void*>(pointer));
		checkCast<const void*>(engine, static_cast<void*>(pointer));
		checkCast<void*>(engine, &pointer);

		// what a reinterpret_cast or a const_cast does in C++
		CHECK(engine.registerFunction(explicitCast<uint8_t*, int32_t*>)(pointer) ==
		      reinterpret_cast<uint8_t*>(pointer));
		CHECK(engine.registerFunction(explicitCast<double*, int32_t*>)(pointer) == reinterpret_cast<double*>(pointer));
		CHECK(engine.registerFunction(explicitCast<int32_t*, const int32_t*>)(pointer) == pointer);
		CHECK(engine.registerFunction(explicitCast<Derived*, void*>)(pointer) == reinterpret_cast<Derived*>(pointer));
		CHECK(engine.registerFunction(explicitCast<Incomplete*, Derived*>)(reinterpret_cast<Derived*>(pointer)) ==
		      reinterpret_cast<Incomplete*>(pointer));

		// the bytes of an object, through the cast pointer
		auto sumOfBytes = engine.registerFunction(+[](val<int32_t*> p) {
			val<const void*> erased = p;
			auto bytes = static_cast<val<const uint8_t*>>(erased);
			val<int32_t> sum = 0;
			for (val<int32_t> i = 0; i < 4; i = i + 1) {
				sum = sum + val<uint8_t>(bytes[i]);
			}
			return sum;
		});
		CHECK(sumOfBytes(pointer) == 10);
	});
}

TEST_CASE("Raw pointers and nullptr initialize and assign a pointer", "[pointer][cast]") {
	static int32_t object = 5;
	static Derived derived = makeDerived();
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto assigned = engine.registerFunction(+[](val<bool> raw) {
			val<const int32_t*> p;
			val<void*> v = nullptr;
			if (raw) {
				p = &object;
				v = &object;
			} else {
				p = nullptr;
			}
			return v == p;
		});
		CHECK(assigned(true));
		CHECK(assigned(false));
		auto value = engine.registerFunction(+[] {
			val<const int32_t*> p = &object;
			val<const SecondBase*> base = &derived;
			return val<int32_t>(*p) * 10 + base.get(&SecondBase::second);
		});
		CHECK(value() == 52);
	});
}

TEST_CASE("Pointers convert to integers and back", "[pointer][cast]") {
	int32_t object = 42;
	int32_t* pointer = &object;
	const auto address = reinterpret_cast<uintptr_t>(pointer);
	testing::forEachBackend([&](NautilusEngine& engine) {
		CHECK(engine.registerFunction(+[](val<int32_t*> p) { return static_cast<val<uint64_t>>(p); })(pointer) ==
		      address);
		CHECK(engine.registerFunction(+[](val<const void*> p) { return static_cast<val<int64_t>>(p); })(pointer) ==
		      static_cast<int64_t>(address));
		// a narrower integer has the low bits of the address
		CHECK(engine.registerFunction(+[](val<int32_t*> p) { return static_cast<val<uint32_t>>(p); })(pointer) ==
		      static_cast<uint32_t>(address));
		CHECK(engine.registerFunction(+[](val<int32_t*> p) { return static_cast<val<uint8_t>>(p); })(pointer) ==
		      static_cast<uint8_t>(address));
		CHECK(engine.registerFunction(+[](val<int32_t*> p) { return static_cast<val<uint64_t>>(p); })(nullptr) == 0);

		auto roundTrip = engine.registerFunction(+[](val<int32_t*> p) {
			auto bits = static_cast<val<uintptr_t>>(p);
			auto tagged = bits | uintptr_t {1};
			auto back = static_cast<val<int32_t*>>((tagged & ~uintptr_t {7}) | (bits & uintptr_t {6}));
			return val<int32_t>(*back);
		});
		CHECK(roundTrip(pointer) == 42);

		auto fromInteger = engine.registerFunction(+[](val<uint64_t> bits) { return static_cast<val<void*>>(bits); });
		CHECK(fromInteger(address) == pointer);
		CHECK(fromInteger(0) == nullptr);
		CHECK(fromInteger(~uint64_t {0}) == reinterpret_cast<void*>(~uintptr_t {0}));

		auto aligned = engine.registerFunction(
		    +[](val<uint8_t*> p) { return (static_cast<val<uintptr_t>>(p) & uintptr_t {3}) == uintptr_t {0}; });
		auto* bytes = reinterpret_cast<uint8_t*>(pointer);
		CHECK(aligned(bytes));
		CHECK_FALSE(aligned(bytes + 1));
	});
}

TEST_CASE("Casts to a base class move the address to the base", "[pointer][cast]") {
	Derived derived = makeDerived();
	WithEmptyBase withEmptyBase {};
	Polymorphic polymorphic;
	REQUIRE(static_cast<void*>(static_cast<ThirdBase*>(&derived)) != &derived);
	REQUIRE(static_cast<void*>(static_cast<FirstBase*>(&polymorphic)) != &polymorphic);
	testing::forEachBackend([&](NautilusEngine& engine) {
		checkCast<FirstBase*>(engine, &derived);
		checkCast<SecondBase*>(engine, &derived);
		checkCast<ThirdBase*>(engine, &derived);
		checkCast<const ThirdBase*>(engine, &derived);
		checkCast<const ThirdBase*>(engine, static_cast<const Derived*>(&derived));
		checkCast<Middle*>(engine, &derived);
		checkCast<void*>(engine, &derived); // the address of the whole object
		checkCast<EmptyBase*>(engine, &withEmptyBase);
		checkCast<SecondBase*>(engine, &withEmptyBase);
		checkCast<FirstBase*>(engine, &polymorphic);
	});
}

TEST_CASE("Casts from a base class move the address back to the object", "[pointer][cast]") {
	Derived derived = makeDerived();
	WithEmptyBase withEmptyBase {};
	Polymorphic polymorphic;
	testing::forEachBackend([&](NautilusEngine& engine) {
		checkCast<Derived*>(engine, static_cast<FirstBase*>(&derived));
		checkCast<Derived*>(engine, static_cast<SecondBase*>(&derived));
		checkCast<Derived*>(engine, static_cast<ThirdBase*>(&derived));
		checkCast<const Derived*>(engine, static_cast<const ThirdBase*>(&derived));
		checkCast<WithEmptyBase*>(engine, static_cast<SecondBase*>(&withEmptyBase));
		checkCast<Polymorphic*>(engine, static_cast<FirstBase*>(&polymorphic));
	});
}

TEST_CASE("Casts to a virtual base class read where it lies from the object", "[pointer][cast]") {
	Diamond diamond;
	VirtualLeft left;
	const VirtualLeft* leftOfDiamond = &diamond;
	const auto distance = [](const VirtualLeft* object) {
		return reinterpret_cast<const char*>(static_cast<const Root*>(object)) - reinterpret_cast<const char*>(object);
	};
	REQUIRE(distance(leftOfDiamond) != distance(&left));
	testing::forEachBackend([&](NautilusEngine& engine) {
		checkCast<Root*>(engine, &diamond);
		checkCast<VirtualLeft*>(engine, &diamond);
		checkCast<VirtualRight*>(engine, &diamond);
		checkCast<Diamond*>(engine, static_cast<VirtualRight*>(&diamond));
		// one traced cast, two classes of object
		auto root = engine.registerFunction(implicitCast<const Root*, const VirtualLeft*>);
		CHECK(root(leftOfDiamond) == static_cast<const Root*>(leftOfDiamond));
		CHECK(root(&left) == static_cast<const Root*>(&left));
	});
}

TEST_CASE("Assigning a pointer to a derived class", "[pointer][cast]") {
	static Derived derived = makeDerived();
	static SecondBase other {20, 30};
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto assigned = engine.registerFunction(+[](val<Derived*> d, val<SecondBase*> b, val<int32_t> choice) {
			val<const SecondBase*> selected = b;
			if (choice == 1) {
				selected = d;
			} else if (choice == 2) {
				selected = &derived;
			}
			return selected;
		});
		CHECK(assigned(&derived, &other, 0) == &other);
		CHECK(assigned(&derived, &other, 1) == &derived);
		CHECK(assigned(&derived, &other, 2) == &derived);
		CHECK(assigned(nullptr, &other, 1) == nullptr);

		// the cast pointer and its source are two variables
		auto independent = engine.registerFunction(+[](val<Derived*> d, val<int32_t> n) {
			val<int32_t> result = 0;
			for (val<int32_t> i = 0; i < n; i = i + 1) {
				val<ThirdBase*> third = d + i;
				third += 0;
				result = result * 10 + third.get(&ThirdBase::third);
				third = nullptr;
				result = result * 10 + (d + i).get(&Derived::own);
			}
			return result;
		});
		std::array<Derived, 2> objects {makeDerived(), makeDerived()};
		objects[1].third = 7;
		objects[1].own = 8;
		CHECK(independent(objects.data(), 2) == 5678);
	});
}

TEST_CASE("Comparisons of pointers to a class and its base", "[pointer][cast]") {
	static std::array<Derived, 2> objects {};
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto compare = engine.registerFunction(+[](val<Derived*> d, val<const ThirdBase*> b, val<bool*> out) {
			out[0] = d == b;
			out[1] = b != d;
			out[2] = d < b;
			out[3] = b >= d;
			out[4] = d == static_cast<const ThirdBase*>(&objects[1]);
			out[5] = &objects[1] == b;
		});
		const std::array<Derived*, 3> pointers {&objects[0], &objects[1], nullptr};
		for (Derived* d : pointers) {
			for (Derived* e : pointers) {
				const ThirdBase* b = e;
				std::array<bool, 6> out {};
				compare(d, b, out.data());
				CHECK(out[0] == (d == b));
				CHECK(out[1] == (b != d));
				if (d != nullptr && b != nullptr) {
					CHECK(out[2] == (d < b));
					CHECK(out[3] == (b >= d));
				}
				CHECK(out[4] == (d == &objects[1]));
				CHECK(out[5] == (b == &objects[1]));
			}
		}
	});
}

TEST_CASE("Fields of a base class", "[pointer][cast]") {
	testing::forEachBackend([&](NautilusEngine& engine) {
		Derived derived = makeDerived();
		// `&Derived::second` is a pointer to a member of SecondBase
		static_assert(std::is_same_v<decltype(&Derived::second), int32_t SecondBase::*>);
		auto read = engine.registerFunction(+[](val<const Derived*> d) {
			val<int32_t> result = d.get(&Derived::first);
			result = result * 10 + d.get(&Derived::second);
			result = result * 10 + static_cast<val<int32_t>>(d.get(&Derived::wide));
			result = result * 10 + d.get(&Derived::middle);
			result = result * 10 + d.get(&ThirdBase::third);
			result = result * 10 + d.get(&Derived::own);
			return result;
		});
		CHECK(read(&derived) == 123456);

		int32_t target = 0;
		auto write = engine.registerFunction(+[](val<Derived*> d, val<int32_t> value, val<int32_t*> pointer) {
			d.set(&Derived::first, value);
			d.set(&Derived::second, value + 1);
			d.set(&Derived::wide, int64_t {-1});
			d.set(&Derived::third, 9);
			d.set(&Derived::pointer, pointer);
			d.get(&Derived::flag) = true;
		});
		write(&derived, 70, &target);
		CHECK(derived.first == 70);
		CHECK(derived.second == 71);
		CHECK(derived.wide == -1);
		CHECK(derived.middle == 4);
		CHECK(derived.third == 9);
		CHECK(derived.pointer == &target);
		CHECK(derived.flag);
		CHECK(derived.own == 6);

		Polymorphic polymorphic;
		auto writePolymorphic = engine.registerFunction(+[](val<Polymorphic*> p) {
			p.set(&Polymorphic::first, 3);
			p.set(&Polymorphic::own, 4);
			return p.get(&Polymorphic::first) + p.get(&Polymorphic::own);
		});
		CHECK(writePolymorphic(&polymorphic) == 7);
		CHECK(polymorphic.first == 3);
		CHECK(polymorphic.own == 4);
	});
}

TEST_CASE("A cast pointer is the argument of a call", "[pointer][cast]") {
	Derived derived = makeDerived();
	testing::forEachBackend([&](NautilusEngine& engine) {
		auto call = engine.registerFunction(+[](val<Derived*> d) {
			val<SecondBase*> base = d;
			return invoke(+[](SecondBase* b) noexcept { return b->second * 10 + static_cast<int32_t>(b->wide); }, base);
		});
		CHECK(call(&derived) == 23);
	});
}

} // namespace nautilus::engine
