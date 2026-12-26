#include "nautilus/val.hpp"
#include "nautilus/val_base.hpp"
#include "nautilus/val_enum.hpp"
#include "nautilus/val_func.hpp"
#include "nautilus/val_ptr.hpp"
#include "nautilus/val_std.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>

// The library prints a Type only if it was built with the compiler (ENABLE_COMPILER).
template <>
struct Catch::StringMaker<nautilus::Type> {
	static std::string convert(nautilus::Type type) {
		return "Type " + std::to_string(static_cast<int>(type));
	}
};

// The queries of val_base (type, kind, width, identity) and isa / cast / dyn_cast, for every kind of val, through the
// static type and through a reference to the base class.

namespace nautilus {

namespace {

enum class Color : int16_t { Red, Green };
enum Unscoped : uint32_t { A, B };
struct Pair {
	int32_t a;
	bool b;
	int32_t* p;
	void (*f)(int);
};
using Function = int32_t (*)(int32_t, double);

enum class Kind { Bool, Integer, Float, Pointer };

template <typename Val>
void checkQueries(const Val& value, Type type, Kind kind, int bits) {
	static_assert(std::is_base_of_v<val_base, Val>);
	const val_base& base = value;
	const auto check = [&](const auto& v) {
		CHECK(v.getType() == type);
		CHECK(v.isType(type));
		CHECK_FALSE(v.isType(Type::v));
		CHECK(v.isBool() == (kind == Kind::Bool));
		CHECK(v.isInteger() == (kind == Kind::Integer));
		CHECK(v.isFloat() == (kind == Kind::Float));
		CHECK(v.isPointer() == (kind == Kind::Pointer));
		CHECK(int {v.getBitWidth()} == bits);
		CHECK(v.getTypeId() == typeIdOf<Val>());
	};
	CAPTURE(toString(type));
	check(value);
	check(base);
	CHECK(isa<Val>(value));
	CHECK(isa<Val>(&base));
	CHECK(&cast<Val>(base) == &value);
	CHECK(cast<Val>(&base) == &value);
	CHECK(dyn_cast<Val>(&base) == &value);
	// no other type
	using Other = std::conditional_t<std::is_same_v<Val, val<int32_t>>, val<uint32_t>, val<int32_t>>;
	CHECK_FALSE(isa<Other>(base));
	CHECK(dyn_cast<Other>(&base) == nullptr);

	// the mutable overloads
	Val copy = value;
	val_base* pointer = &copy;
	static_assert(std::is_same_v<decltype(cast<Val>(pointer)), Val*>);
	static_assert(std::is_same_v<decltype(cast<Val>(*pointer)), Val&>);
	static_assert(std::is_same_v<decltype(dyn_cast<Val>(pointer)), Val*>);
	static_assert(std::is_same_v<decltype(cast<Val>(base)), const Val&>);
	static_assert(std::is_same_v<decltype(dyn_cast<Val>(&base)), const Val*>);
	CHECK(cast<Val>(pointer) == &copy);
	CHECK(&cast<Val>(*pointer) == &copy);
	CHECK(dyn_cast<Val>(pointer) == &copy);
	CHECK(dyn_cast<Other>(pointer) == nullptr);
}

} // namespace

TEST_CASE("Type queries: arithmetic vals", "[val-base]") {
	checkQueries(val<int8_t>(-1), Type::i8, Kind::Integer, 8);
	checkQueries(val<int16_t>(-1), Type::i16, Kind::Integer, 16);
	checkQueries(val<int32_t>(-1), Type::i32, Kind::Integer, 32);
	checkQueries(val<int64_t>(-1), Type::i64, Kind::Integer, 64);
	checkQueries(val<uint8_t>(1), Type::ui8, Kind::Integer, 8);
	checkQueries(val<uint16_t>(1), Type::ui16, Kind::Integer, 16);
	checkQueries(val<uint32_t>(1), Type::ui32, Kind::Integer, 32);
	checkQueries(val<uint64_t>(1), Type::ui64, Kind::Integer, 64);
	checkQueries(val<char>('x'), std::is_signed_v<char> ? Type::i8 : Type::ui8, Kind::Integer, 8);
	checkQueries(val<float>(1), Type::f32, Kind::Float, 32);
	checkQueries(val<double>(1), Type::f64, Kind::Float, 64);
	// a bool is no integer here, and one byte wide
	checkQueries(val<bool>(true), Type::b, Kind::Bool, 8);
	checkQueries(val<bool>(), Type::b, Kind::Bool, 8);
	checkQueries(val<int32_t>(), Type::i32, Kind::Integer, 32);
}

TEST_CASE("Type queries: enums have the type of their underlying integer", "[val-base]") {
	val<Color> color = Color::Green;
	const val_base& base = color;
	CHECK(base.getType() == Type::i16);
	CHECK(base.isInteger());
	CHECK(int {base.getBitWidth()} == 16);
	CHECK(isa<val<Color>>(base));
	CHECK_FALSE(isa<val<int16_t>>(base)); // the same type in the trace, another val

	val<Unscoped> unscoped = B;
	const val_base& unscopedBase = unscoped;
	CHECK(unscopedBase.getType() == Type::ui32);
	CHECK(unscopedBase.isInteger());
	CHECK(dyn_cast<val<Unscoped>>(&unscopedBase) == &unscoped);
	CHECK(dyn_cast<val<Color>>(&unscopedBase) == nullptr);
}

TEST_CASE("Type queries: pointers", "[val-base]") {
	int32_t x = 0;
	int32_t* p = &x;
	Pair pair {};
	checkQueries(val<int32_t*>(p), Type::ptr, Kind::Pointer, 64);
	checkQueries(val<const int32_t*>(p), Type::ptr, Kind::Pointer, 64);
	checkQueries(val<int32_t**>(&p), Type::ptr, Kind::Pointer, 64);
	checkQueries(val<void*>(p), Type::ptr, Kind::Pointer, 64);
	checkQueries(val<bool*>(&pair.b), Type::ptr, Kind::Pointer, 64);
	checkQueries(val<Pair*>(&pair), Type::ptr, Kind::Pointer, 64);
	checkQueries(val<int32_t*>(nullptr), Type::ptr, Kind::Pointer, 64);
	checkQueries(val<Function>(nullptr), Type::ptr, Kind::Pointer, 64);
	checkQueries(val<void (*)() noexcept>(nullptr), Type::ptr, Kind::Pointer, 64);
}

TEST_CASE("Type queries: element references have the type of the element", "[val-base]") {
	double numbers[] = {1, 2};
	bool flags[] = {true, false};
	int32_t x = 0;
	int32_t* p = &x;
	Pair pair {};
	val<double*> numbersVal = numbers;
	val<bool*> flagsVal = flags;
	val<int32_t**> pointersVal = &p;
	val<Pair*> pairVal = &pair;
	checkQueries(numbersVal[1], Type::f64, Kind::Float, 64);
	checkQueries(*numbersVal, Type::f64, Kind::Float, 64);
	checkQueries(flagsVal[1], Type::b, Kind::Bool, 8);
	checkQueries(pairVal.get(&Pair::a), Type::i32, Kind::Integer, 32);
	checkQueries(pairVal.get(&Pair::p), Type::ptr, Kind::Pointer, 64);
	checkQueries(pairVal.get(&Pair::f), Type::ptr, Kind::Pointer, 64);
	const auto pointer = pointersVal[0];
	const val_base& pointerBase = pointer;
	CHECK(pointerBase.isPointer());
	CHECK(isa<val<int32_t*&>>(pointerBase));
	CHECK_FALSE(isa<val<int32_t*>>(pointerBase));
}

TEST_CASE("Type queries: structs are addressed by a pointer", "[val-base]") {
	const val<Pair> pair;
	const val_base& base = pair;
	CHECK(base.getType() == Type::ptr);
	CHECK(base.isPointer());
	CHECK_FALSE(base.isInteger());
	CHECK(int {base.getBitWidth()} == 64);
	CHECK(isa<val<Pair>>(base));
	CHECK_FALSE(isa<val<Pair*>>(base));
	CHECK(dyn_cast<val<Pair>>(&base) == &pair);
}

TEST_CASE("The type id tells vals of one Type apart", "[val-base]") {
	const std::vector<TypeId> ids {typeIdOf<val<int64_t>>(),        typeIdOf<val<int64_t*>>(),
	                               typeIdOf<val<const int64_t*>>(), typeIdOf<val<int64_t&>>(),
	                               typeIdOf<val<void*>>(),          typeIdOf<val<double*>>(),
	                               typeIdOf<val<Color>>(),          typeIdOf<val<int16_t>>(),
	                               typeIdOf<val<Pair>>(),           typeIdOf<val<Pair*>>(),
	                               typeIdOf<val<Function>>(),       typeIdOf<val<int32_t (*)(int32_t)>>(),
	                               typeIdOf<val<void (*)()>>(),     typeIdOf<val<void (*)() noexcept>>()};
	for (size_t i = 0; i < ids.size(); ++i) {
		CAPTURE(i);
		CHECK(std::count(ids.begin(), ids.end(), ids[i]) == 1);
	}
	CHECK(typeIdOf<val<int64_t>>() == typeIdOf<val<int64_t>>());
}

TEST_CASE("dyn_cast of a null pointer is null", "[val-base]") {
	CHECK(dyn_cast<val<int32_t>>(static_cast<val_base*>(nullptr)) == nullptr);
	CHECK(dyn_cast<val<int32_t>>(static_cast<const val_base*>(nullptr)) == nullptr);
}

TEST_CASE("Vals behind the base class", "[val-base]") {
	std::vector<std::unique_ptr<val_base>> row;
	row.push_back(std::make_unique<val<int32_t>>(3));
	row.push_back(std::make_unique<val<double>>(0.5));
	row.push_back(std::make_unique<val<bool>>(true));
	row.push_back(std::make_unique<val<int32_t>>(4));

	// a change through the cast pointer is one of the value itself
	*cast<val<int32_t>>(row[3].get()) += 10;
	val<double> sum = 0;
	for (const auto& column : row) {
		if (const auto* integer = dyn_cast<val<int32_t>>(column.get())) {
			sum += *integer;
		} else if (const auto* number = dyn_cast<val<double>>(column.get())) {
			sum += *number;
		} else {
			REQUIRE(column->isBool());
			sum += cast<val<bool>>(*column);
		}
	}
	CHECK(details::RawValueResolver<double>::getRawValue(sum) == 3 + 0.5 + 1 + 14);
}

} // namespace nautilus
