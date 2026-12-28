// Modules with GPU launches in the caches (plans M5.7 and M7.6): the entry of such a module is its image before the
// partition, so a hit spares the trace, and the kernels are compiled for the device of the process that uses it.
#include "HostFunctions.hpp"
#include "TemporaryDirectory.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/cache/plugin.hpp"
#include "nautilus/config.hpp"
#include "nautilus/gpu/gpu.hpp"
#include <array>
#include <atomic>
#include <catch2/catch_all.hpp>

namespace nautilus::engine {

using testing::TemporaryDirectory;

namespace {

auto squares = gpu::NautilusKernelFunction {"cachedSquares", [](val<uint32_t*> out) {
	                                            const auto i =
	                                                gpu::blockIdx_x() * gpu::blockDim_x() + gpu::threadIdx_x();
	                                            out[i] = i * i + val<uint32_t>(1u);
                                            }};

constexpr const char* PAYLOAD_REASON =
#if defined(ENABLE_MLIR_BACKEND) && defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
    "resources";
#else
    "";
#endif

std::string statistic(const CompiledModule& module, const std::string& name) {
	const auto statistics = module.getStatistics();
	const auto* value = statistics == nullptr ? nullptr : statistics->find(name);
	const auto* text = value == nullptr ? nullptr : std::get_if<std::string>(value);
	return text == nullptr ? "" : *text;
}

/// Compiles the module on a new engine, runs it and returns the level of the cache that had it.
std::string levelOf(const TemporaryDirectory& directory, const std::string& device, const std::string& key,
                    std::atomic<int>& traces) {
	CAPTURE(device, key);
	Options options;
	options.setOption("engine.cache.directory", directory.path());
	options.setOption("engine.pointers.buildId", true);
	options.setOption("gpu.device", device);
#ifdef ENABLE_MLIR_BACKEND
	options.setOption("engine.backend", std::string("mlir"));
#else
	options.setOption("engine.backend", std::string("tbc"));
#endif
	NautilusEngine engine(cache::createCompiler(options), options);
	testing::nameHostFunctions(engine);
	auto module = engine.createModule();
	module.setOption("engine.cache.key", key);
	module.registerFunction<void(val<uint32_t*>)>("run", [&traces](val<uint32_t*> out) {
		++traces;
		gpu::launch(squares, gpu::GridDim {val<uint32_t>(2u)}, gpu::BlockDim {val<uint32_t>(4u)}, out);
	});
	auto compiled = module.compile();
	std::array<uint32_t, 8> out {};
	compiled.getFunction<void(uint32_t*)>("run")(out.data());
	for (uint32_t i = 0; i < out.size(); ++i) {
		CHECK(out[i] == i * i + 1);
	}
	if (statistic(compiled, "cache.level") == "miss") {
		// the host code refers to objects that the partition made in this process: the entry has the image alone
		CHECK(statistic(compiled, "cache.payloadIneligible") == PAYLOAD_REASON);
	}
	return statistic(compiled, "cache.level");
}

} // namespace

TEST_CASE("Caches: a module with a kernel is found before it is traced", "[cache][gpu]") {
	const TemporaryDirectory directory;
	std::atomic<int> traces {0};

	CHECK(levelOf(directory, "emulator", "a", traces) == "miss");
	CHECK(traces == 1);
	CHECK(levelOf(directory, "emulator", "a", traces) == "L1");
	CHECK(traces == 1);
	CHECK(levelOf(directory, "emulator", "b", traces) == "miss"); // L2 holds native code only

	// the device is an option that affects the code
	const int warm = traces;
	CHECK(levelOf(directory, "cpu", "a", traces) == "miss");
	CHECK(traces == warm + 1);
}

} // namespace nautilus::engine
