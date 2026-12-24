#include "common/DeviceFunctions.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/config.hpp"
#include "nautilus/gpu/config.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <map>
#include <thread>

// What a launch checks and reports, what device code may not contain, and how the device is selected.
namespace nautilus::engine {

using Catch::Matchers::ContainsSubstring;

static engine::NautilusEngine engineOn(const std::string& device, const std::string& backend = {},
                                       std::initializer_list<std::pair<std::string, bool>> flags = {}) {
	engine::Options options;
	options.setOption("gpu.device", device);
	if (!backend.empty()) {
		options.setOption("engine.backend", backend);
	}
	for (const auto& [name, value] : flags) {
		options.setOption(name, value);
	}
	return engine::NautilusEngine(options);
}

template <typename F>
static std::string launchError(engine::NautilusEngine& engine, F* function) {
	try {
		uint32_t data[64] = {};
		auto f = engine.registerFunction(function);
		f(data);
	} catch (const gpu::GPUException& e) {
		return e.what();
	}
	return "no error";
}

static const gpu::GridDim oneBlock() {
	return gpu::GridDim {val<uint32_t>(1u)};
}
static const gpu::BlockDim fourThreads() {
	return gpu::BlockDim {val<uint32_t>(4u)};
}

TEST_CASE("The device is selected explicitly") {
	REQUIRE(gpu::isAvailable(gpu::DeviceKind::Cpu));
	REQUIRE(gpu::isAvailable(gpu::DeviceKind::Emulator));
	REQUIRE(gpu::deviceInfo(gpu::DeviceKind::Emulator).maxThreadsPerBlock == 1024);
	engine::Options options;
	options.setOption("gpu.device", std::string("emulator"));
	REQUIRE(gpu::deviceOf(options) == gpu::DeviceKind::Emulator);
	options.setOption("gpu.device", std::string("tpu"));
	REQUIRE_THROWS_WITH(gpu::deviceOf(options), ContainsSubstring("is not one of cuda, metal, cpu, emulator and auto"));

	if (!gpu::isAvailable(gpu::DeviceKind::Cuda) && !gpu::isAvailable(gpu::DeviceKind::Metal)) {
		// a program never runs on the CPU without having asked for it
		REQUIRE_THROWS_WITH(gpu::defaultDevice(), ContainsSubstring("gpu.device=cpu"));
		REQUIRE_THROWS_WITH(gpu::deviceInfo(gpu::DeviceKind::Cuda), ContainsSubstring("no cuda device"));
	}
}

TEST_CASE("Buffers copy and check their bounds") {
	const std::vector<int> values {1, 2, 3, 4};
	gpu::DeviceBuffer<int> buffer(std::span<const int>(values), gpu::DeviceKind::Emulator);
	std::vector<int> read(2);
	buffer.copyTo(read, 1);
	REQUIRE(read == std::vector<int> {2, 3});
	buffer.copyFrom(read, 2);
	buffer.copyTo(read, 2);
	REQUIRE(read == std::vector<int> {2, 3});
	REQUIRE_THROWS_AS(buffer.copyTo(read, 3), gpu::GPUException);
	REQUIRE_THROWS_AS(buffer.copyFrom(read, SIZE_MAX / 8), gpu::GPUException);
	auto moved = std::move(buffer);
	REQUIRE(moved.size() == 4);
	REQUIRE(gpu::ManagedBuffer<int>(0, gpu::DeviceKind::Cpu).get() != nullptr);
	const std::vector<double> doubles {1.5, 2.5};
	gpu::DeviceBuffer deduced(doubles, gpu::DeviceKind::Cpu);
	static_assert(std::is_same_v<decltype(deduced), gpu::DeviceBuffer<double>>);
	REQUIRE(deduced.toVector() == doubles);
}

#ifdef ENABLE_TRACING

// ---- rules of device code ------------------------------------------------------------------------------------------

static uint32_t hostFunction(uint32_t x) {
	return x + 1;
}
static auto callsHostKernel = gpu::NautilusKernelFunction {
    "callsHost", [](val<uint32_t*> data) { data[0] = invoke(hostFunction, gpu::threadIdx_x()); }};
static void launchCallsHost(val<uint32_t*> data) {
	gpu::launch(callsHostKernel, oneBlock(), fourThreads(), data);
}

static val<uint32_t> countDown(val<uint32_t> n);
static auto recursive = NautilusFunction {"recursive", countDown};
static val<uint32_t> countDown(val<uint32_t> n) {
	if (n == 0u) {
		return n;
	}
	return recursive(n - 1u);
}
static auto recursiveKernel = gpu::NautilusKernelFunction {
    "callsRecursive", [](val<uint32_t*> data) { data[0] = recursive(gpu::threadIdx_x()); }};
static void launchRecursive(val<uint32_t*> data) {
	gpu::launch(recursiveKernel, oneBlock(), fourThreads(), data);
}

static auto launchingKernel = gpu::NautilusKernelFunction {
    "launches", [](val<uint32_t*> data) { gpu::launch(doubleValuesKernel, oneBlock(), fourThreads(), data); }};
static void launchLaunching(val<uint32_t*> data) {
	gpu::launch(launchingKernel, oneBlock(), fourThreads(), data);
}

static auto barrierKernel = gpu::NautilusKernelFunction {"waits", [](val<uint32_t*> data) {
	                                                         gpu::syncThreads();
	                                                         data[gpu::threadIdx_x()] = val<uint32_t>(1u);
                                                         }};
static void launchBarrier(val<uint32_t*> data) {
	gpu::launch(barrierKernel, oneBlock(), fourThreads(), data);
}

static void launchUnknown(val<uint32_t*> data) {
	const val<uint32_t> one(1u);
	invoke(nautilus_gpu_launch, static_cast<val<void*>>(data), val<void*>(nullptr), one, one, one, one, one, one,
	       static_cast<val<void*>>(data), val<uint32_t>(0u));
}

static val<uint32_t> identity(val<uint32_t> x) {
	return x;
}
static auto addressTaken = NautilusFunction {"addressTaken", identity};
static auto functionPointerKernel =
    gpu::NautilusKernelFunction {"usesFunctionPointer", [](val<uint32_t*> data) {
	                                 auto address = static_cast<val<void*>>(addressTaken.getFuncPtr());
	                                 data[0] = static_cast<val<uint32_t>>(address != nullptr);
                                 }};
static void launchFunctionPointer(val<uint32_t*> data) {
	gpu::launch(functionPointerKernel, oneBlock(), fourThreads(), data);
}

static auto mixedPointerKernel = gpu::NautilusKernelFunction {"mixesPointers", [](val<uint32_t*> data) {
	                                                              auto t = gpu::threadIdx_x();
	                                                              auto p = gpu::sharedArray<uint32_t, 4>();
	                                                              if (t < 2u) {
		                                                              p = data;
	                                                              }
	                                                              p[t] = t;
                                                              }};
static void launchMixedPointer(val<uint32_t*> data) {
	gpu::launch(mixedPointerKernel, oneBlock(), fourThreads(), data);
}

static uint32_t hostTable[4] = {1, 2, 3, 4};
static auto hostAddressKernel = gpu::NautilusKernelFunction {"readsHostAddress", [](val<uint32_t*> data) {
	                                                             auto t = gpu::threadIdx_x();
	                                                             val<uint32_t*> table(hostTable);
	                                                             data[t] = val<uint32_t>(table[t]);
                                                             }};
static void launchHostAddress(val<uint32_t*> data) {
	gpu::launch(hostAddressKernel, oneBlock(), fourThreads(), data);
}

TEST_CASE("Device code that a kernel may not contain") {
	auto emulator = engineOn("emulator");
	const auto host = launchError(emulator, launchCallsHost);
	REQUIRE_THAT(host, ContainsSubstring("NAUT-G001") && ContainsSubstring("callsHost"));
	REQUIRE_THAT(launchError(emulator, launchRecursive),
	             ContainsSubstring("NAUT-G004") && ContainsSubstring("recursive"));
	REQUIRE_THAT(launchError(emulator, launchLaunching), ContainsSubstring("NAUT-G005"));
	REQUIRE_THAT(launchError(emulator, launchUnknown), ContainsSubstring("NAUT-G002"));
	REQUIRE_THAT(launchError(emulator, launchFunctionPointer),
	             ContainsSubstring("NAUT-G003") && ContainsSubstring("usesFunctionPointer"));
#ifdef ENABLE_METAL_BACKEND
	auto metal = engineOn("metal", {}, {{"gpu.codegenOnly", true}});
	REQUIRE_THAT(launchError(metal, launchMixedPointer),
	             ContainsSubstring("NAUT-G008") && ContainsSubstring("mixesPointers"));
	REQUIRE_THAT(launchError(metal, launchHostAddress),
	             ContainsSubstring("NAUT-G009") && ContainsSubstring("readsHostAddress"));
#endif
	for (const char* device : {"cpu", "emulator"}) {
		auto engine = engineOn(device);
		REQUIRE(launchError(engine, launchBarrier) == "no error");
	}
}

// ---- errors of a launch --------------------------------------------------------------------------------------------

static void launchWithBlock(val<uint32_t*> data, val<uint32_t> block) {
	gpu::launch(barrierKernel, oneBlock(), gpu::BlockDim {block}, data);
}

/// A barrier that half of the threads do not reach.
static auto divergentKernel = gpu::NautilusKernelFunction {"divergent", [](val<uint32_t*> data) {
	                                                           auto t = gpu::threadIdx_x();
	                                                           if (t < 2u) {
		                                                           gpu::syncThreads();
	                                                           }
	                                                           data[t] = t;
                                                           }};
static void launchDivergent(val<uint32_t*> data) {
	gpu::launch(divergentKernel, oneBlock(), fourThreads(), data);
}

static std::vector<std::string> compilingBackends() {
	std::vector<std::string> backends;
#ifdef ENABLE_ASMJIT_BACKEND
	backends.emplace_back("asmjit");
#endif
#ifdef ENABLE_TBC_BACKEND
	backends.emplace_back("tbc");
#endif
#ifdef ENABLE_C_BACKEND
	backends.emplace_back("cpp");
#endif
#ifdef ENABLE_MLIR_BACKEND
	backends.emplace_back("mlir");
#endif
	return backends;
}

TEST_CASE("Errors of a launch reach the caller as GPUException") {
	for (const auto& backend : compilingBackends()) {
		DYNAMIC_SECTION(backend) {
			auto engine = engineOn("emulator", backend);
			std::vector<uint32_t> data(2048, 0);
			auto f = engine.registerFunction(launchWithBlock);
			REQUIRE_THROWS_WITH(f(data.data(), 0u), ContainsSubstring("dimension of 0"));
			REQUIRE_THROWS_WITH(f(data.data(), 1025u), ContainsSubstring("exceeds the limit of 1024"));
			auto divergent = engine.registerFunction(launchDivergent);
			REQUIRE_THROWS_WITH(divergent(data.data()),
			                    ContainsSubstring("divergent barrier") && ContainsSubstring("'divergent'"));
			// the failed launch leaves nothing behind
			f(data.data(), 1024u);
			REQUIRE(std::all_of(data.begin(), data.begin() + 1024, [](uint32_t x) { return x == 1; }));
			REQUIRE_THROWS_AS(divergent(data.data()), gpu::GPUException);
		}
	}
}

/// `copyOut` promises that the kernel writes every element; the emulator shows where it does not.
TEST_CASE("The emulator does not hide elements a kernel leaves out of a copyOut array") {
	auto engine = engineOn("emulator");
	auto f = engine.registerFunction(+[](val<uint8_t*> out) {
		gpu::parallelFor(
		    "writesHalf", 8, [](val<int> i, val<uint8_t*> out) { out[i * 2] = val<uint8_t>(uint8_t(1)); },
		    gpu::copyOut(out, uint64_t(16)));
	});
	std::vector<uint8_t> out(16, 7);
	f(out.data());
	REQUIRE(out[0] == 1);
	REQUIRE(out[1] != 7);
}

TEST_CASE("Interpreted launches report the same errors") {
	engine::Options options;
	options.setOption("engine.Compilation", false);
	auto engine = engine::NautilusEngine(options);
	std::vector<uint32_t> data(2048, 0);
	auto f = engine.registerFunction(launchWithBlock);
	REQUIRE_THROWS_AS(f(data.data(), 0u), gpu::GPUException);
	REQUIRE_THROWS_AS(f(data.data(), 1025u), gpu::GPUException);
	auto divergent = engine.registerFunction(launchDivergent);
	REQUIRE_THROWS_WITH(divergent(data.data()), ContainsSubstring("divergent barrier"));
	f(data.data(), 1024u);
	REQUIRE(data[1023] == 1);
}

// ---- engines -------------------------------------------------------------------------------------------------------

TEST_CASE("Launches from several threads") {
	auto engine = engineOn("emulator");
	auto f = engine.registerFunction(launchBlockSum);
	std::vector<std::thread> threads;
	std::atomic<int> correct {0};
	for (int t = 0; t < 4; ++t) {
		threads.emplace_back([&] {
			std::vector<uint32_t> in(256, 1), reversed(256), sums(4);
			for (int i = 0; i < 20; ++i) {
				f(in.data(), reversed.data(), sums.data(), 4u);
				correct += sums == std::vector<uint32_t>(4, 2 * 64 + 7);
			}
		});
	}
	for (auto& t : threads) {
		t.join();
	}
	REQUIRE(correct == 80);
}

TEST_CASE("A module that launches has statistics") {
	const auto before = gpu::statistics();
	auto engine = engineOn("emulator");
	std::vector<uint32_t> data(32, 1);
	auto f = engine.registerFunction(launchEither);
	f(data.data(), true);
	REQUIRE(gpu::statistics().launches == before.launches + 1);
	REQUIRE(gpu::statistics().launchMs >= before.launchMs);
}

TEST_CASE("The time a device spends in kernels is measured on request") {
	std::vector<uint32_t> data(32, 1);
	const auto before = gpu::statistics();
	auto untimed = engineOn("emulator").registerFunction(launchEither);
	untimed(data.data(), true);
	REQUIRE(gpu::statistics().timedLaunches == before.timedLaunches);
	REQUIRE(gpu::statistics().kernelMs == before.kernelMs);

	auto timed = engineOn("emulator", {}, {{"gpu.kernelTiming", true}}).registerFunction(launchEither);
	timed(data.data(), true);
	timed(data.data(), false);
	const auto after = gpu::statistics();
	REQUIRE(after.timedLaunches == before.timedLaunches + 2);
	REQUIRE(after.kernelMs > before.kernelMs);
	// the kernel is a part of its launch
	REQUIRE(after.kernelMs - before.kernelMs <= after.launchMs - before.launchMs);
}

TEST_CASE("explain() lists the kernels of a module with what they need of the device") {
	auto engine = engineOn("emulator");
	auto module = engine.createModule("explain.gpu");
	module.registerFunction<void(val<uint32_t*>, val<bool>)>("either", launchEither);
	module.registerFunction<void(val<uint32_t*>, val<uint32_t*>, val<uint32_t*>, val<uint32_t>)>("sums",
	                                                                                             launchBlockSum);
	const auto report = module.compile().explain();
	REQUIRE(report.kernels.size() == 3);
	std::map<std::string, std::map<std::string, int64_t>> kernels;
	for (const auto& kernel : report.kernels) {
		CHECK(kernel.device == "emulator");
		kernels[kernel.name] = {kernel.resources.begin(), kernel.resources.end()};
	}
	REQUIRE(kernels.contains("increment"));
	REQUIRE(kernels.contains("doubleValues"));
	CHECK(kernels["increment"]["sharedBytes"] == 0);
	// the one with shared memory; the emulator interleaves at most this many threads
	const auto shared = std::find_if(kernels.begin(), kernels.end(),
	                                 [](const auto& kernel) { return kernel.second.at("sharedBytes") > 0; });
	REQUIRE(shared != kernels.end());
	CHECK(shared->second["maxThreadsPerBlock"] == 1024);

	CHECK_THAT(report.toString(), ContainsSubstring("kernel increment: on emulator, sharedBytes 0"));
	CHECK_THAT(report.toJson(), ContainsSubstring("\"kernels\":[{\"name\":\"") &&
	                                ContainsSubstring("\"device\":\"emulator\",\"resources\":{\"sharedBytes\":"));
}

/// Kernels are recorded by the NIR tracer, whichever option selected the device.
TEST_CASE("A module with a launch is compiled from NIR") {
	std::vector<std::pair<std::string, std::string>> selections {{"gpu.device", "emulator"}, {"gpu.device", "cpu"}};
#if defined(ENABLE_CUDA_BACKEND) && defined(ENABLE_METAL_BACKEND)
	selections.insert(
	    selections.end(),
	    {{"gpu.device", "cuda"}, {"gpu.device", "metal"}, {"engine.backend", "cuda"}, {"engine.backend", "metal"}});
#endif
	for (const auto& [option, value] : selections) {
		DYNAMIC_SECTION(option << "=" << value) {
			engine::Options options;
			options.setOption(option, value);
			options.setOption("gpu.codegenOnly", value == "cuda" || value == "metal");
			auto engine = engine::NautilusEngine(options);
			auto module = engine.createModule();
			module.registerFunction<void(val<uint32_t*>, val<bool>)>("launch", launchEither);
			auto statistics = module.compile().getStatistics();
			REQUIRE(statistics->contains("gpu.kernels"));
			REQUIRE(std::get<std::string>(*statistics->find("gpu.device")) == value);
		}
	}
}

/// The image holds the kernels as NIR, so the loading process chooses the device.
TEST_CASE("An image of a module with a launch runs on another device") {
	auto engine = engineOn("cpu", {}, {{"engine.pointers.buildId", true}});
	auto module = engine.createModule();
	module.registerFunction<void(val<uint32_t*>, val<bool>)>("launch", launchEither);
	auto compiled = module.compile();
	const auto image = saveModule(compiled);
#ifdef __linux__
	INFO(inspectModule(image).toString());
	REQUIRE(inspectModule(image).portable());
#endif
	auto other = engineOn("emulator");
	auto loaded = loadModule(other, image);
	auto f = loaded.getFunction<void(uint32_t*, bool)>("launch");
	std::vector<uint32_t> data(32, 1);
	f(data.data(), true);
	REQUIRE(data[31] == 6);
	f(data.data(), false);
	REQUIRE(data[0] == 12);
}

TEST_CASE("Launches need the NIR tracer") {
	auto engine = engineOn("emulator", {}, {{"tracing.nirTracer", false}});
	std::vector<uint32_t> data(64, 1);
	auto f = engine.registerFunction(launchEither);
	REQUIRE_THROWS_WITH(f(data.data(), true), ContainsSubstring("gpu.partition"));
}

#if defined(ENABLE_CUDA_BACKEND) && defined(ENABLE_METAL_BACKEND)
TEST_CASE("Device code can be generated without a device") {
	for (const std::string device : {"cuda", "metal"}) {
		DYNAMIC_SECTION(device) {
			auto engine = engineOn(device, {}, {{"gpu.codegenOnly", true}});
			std::vector<uint32_t> data(64, 1);
			auto f = engine.registerFunction(launchEither);
			REQUIRE_THROWS_WITH(f(data.data(), true), ContainsSubstring("gpu.codegenOnly"));
		}
		DYNAMIC_SECTION(device << " as engine.backend, as in 0.3") {
			engine::Options options;
			options.setOption("engine.backend", device);
			options.setOption("gpu.codegenOnly", true);
			auto engine = engine::NautilusEngine(options);
			std::vector<uint32_t> data(64, 1);
			auto f = engine.registerFunction(launchEither);
			REQUIRE_THROWS_WITH(f(data.data(), true), ContainsSubstring("gpu.codegenOnly"));
		}
	}
}
#endif
#endif

} // namespace nautilus::engine
