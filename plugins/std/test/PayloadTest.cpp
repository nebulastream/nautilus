// Native payloads of code that uses the intrinsics of this plugin (plan M5.6): what the intrinsic lowers to, LLVM
// intrinsics that become calls of the math library included, has to link in a payload as it does in a compile.
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/config.hpp"
#include "nautilus/std/bit.h"
#include "nautilus/std/cmath.h"
#include <catch2/catch_all.hpp>
#include <cmath>

#if defined(ENABLE_MLIR_BACKEND) && defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))

namespace nautilus::engine {
namespace {

val<double> usesMath(val<double> x, val<double> y) {
	return nautilus::sin(x) + nautilus::pow(x, y) * nautilus::floor(y) + nautilus::atan2(x, y);
}

val<uint32_t> usesBits(val<uint32_t> x) {
	return nautilus::byteswap(x) + static_cast<val<uint32_t>>(nautilus::popcount(x));
}

uint32_t expectedBits(uint32_t x) {
	return __builtin_bswap32(x) + static_cast<uint32_t>(__builtin_popcount(x));
}

} // namespace

TEST_CASE("the intrinsics work in a native payload", "[std][intrinsic][payload]") {
	Options options;
	options.setOption("engine.backend", std::string("mlir"));
	options.setOption("engine.pointers.buildId", true); // the fallback callees are functions of this executable
	const bool intrinsics = GENERATE(true, false);
	CAPTURE(intrinsics);
	options.setOption("mlir.enableIntrinsics", intrinsics);
	NautilusEngine engine(options);
	auto module = engine.createModule();
	module.registerFunction("math", usesMath);
	module.registerFunction("bits", usesBits);
	// the baseline CPU has no instruction for floor and popcount: more calls of libraries than on the host
	for (const auto* cpu : {"host", "generic"}) {
		CAPTURE(cpu);
		const auto saved = saveArtifact(module.compile(), {cpu});
		INFO(saved.ineligibleReason);
		REQUIRE(saved.hasPayload());
		auto loaded = loadModule(engine, saved.bytes);
		const auto statistics = loaded.getStatistics();
		REQUIRE(statistics != nullptr);
		CHECK(statistics->find("artifact.payload") != nullptr);
		auto math = loaded.getFunction<double(double, double)>("math");
		for (const auto& [x, y] : {std::pair {0.5, 2.25}, std::pair {3.0, -1.5}}) {
			const double expected = std::sin(x) + std::pow(x, y) * std::floor(y) + std::atan2(x, y);
			CHECK(math(x, y) == Catch::Approx(expected).epsilon(1e-14));
		}
		auto bits = loaded.getFunction<uint32_t(uint32_t)>("bits");
		CHECK(bits(0x01020304U) == expectedBits(0x01020304U));
	}
}

} // namespace nautilus::engine

#endif
