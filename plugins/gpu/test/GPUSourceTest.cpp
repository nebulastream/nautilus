#include "common/DeviceFunctions.hpp"
#include "common/SourceDevice.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/nir/Parser.hpp"
#include "partition/GpuPartition.hpp"
#include <array>
#include <atomic>
#include <catch2/catch_all.hpp>
#include <thread>
#include <vector>

// Runs the generated CUDA and Metal sources without a GPU (see SourceDevice.hpp).
namespace nautilus::engine {

using Catch::Matchers::ContainsSubstring;

static engine::NautilusEngine engineFor(gpu::DeviceKind kind) {
	static bool installed = [] {
		for (auto k : {gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal}) {
			gpu::runtime::replaceDevice(k, std::make_unique<gpu::testing::SourceDevice>(k));
		}
		return true;
	}();
	(void) installed;
	engine::Options options;
	options.setOption("gpu.device", std::string(gpu::deviceName(kind)));
	return engine::NautilusEngine(options);
}

TEST_CASE("Generated CUDA source on the host") {
	auto engine = engineFor(gpu::DeviceKind::Cuda);
	deviceBehaviorTest(engine, gpu::DeviceKind::Cuda);
}

TEST_CASE("Generated Metal source on the host") {
	auto engine = engineFor(gpu::DeviceKind::Metal);
	deviceBehaviorTest(engine, gpu::DeviceKind::Metal, {.doubles = false, .wideAtomics = false});
}

/// The engine compiles device code on its promotion threads too, while the thread that registers a function compiles
/// the next one.
TEST_CASE("The source device compiles on several threads") {
	gpu::testing::SourceDevice device(gpu::DeviceKind::Cuda);
	std::atomic<uint32_t> correct {0};
	std::vector<std::thread> threads;
	for (uint32_t t = 0; t < 4; ++t) {
		threads.emplace_back([&, t] {
			for (uint32_t i = 0; i < 4; ++i) {
				const uint32_t expected = 10 * t + i;
				gpu::runtime::DeviceSource source;
				source.source = "static void constant(unsigned* out) { *out = " + std::to_string(expected) + "u; }\n";
				gpu::runtime::Kernel kernel;
				kernel.name = "constant";
				kernel.params = {{true, 8}};
				source.kernels.push_back({"constant", kernel});
				try {
					auto module = device.load(source);
					auto* out = static_cast<uint32_t*>(device.allocate(sizeof(uint32_t), true));
					uint64_t argv = reinterpret_cast<uintptr_t>(out);
					gpu::runtime::Launch launch;
					launch.kernel = module->kernels.front().get();
					launch.argv = &argv;
					device.launch(launch);
					correct += *out == expected;
					device.release(out, true);
				} catch (const gpu::GPUException&) {
					// counted as not correct
				}
			}
		});
	}
	for (auto& thread : threads) {
		thread.join();
	}
	REQUIRE(correct == 16);
}

/// No kernel written with val<T> has a loop with two entries, but NIR allows one.
TEST_CASE("Irreducible control flow runs as a state machine") {
	const std::string text = R"(nir 1.0
callee #c0 = internal @irreducible : (ptr) -> void
callee #c1 = intrinsic gpu.launch : (ptr, ptr, i32 zext, i32 zext, i32 zext, i32 zext, i32 zext, i32 zext, ptr, i32 zext) -> void
callee #c2 = intrinsic gpu.thread_idx_x : () -> i32 zext attrs(noArgRead, noArgWrite, noOtherRead, noOtherWrite, noUnwind, willReturn)

func export @execute : (ptr) -> void {
^b0(%0: ptr):
  %1 = funcaddr #c0
  %2 = ptr.const null
  call #c1(%1, %2, 1:i32, 1:i32, 1:i32, 8:i32, 1:i32, 1:i32, %0, 1:i32) unwind caller
  ret
}

func @irreducible : (ptr) -> void {
^b0(%0: ptr):
  %1 = call #c2()
  %2 = band %1, 1:i32
  %3 = cmp.eq %2, 0:i32
  condbr %3, ^b1(%1), ^b2(%1)
^b1(%5: i32):
  %6 = add %5, 3:i32
  %7 = cmp.lt.u %6, 20:i32
  condbr %7, ^b2(%6), ^b3(%6)
^b2(%9: i32):
  %10 = mul %9, 2:i32
  %11 = cmp.lt.u %10, 20:i32
  condbr %11, ^b1(%10), ^b3(%10)
^b3(%13: i32):
  %14 = cast.zext %1 : i64
  %15 = mul %14, 4:i64
  %16 = add %0, %15
  store %16, %13
  ret
}
)";
	auto parsed = nir::parse(text);
	INFO((parsed.error ? parsed.error->str() : std::string()));
	for (const auto& d : parsed.verifierDiagnostics) {
		UNSCOPED_INFO(d.str());
	}
	REQUIRE(parsed.ok());
	std::vector<uint32_t> expected;
	for (uint32_t t = 0; t < 8; ++t) {
		uint32_t x = t;
		for (bool add = t % 2 == 0;; add = !add) {
			x = add ? x + 3 : x * 2;
			if (x >= 20) {
				break;
			}
		}
		expected.push_back(x);
	}
	for (const auto kind : {gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal}) {
		gpu::testing::SourceDevice device(kind);
		gpu::runtime::DeviceSource source;
		source.source = gpu::deviceSourceOf(*parsed.module, kind, engine::Options());
		REQUIRE(source.source.find("switch") != std::string::npos);
		gpu::runtime::Kernel kernel;
		kernel.name = "irreducible";
		kernel.params = {{true, 8}};
		source.kernels.push_back({"irreducible", kernel});
		auto module = device.load(source);
		std::vector<uint32_t> out(8);
		auto* pointer = device.allocate(32, false);
		uint64_t argv = reinterpret_cast<uintptr_t>(pointer);
		gpu::runtime::Launch launch;
		launch.kernel = module->kernels.front().get();
		launch.block = {8, 1, 1};
		launch.argv = &argv;
		device.launch(launch);
		device.copyToHost(out.data(), pointer, 32);
		device.release(pointer, false);
		REQUIRE(out == expected);
	}
}

