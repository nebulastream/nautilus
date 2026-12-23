#include "common/DeviceFunctions.hpp"
#include "common/SourceDevice.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/nir/Parser.hpp"
#include "partition/GpuPartition.hpp"
#include <catch2/catch_all.hpp>

// Runs the generated CUDA and Metal sources without a GPU (see SourceDevice.hpp).
namespace nautilus::engine {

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

} // namespace nautilus::engine
