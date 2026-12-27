#include "ExecutionTest.hpp"
#include "common/DeviceFunctions.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/config.hpp"
#include "nautilus/gpu/config.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <map>
#include <optional>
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

namespace {
struct EnvironmentOptions {
	explicit EnvironmentOptions(const char* value) {
		if (const char* old = std::getenv("NAUTILUS_OPTIONS")) {
			old_ = old;
		}
		setenv("NAUTILUS_OPTIONS", value, 1);
	}
	~EnvironmentOptions() {
		if (old_) {
			setenv("NAUTILUS_OPTIONS", old_->c_str(), 1);
		} else {
			unsetenv("NAUTILUS_OPTIONS");
		}
	}

private:
	std::optional<std::string> old_;
};
} // namespace

TEST_CASE("NAUTILUS_OPTIONS selects the device of a program that is not changed") {
	engine::Options options;
	options.setOption("gpu.device", std::string("emulator"));
	{
		const EnvironmentOptions environment("engine.logStatistics=false;gpu.device=cpu");
		REQUIRE(gpu::deviceOf(options) == gpu::DeviceKind::Cpu);
		REQUIRE(gpu::defaultDevice() == gpu::DeviceKind::Cpu);
		REQUIRE(gpu::DeviceBuffer<int>(1).device() == gpu::DeviceKind::Cpu);
	}
	{
		// another option that begins or ends with the name is another option
		const EnvironmentOptions environment("gpu.deviceX=cpu;x.gpu.device=cpu;gpu.device");
		REQUIRE(gpu::deviceOf(options) == gpu::DeviceKind::Emulator);
	}
	const EnvironmentOptions environment("gpu.device=tpu");
	REQUIRE_THROWS_WITH(gpu::deviceOf(options), ContainsSubstring("gpu.device='tpu'"));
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
	gpu::DeviceBuffer<int> assigned(1, gpu::DeviceKind::Cpu);
	assigned = std::move(moved);
	REQUIRE(assigned.device() == gpu::DeviceKind::Emulator);
	REQUIRE(assigned.toVector() == std::vector<int> {1, 2, 2, 3});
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

/// Lanes [first, last) of the warp ask whether any of them is true, the others return or ask something else.
template <uint32_t first, uint32_t last, bool othersAsk>
static void divergentWarp(val<uint32_t*> data) {
	auto t = gpu::threadIdx_x();
	val<bool> answer(false);
	if (t >= first && t < last) {
		answer = gpu::warpAny(t == 1u);
	} else if (othersAsk) {
		answer = gpu::warpAll(t == 1u);
	}
	data[t] = static_cast<val<uint32_t>>(answer);
}
static auto lastLanesReturnKernel = gpu::NautilusKernelFunction {"lastLanesReturn", divergentWarp<0, 2, false>};
static auto firstLanesReturnKernel = gpu::NautilusKernelFunction {"firstLanesReturn", divergentWarp<2, 4, false>};
static auto twoQuestionsKernel = gpu::NautilusKernelFunction {"twoQuestions", divergentWarp<0, 2, true>};
/// Lane 5 of a warp of 4 threads.
static auto missingLaneKernel = gpu::NautilusKernelFunction {"missingLane", [](val<uint32_t*> data) {
	                                                             auto t = gpu::threadIdx_x();
	                                                             data[t] = gpu::warpShuffle(t, t + 2u);
                                                             }};
template <auto& kernel>
static void launchFourThreads(val<uint32_t*> data) {
	gpu::launch(kernel, oneBlock(), fourThreads(), data);
}

static std::vector<std::string> compilingBackends() {
	return testing::availableBackends({"asmjit", "tbc", "cpp", "mlir"});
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

TEST_CASE("The emulator reports warp operations that a GPU leaves undefined") {
	std::vector<engine::NautilusEngine> engines;
	engines.push_back(engineOn("emulator"));
	engines.push_back(engineOn("emulator", {}, {{"engine.Compilation", false}}));
	for (auto& engine : engines) {
		const auto lastReturn = launchError(engine, launchFourThreads<lastLanesReturnKernel>);
		CHECK_THAT(lastReturn, ContainsSubstring("divergent warp operation in block (0, 0, 0)") &&
		                           ContainsSubstring("thread (0, 0, 0) waits, but thread (2, 0, 0) has returned"));
		const auto firstReturn = launchError(engine, launchFourThreads<firstLanesReturnKernel>);
		CHECK_THAT(firstReturn, ContainsSubstring("divergent warp operation") &&
		                            ContainsSubstring("waits, but thread (0, 0, 0) has returned"));
		const auto twoQuestions = launchError(engine, launchFourThreads<twoQuestionsKernel>);
		CHECK_THAT(twoQuestions,
		           ContainsSubstring("divergent warp operation") && ContainsSubstring("waits for something else"));
		CHECK_THAT(launchError(engine, launchFourThreads<missingLaneKernel>),
		           ContainsSubstring("thread (2, 0, 0) reads lane 4 of a warp of 4 threads"));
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

static uint32_t throwForThreadTwo(uint32_t thread) {
	if (thread == 2) {
		throw std::runtime_error("thread 2 failed");
	}
	return thread;
}
static auto throwingKernel = gpu::NautilusKernelFunction {
    "throwing", [](val<uint32_t*> data) { data[gpu::threadIdx_x()] = invoke(throwForThreadTwo, gpu::threadIdx_x()); }};

/// Interpreted, a kernel is C++ that may call anything, so what a device rejects is found when it runs.
TEST_CASE("Interpreted kernels report what a kernel cannot do") {
	auto engine = engineOn("emulator", {}, {{"engine.Compilation", false}});
	CHECK_THAT(launchError(engine, launchLaunching), ContainsSubstring("was launched from a kernel"));

	uint32_t data[4] = {9, 9, 9, 9};
	auto throwing = engine.registerFunction(launchFourThreads<throwingKernel>);
	REQUIRE_THROWS_WITH(throwing(data), "thread 2 failed");
	// the failed launch leaves nothing behind
	auto works = engine.registerFunction(launchBarrier);
	works(data);
	REQUIRE(std::all_of(std::begin(data), std::end(data), [](uint32_t x) { return x == 1; }));
}

/// Device code that host code calls without a launch is a grid of one thread.
TEST_CASE("Device functions outside a launch see one thread") {
	auto engine = engineOn("emulator", {}, {{"engine.Compilation", false}});
	auto warp = engine.registerFunction(+[](val<uint32_t> x) {
		val<uint32_t> bits = gpu::gridDim_z() + gpu::warpShuffle(x, val<uint32_t>(0u)) * 10u;
		if (gpu::warpAny(x == 7u)) {
			bits = bits + 100u;
		}
		if (gpu::warpAll(x == 7u)) {
			bits = bits + 200u;
		}
		return bits + gpu::warpBallot(x == 7u) * 400u;
	});
	REQUIRE(warp(7u) == 1 + 70 + 700);
	REQUIRE(warp(3u) == 1 + 30);

	// more shared arrays than are kept for the thread: the last ones are memory of their own
	auto shared = engine.registerFunction(+[](val<uint32_t> n) {
		val<uint32_t> sum(0u);
		for (val<uint32_t> i(0u); i < n; i = i + 1u) {
			auto a = gpu::sharedArray<uint32_t, 4>();
			auto b = gpu::sharedArray<uint32_t, 4>();
			a[3] = i;
			b[3] = i * 1000u;
			gpu::syncThreads();
			sum = sum + a[3] + b[3];
		}
		return sum;
	});
	REQUIRE(shared(100u) == 4950 * 1001);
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