/// The engine compiles on the caller's thread and on that of the promotions, so a device loads modules concurrently.
TEST_CASE("The host compiler of the source tests loads modules concurrently") {
	gpu::testing::SourceDevice device(gpu::DeviceKind::Cuda);
	REQUIRE(device.load(gpu::runtime::DeviceSource {}) != nullptr);
	std::atomic<int> failures = 0;
	std::vector<std::thread> threads;
	for (int t = 0; t < 4; ++t) {
		threads.emplace_back([&] {
			for (int i = 0; i < 5; ++i) {
				try {
					device.load(gpu::runtime::DeviceSource {});
				} catch (const std::exception&) {
					++failures;
				}
			}
		});
	}
	for (auto& thread : threads) {
		thread.join();
	}
	REQUIRE(failures == 0);
}

/// Adds `amount` to every element.
template <uint32_t amount>
static void addAmount(val<uint32_t*> data) {
	data[gpu::globalIdx_x()] = data[gpu::globalIdx_x()] + amount;
}
static auto addOne = gpu::NautilusKernelFunction {"addOne", addAmount<1>};
static auto addTen = gpu::NautilusKernelFunction {"addTen", addAmount<10>};
static auto sameNameOne = gpu::NautilusKernelFunction {"add", addAmount<1>};
static auto sameNameTen = gpu::NautilusKernelFunction {"add", addAmount<10>};

template <auto& first, auto& second>
static void launchChosen(val<uint32_t*> data, val<bool> which) {
	if (which) {
		gpu::launch(first, gpu::GridDim {val<uint32_t>(1u)}, gpu::BlockDim {val<uint32_t>(8u)}, data);
	} else {
		gpu::launch(second, gpu::GridDim {val<uint32_t>(1u)}, gpu::BlockDim {val<uint32_t>(8u)}, data);
	}
}

template <auto& first, auto& second>
static std::pair<uint32_t, uint32_t> amounts(engine::NautilusEngine& engine, gpu::DeviceKind kind) {
	auto f = engine.registerFunction(launchChosen<first, second>);
	std::pair<uint32_t, uint32_t> result;
	for (bool which : {true, false}) {
		gpu::ManagedBuffer<uint32_t> data(8, kind);
		std::fill_n(data.data(), 8, 0u);
		f(data.data(), which);
		(which ? result.first : result.second) = data.data()[7];
	}
	return result;
}

/// Compiled device modules are shared by their code; which kernel is which must not depend on who compiled them.
TEST_CASE("Modules that launch the same kernels in another order") {
	const auto kind = GENERATE(gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal);
	auto engine = engineFor(kind);
	// alive together, so that the second one finds the device module of the first one
	auto keep = engine.registerFunction(launchChosen<addOne, addTen>);
	const auto forward = amounts<addOne, addTen>(engine, kind), backward = amounts<addTen, addOne>(engine, kind);
	CHECK(forward.first == 1);
	CHECK(forward.second == 10);
	CHECK(backward.first == 10);
	CHECK(backward.second == 1);
}

