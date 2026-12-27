// Constant data (M2.6) on the direct NIR tracer: what the module holds and what the conversion folds.
#include "NirTestUtil.hpp"
#include "nautilus/data.hpp"
#include <catch2/catch_all.hpp>

using namespace nautilus;
using namespace nautilus::testing;

namespace {

const int32_t kTable[6] = {11, 22, 33, 44, 55, 66};

val<int32_t> constDataFixed() {
	val<const int32_t*> table = constData(kTable);
	return table[1] + table[4];
}

val<int32_t> constDataLookup(val<int32_t> i) {
	val<const int32_t*> table = constData(kTable);
	return table[i];
}

} // namespace

TEST_CASE("constData: the table is a data object and loads at constant offsets fold", "[nir-tracer][frontend]") {
	common::Arena arena;
	auto module = traceToNir(engine::details::createFunctionWrapper(constDataFixed), arena);
	REQUIRE(module.data.size() == 1);
	REQUIRE(module.data[0].size == sizeof(kTable));
	REQUIRE(module.data[0].align == alignof(int32_t));
	auto converted = conversion::convert(module);
	const auto text = nir::print(converted);
	INFO(text);
	// 22 + 55 = 77: both loads read the data object and the addition folds
	CHECK(text.find("load") == std::string::npos);
	CHECK(text.find("77") != std::string::npos);
	CHECK(nirProblems(converted) == "");
}

TEST_CASE("constData: a load at a runtime index stays a load of the data object", "[nir-tracer][frontend]") {
	common::Arena arena;
	auto module = traceToNir(engine::details::createFunctionWrapper(constDataLookup), arena);
	auto converted = conversion::convert(module);
	const auto text = nir::print(converted);
	INFO(text);
	CHECK(text.find("data.addr") != std::string::npos);
	CHECK(text.find("load") != std::string::npos);
	CHECK(text.find("ptr.const") == std::string::npos);
}

TEST_CASE("constData: the data does not depend on the host array", "[nir-tracer][frontend]") {
	static int32_t mutableTable[3] = {1, 2, 3};
	auto function = +[]() -> val<int32_t> {
		val<const int32_t*> table = constData(std::span<const int32_t>(mutableTable, 3));
		return table[0] + table[2];
	};
	common::Arena arena;
	auto module = traceToNir(engine::details::createFunctionWrapper(function), arena);
	mutableTable[0] = 100;
	mutableTable[2] = 200;
	const auto text = nir::print(conversion::convert(module));
	INFO(text);
	CHECK(text.find("4") != std::string::npos);
	CHECK(module.pointers.empty());
	mutableTable[0] = 1;
	mutableTable[2] = 3;
}
