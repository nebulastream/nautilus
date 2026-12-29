// The caches with plugins that make the code of a module depend on a native function, not only on its address: a
// handler of the MLIR backend that expands calls of the function (the `std` plugin), and bitcode that is inlined
// (the `inlining` plugin). Docs: docs/plans/nautilus-0.4/08-caching.md §2, "Shapes".
#include "TemporaryDirectory.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/cache/plugin.hpp"
#include "nautilus/inline.hpp"
#include <catch2/catch_all.hpp>
#include <filesystem>
#include <memory>

#if defined(ENABLE_MLIR_BACKEND) && defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
#include "nautilus/compiler/backends/mlir/intrinsics/MLIRBackendIntrinsic.hpp"
#include <mlir/Dialect/Arith/IR/Arith.h>

namespace nautilus::engine {
namespace {

using testing::TemporaryDirectory;

NAUTILUS_INLINE uint32_t timesThree(uint32_t x) noexcept {
	return x * 3;
}

NAUTILUS_INLINE uint32_t timesFive(uint32_t x) noexcept {
	return x * 5;
}

uint32_t plusOne(uint32_t x) noexcept {
	return x + 1;
}

uint32_t expandedPlusOne(uint32_t x) noexcept {
	return x + 1;
}

uint32_t plusTwo(uint32_t x) noexcept {
	return x + 2;
}

using Callee = uint32_t (*)(uint32_t) noexcept;

Options optionsFor(const std::string& directory, bool buildId, bool inlining) {
	Options options;
	options.setOption("engine.backend", std::string("mlir"));
	options.setOption("engine.cache.directory", directory);
	options.setOption("engine.pointers.buildId", buildId);
	options.setOption("mlir.inline_invoke_calls", inlining);
	return options;
}

struct Compiled {
	std::string level, ineligible;
	uint32_t result;
};

template <class Traced>
Compiled compile(NautilusEngine& engine, Traced traced, uint32_t argument) {
	auto module = engine.createModule();
	module.registerFunction<val<uint32_t>(val<uint32_t>)>("f", traced);
	auto compiled = module.compile();
	const auto text = [&](const char* name) {
		const auto* value = compiled.getStatistics()->find(name);
		return value != nullptr ? std::get<std::string>(*value) : std::string();
	};
	return {text("cache.level"), text("cache.payloadIneligible"),
	        compiled.getFunction<uint32_t(uint32_t)>("f")(argument)};
}

auto calls(Callee callee) {
	return [callee](val<uint32_t> x) -> val<uint32_t> {
		return invoke(callee, x) + val<uint32_t>(7);
	};
}

size_t entriesOf(const std::string& directory) {
	size_t count = 0;
	for (const auto& file : std::filesystem::directory_iterator(directory)) {
		count += file.path().filename().string().starts_with("l2-") ? 1 : 0;
	}
	return count;
}

} // namespace

TEST_CASE("L2: functions that are only called share their code, whatever names their addresses", "[cache][l2][shape]") {
	for (const bool buildId : {true, false}) {
		CAPTURE(buildId);
		const TemporaryDirectory directory;
		const auto options = optionsFor(directory.path(), buildId, false);
		NautilusEngine engine(cache::createCompiler(options), options);
		CHECK(compile(engine, calls(plusOne), 10).result == 18);
		const auto other = compile(engine, calls(plusTwo), 10);
		CHECK(other.level == "L2");
		CHECK(other.result == 19);
		CHECK(cache::waitForStores(engine.getCompiler()));
		CHECK(entriesOf(directory.path()) == 1);
	}
}

TEST_CASE("L2: functions that are inlined share their code only if it is the same code", "[cache][l2][shape]") {
	REQUIRE(InlineFunctionRegistry::instance().containsFunctionBitcode(reinterpret_cast<void*>(&timesThree)));
	for (const bool buildId : {true, false}) {
		CAPTURE(buildId);
		const TemporaryDirectory directory;
		const auto options = optionsFor(directory.path(), buildId, true);
		{
			NautilusEngine engine(cache::createCompiler(options), options);
			const auto three = compile(engine, calls(timesThree), 10);
			CHECK(three.ineligible.empty());
			CHECK(three.level == "miss");
			CHECK(three.result == 37);
			// the same shape, but the code has the body of the function in it
			const auto five = compile(engine, calls(timesFive), 10);
			CHECK(five.level == "miss");
			CHECK(five.result == 57);
			// a function without bitcode in the place of one with bitcode
			const auto one = compile(engine, calls(plusOne), 10);
			CHECK(one.level == "miss");
			CHECK(one.result == 18);
			CHECK(cache::waitForStores(engine.getCompiler()));
			CHECK(entriesOf(directory.path()) == 3);
		}
		NautilusEngine engine(cache::createCompiler(options), options);
		const auto three = compile(engine, calls(timesThree), 10);
		CHECK(three.level == "L2");
		CHECK(three.result == 37);
		const auto five = compile(engine, calls(timesFive), 10);
		CHECK(five.level == "L2");
		CHECK(five.result == 57);
		const auto two = compile(engine, calls(plusTwo), 10);
		CHECK(two.level == "L2");
		CHECK(two.result == 19);
		// without inlining the stored code is not that of this module
		const auto calling = optionsFor(directory.path(), buildId, false);
		NautilusEngine callingEngine(cache::createCompiler(calling), calling);
		const auto called = compile(callingEngine, calls(timesThree), 10);
		CHECK(called.level == "miss");
		CHECK(called.result == 37);
	}
}

TEST_CASE("L2: a function that the backend expands is not a place", "[cache][l2][shape]") {
	// a handler for `expandedPlusOne`, registered by its address like those of the `std` plugin: calls become x + 1
	// without a call
	static const bool registered = [] {
		struct Plugin : compiler::mlir::MLIRIntrinsicPlugin {
			void registerIntrinsics(compiler::mlir::MLIRIntrinsicManager& manager) override {
				manager.addIntrinsic(
				    reinterpret_cast<void*>(&expandedPlusOne), [](compiler::mlir::NirIntrinsicCall& call) {
					    auto one = ::mlir::arith::ConstantOp::create(*call.builder, call.loc, call.resultType,
					                                                 call.builder->getIntegerAttr(call.resultType, 1));
					    call.result = ::mlir::arith::AddIOp::create(*call.builder, call.loc, call.args[0], one);
					    return true;
				    });
			}
		};
		compiler::mlir::MLIRIntrinsicPluginRegistry::instance().addPlugin(std::make_shared<Plugin>());
		return true;
	}();
	REQUIRE(registered);
	for (const bool buildId : {true, false}) {
		CAPTURE(buildId);
		const TemporaryDirectory directory;
		const auto options = optionsFor(directory.path(), buildId, false);
		NautilusEngine engine(cache::createCompiler(options), options);
		const auto expanded = compile(engine, calls(expandedPlusOne), 10);
		CHECK(expanded.result == 18);
		// without a name for its address, the function is a raw address that the code depends on
		CHECK(expanded.ineligible == (buildId ? "" : "pointer.processLocal"));
		// the same shape otherwise, and a function that is called
		const auto called = compile(engine, calls(plusTwo), 10);
		CHECK(called.level == "miss");
		CHECK(called.result == 19);
		CHECK(cache::waitForStores(engine.getCompiler()));
		CHECK(entriesOf(directory.path()) == (buildId ? 2 : 1));
	}
}

TEST_CASE("L2: code for other builds has a key of its own", "[cache][l2][shape]") {
	const TemporaryDirectory directory;
	auto options = optionsFor(directory.path(), true, false);
	{
		NautilusEngine engine(cache::createCompiler(options), options);
		CHECK(compile(engine, calls(plusOne), 10).level == "miss");
		CHECK(cache::waitForStores(engine.getCompiler()));
	}
	options.setOption("engine.cache.acrossBuilds", true);
	for (const auto* expected : {"miss", "L2"}) {
		NautilusEngine engine(cache::createCompiler(options), options);
		const auto compiled = compile(engine, calls(plusTwo), 10);
		CHECK(compiled.level == expected);
		CHECK(compiled.result == 19);
		CHECK(cache::waitForStores(engine.getCompiler()));
	}
	CHECK(entriesOf(directory.path()) == 2);
}

} // namespace nautilus::engine

#endif