static std::string deviceModuleOf(const CompiledModule& module) {
	return std::get<std::string>(*module.getStatistics()->find("gpu.deviceModule"));
}

/// The process compiles device code once per module and toolchain, also for a module that was loaded instead of traced.
TEST_CASE("Compiled device code is reused until the toolchain changes") {
	const auto kind = GENERATE(gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal);
	engineFor(kind); // installs the device
	engine::Options options;
	options.setOption("gpu.device", std::string(gpu::deviceName(kind)));
	options.setOption("engine.backend", std::string("tbc")); // one tier, so one compile
	options.setOption("engine.pointers.buildId", true);
	engine::NautilusEngine engine(options);
	auto compile = [&](engine::NautilusEngine& target) {
		auto module = target.createModule();
		module.registerFunction<void(val<uint32_t*>, val<bool>)>("launch", launchChosen<addOne, addTen>);
		return module.compile();
	};
	const auto first = compile(engine);
	CHECK(deviceModuleOf(first) == "compiled");
	const auto compiles = gpu::statistics().deviceCompiles;
	CHECK(deviceModuleOf(compile(engine)) == "reused");
	const auto loaded = loadModule(engine, saveModule(first));
	CHECK(deviceModuleOf(loaded) == "reused");
	CHECK_FALSE(loaded.getStatistics()->contains("tracing.ms"));
	CHECK(gpu::statistics().deviceCompiles == compiles);

	// kernels that are timed are other kernels
	options.setOption("gpu.kernelTiming", true);
	engine::NautilusEngine timing(options);
	CHECK(deviceModuleOf(compile(timing)) == "compiled");

	auto& device = dynamic_cast<gpu::testing::SourceDevice&>(gpu::runtime::requireDevice(kind));
	device.setToolchain("a newer driver");
	const auto newer = compile(engine);
	CHECK(deviceModuleOf(newer) == "compiled");
	device.setToolchain("host");
	CHECK(deviceModuleOf(compile(engine)) == "reused"); // of the first one, which is alive
}

static uint32_t hostValues[2] = {3, 4};
template <int index>
static void addHostValue(val<uint32_t*> data) {
	val<uint32_t*> value = &hostValues[index];
	data[gpu::globalIdx_x()] = data[gpu::globalIdx_x()] + *value;
}
static auto addFirstValue = gpu::NautilusKernelFunction {"addHostValue", addHostValue<0>};
static auto addSecondValue = gpu::NautilusKernelFunction {"addHostValue", addHostValue<1>};

TEST_CASE("Kernels that differ in the address of a host object are different kernels") {
	auto engine = engineFor(gpu::DeviceKind::Cuda);
	auto keep = engine.registerFunction(launchChosen<addFirstValue, addFirstValue>);
	REQUIRE(amounts<addFirstValue, addFirstValue>(engine, gpu::DeviceKind::Cuda).first == 3u);
	REQUIRE(amounts<addSecondValue, addSecondValue>(engine, gpu::DeviceKind::Cuda).first == 4u);
}

TEST_CASE("Two kernels of one module that have the same name") {
	const auto kind = GENERATE(gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal, gpu::DeviceKind::Emulator);
	auto engine = engineFor(kind);
	const auto [one, ten] = amounts<sameNameOne, sameNameTen>(engine, kind);
	CHECK(one == 1);
	CHECK(ten == 10);
}

static auto negate = gpu::NautilusKernelFunction {"negate", [](val<float*> out, val<float> x) {
	                                                  val<float> negative = -1.5f;
	                                                  out[0] = -negative;
	                                                  out[1] = -(x - negative);
	                                                  out[2] = x * -negative;
                                                  }};
static void launchNegate(val<float*> out, val<float> x) {
	gpu::launch(negate, gpu::GridDim {val<uint32_t>(1u)}, gpu::BlockDim {val<uint32_t>(1u)}, out, x);
}

TEST_CASE("The negation of a negative constant") {
	const auto kind = GENERATE(gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal);
	auto engine = engineFor(kind);
	auto f = engine.registerFunction(launchNegate);
	gpu::ManagedBuffer<float> out(3, kind);
	f(out.data(), 2.0f);
	CHECK(out.data()[0] == 1.5f);
	CHECK(out.data()[1] == -3.5f);
	CHECK(out.data()[2] == 3.0f);
}

