// The operations of other plugins in WebAssembly: intrinsics that become instructions, and extension operations that
// become their expansion or an import.
#include "ExecutionTest.hpp"
#include "WasmTestUtil.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/builtin/int128/int128.hpp"
#include "nautilus/std/bit.h"
#include "nautilus/std/cmath.h"
#include "nautilus/std/cstring.h"
#include "nautilus/vector.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>

namespace nautilus::wasm {
namespace {

// (GCC accepts the type in a pedantic build with this keyword only)
__extension__ using Int128 = __int128;

val<double> roundings(val<double> x) {
	return floor(x) + ceil(x) * 10.0 + trunc(x) * 100.0 + rint(x) * 1000.0 + sqrt(fabs(x)) +
	       copysign(val<double>(0.25), x);
}

val<uint64_t> bits(val<uint64_t> x, val<uint32_t> n) {
	const val<uint8_t> narrow = static_cast<val<uint8_t>>(n);
	val<uint64_t> result = countl_zero(x) + countr_zero(x) * 100 + popcount(x) * 10000;
	result = result + static_cast<val<uint64_t>>(countl_zero(narrow)) * 1000000;
	result = result + static_cast<val<uint64_t>>(countr_zero(narrow)) * 100000000;
	result = result ^ rotl(x, static_cast<val<uint64_t>>(n)) ^ static_cast<val<uint64_t>>(rotr(n, val<uint32_t>(5)));
	return result;
}

val<int64_t> copied(val<int64_t*> values) {
	nautilus::memcpy(values + 4, values, val<size_t>(32));
	nautilus::memset(values, val<int>(0), val<size_t>(8));
	return values[0] + values[4] * 10 + values[7];
}

val<int64_t> squares(val<const int64_t*> values) {
	auto v = val<vec<int64_t>>::Load(values);
	return (v * v + v).ReduceAdd();
}

val<int64_t> wideProduct(val<int64_t> a, val<int64_t> b) {
	const val<Int128> product = val<Int128>(a) * val<Int128>(b);
	return static_cast<val<int64_t>>(product >> 64) + static_cast<val<int64_t>>(product);
}

val<double> sine(val<double> x) {
	return sin(x);
}

} // namespace

TEST_CASE("Wasm: operations of plugins", "[wasm]") {
	engine::Options options;
	options.setOption("engine.backend", testing::availableBackends().back());
	const engine::NautilusEngine nautilusEngine(options);
	auto module = nautilusEngine.createModule();

	SECTION("intrinsics that are instructions") {
		module.registerFunction("roundings", roundings);
		module.registerFunction("bits", bits);
		module.registerFunction("copied", copied);
		auto compiled = module.compile();
		const auto wasm = compileModule(compiled);
		INFO(wasm.toString());
		CHECK(wasm.imports.empty());

		auto roundingsHere = compiled.getFunction<double(double)>("roundings");
		auto bitsHere = compiled.getFunction<uint64_t(uint64_t, uint32_t)>("bits");
		int64_t values[8] = {3, 4, 5, 6, 0, 0, 0, 0};
		const auto lines = callInNode(wasm, {"roundings(-6.25)", "roundings(2.5)", "bits(4080n, 18)", "bits(0n, 0)",
		                                     "copied(i64[3, 4, 5, 6, 0, 0, 0, 0])"});
		REQUIRE(lines.size() == 5);
		CHECK(std::stod(lines[0]) == roundingsHere(-6.25));
		CHECK(std::stod(lines[1]) == roundingsHere(2.5));
		CHECK(lines[2] == std::to_string(static_cast<int64_t>(bitsHere(4080, 18))));
		CHECK(lines[3] == std::to_string(static_cast<int64_t>(bitsHere(0, 0))));
		CHECK(lines[4] == std::to_string(compiled.getFunction<int64_t(int64_t*)>("copied")(values)));
	}
	SECTION("an intrinsic without an instruction is an import") {
		module.registerFunction("sine", sine);
		const auto wasm = compileModule(module.compile());
		REQUIRE(wasm.imports.size() == 1);
		CHECK(wasm.imports[0].name == "std.sin_f64@1");
		CHECK(wasm.imports[0].role == Import::Role::Intrinsic);
	}
	SECTION("vectors") {
		module.registerFunction("squares", squares);
		auto compiled = module.compile();
		const auto wasm = compileModule(compiled);
		INFO(wasm.toString());
		CHECK(wasm.imports.empty());
		// as many of them as a vector of this machine has
		const int64_t values[] = {1, 2, 3, 4, 5, 6, 7, 8};
		CHECK(callInNode(wasm, {"squares(i64[1, 2, 3, 4, 5, 6, 7, 8])"}) ==
		      std::vector {std::to_string(compiled.getFunction<int64_t(const int64_t*)>("squares")(values))});
	}
	SECTION("128-bit integers") {
		module.registerFunction("wideProduct", wideProduct);
		auto compiled = module.compile();
		const auto wasm = compileModule(compiled);
		// (the host of the tests has these two functions, on pointers to 16 bytes)
		CHECK(wasm.imports.size() == 2);
		CHECK(callInNode(wasm, {"wideProduct(-1234567890123456789n, 987654321987654321n)"}) ==
		      std::vector {std::to_string(compiled.getFunction<int64_t(int64_t, int64_t)>("wideProduct")(
		          -1234567890123456789, 987654321987654321))});
	}
}

} // namespace nautilus::wasm