/// A device does not reach the memory of the host, which only the runtime can tell from the address.
TEST_CASE("A host pointer of unknown size is rejected") {
	std::vector<uint32_t> host(16, 5);
	for (const auto kind : {gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal}) {
		auto engine = engineFor(kind);
		auto f = engine.registerFunction(launchChosen<addOne, addTen>);
		REQUIRE_THROWS_WITH(f(host.data(), false),
		                    ContainsSubstring("kernel 'addTen', argument 0: the pointer is not in memory the device " +
		                                      std::string(gpu::deviceName(kind)) + " can access") &&
		                        ContainsSubstring("gpu::copyIn"));
	}
	REQUIRE(host == std::vector<uint32_t>(16, 5));

	// the deprecated option states one size for all of them, on Metal
	for (const auto kind : {gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal}) {
		engine::Options options;
		options.setOption("gpu.device", std::string(gpu::deviceName(kind)));
		options.setOption("gpu.metal.bufferSize", 8 * 4);
		auto f = engine::NautilusEngine(options).registerFunction(launchChosen<addOne, addTen>);
		if (kind == gpu::DeviceKind::Cuda) {
			REQUIRE_THROWS_AS(f(host.data(), false), gpu::GPUException);
			continue;
		}
		f(host.data(), false);
		REQUIRE(host[0] == 15);
		REQUIRE(host[7] == 15);
		REQUIRE(host[8] == 5);
	}
}

/// A device whose driver loses it at some point.
class UnreliableDevice final : public gpu::testing::SourceDevice {
public:
	explicit UnreliableDevice(gpu::DeviceKind kind) : SourceDevice(kind) {
		setToolchain("unreliable"); // whose modules no other device uses
	}
	void synchronize() override {
		++synchronized;
		if (lost) {
			throw gpu::GPUException("the " + std::string(gpu::deviceName(info().kind)) + " device is lost");
		}
	}
	uint32_t synchronized = 0;
	bool lost = false;
};

TEST_CASE("An error of an asynchronous launch does not hide the other devices") {
	std::array<UnreliableDevice*, 2> devices {};
	std::vector<uint32_t> results;
	for (const auto kind : {gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal}) {
		engineFor(kind); // installs the devices that this test replaces
		auto device = std::make_unique<UnreliableDevice>(kind);
		devices[static_cast<size_t>(kind)] = device.get();
		gpu::runtime::replaceDevice(kind, std::move(device));
	}
	auto launchBoth = [&] {
		for (const auto kind : {gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal}) {
			auto f = engineFor(kind).registerFunction(+[](val<uint32_t*> data) {
				gpu::launchAsync(addOne, gpu::GridDim {val<uint32_t>(1u)}, gpu::BlockDim {val<uint32_t>(8u)},
				                 gpu::copyInOut(data, val<uint64_t>(uint64_t(8))));
			});
			std::vector<uint32_t> data(8, 1);
			f(data.data());
			results.push_back(data[7]);
		}
	};
	launchBoth();
	REQUIRE(results == std::vector<uint32_t> {2, 2});
	devices[0]->synchronized = devices[1]->synchronized = 0;
	gpu::synchronize();
	CHECK(devices[0]->synchronized == 1);
	CHECK(devices[1]->synchronized == 1);
	gpu::synchronize(); // nothing is pending
	CHECK(devices[0]->synchronized == 1);

	launchBoth();
	devices[0]->synchronized = devices[1]->synchronized = 0;
	devices[0]->lost = devices[1]->lost = true;
	REQUIRE_THROWS_WITH(gpu::synchronize(), "the cuda device is lost"); // the first error
	CHECK(devices[1]->synchronized == 1);
	gpu::synchronize(); // an error is reported once
	for (const auto kind : {gpu::DeviceKind::Cuda, gpu::DeviceKind::Metal}) {
		gpu::runtime::replaceDevice(kind, std::make_unique<gpu::testing::SourceDevice>(kind));
	}
}

static auto largeShared = gpu::NautilusKernelFunction {"largeShared", [](val<uint32_t*> data) {
	                                                       auto shared = gpu::sharedArray<uint32_t, 8193>();
	                                                       shared[gpu::threadIdx_x()] = 1u;
	                                                       gpu::syncThreads();
	                                                       data[0] = val<uint32_t>(shared[0]);
                                                       }};

TEST_CASE("Shared memory that a device does not have is an error of the compilation") {
	auto engine = engineFor(gpu::DeviceKind::Cuda);
	REQUIRE_THROWS_WITH(engine.registerFunction(+[](val<uint32_t*> data) {
		gpu::launch(largeShared, gpu::GridDim {val<uint32_t>(1u)}, gpu::BlockDim {val<uint32_t>(1u)}, data);
	}),
	                    ContainsSubstring("NAUT-G006") && ContainsSubstring("largeShared") &&
	                        ContainsSubstring("uses 32772 bytes of shared memory; the device has 32768"));
}

} // namespace nautilus::engine
