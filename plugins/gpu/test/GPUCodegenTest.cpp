#include "common/DeviceSources.hpp"
#include "nautilus/gpu/config.hpp"
#include "runtime/CudaApi.hpp"
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <unistd.h>

namespace nautilus::engine {

// Reference files of the generated device code. A changed file is a changed kernel on every GPU: read the difference.
TEST_CASE("GPU CUDA Codegen Test") {
	for (const auto& f : launchingFunctions()) {
		DYNAMIC_SECTION(f.name) {
			const auto source = gpu::deviceSourceOf(traceToNir(f.wrapper), gpu::DeviceKind::Cuda, engine::Options());
			REQUIRE(checkGpuDump(source, "cuda", f.name, ".cu"));
		}
	}
}

TEST_CASE("GPU Metal Codegen Test") {
	for (const auto& f : launchingFunctions()) {
		DYNAMIC_SECTION(f.name) {
			auto generate = [&] {
				return gpu::deviceSourceOf(traceToNir(f.wrapper), gpu::DeviceKind::Metal, engine::Options());
			};
			if (f.onMetal) {
				REQUIRE(checkGpuDump(generate(), "metal", f.name, ".metal"));
			} else {
				REQUIRE_THROWS_WITH(generate(), Catch::Matchers::StartsWith("NAUT-G007"));
			}
		}
	}
}

#ifdef ENABLE_CUDA_BACKEND
// The real compiler of CUDA code, where it is installed (`pip install nvidia-cuda-nvrtc-cu12` has it). No GPU and no
// driver needed. NAUTILUS_GPU_REQUIRE_NVRTC=1 makes its absence a failure; NAUTILUS_PTXAS names an assembler that then
// compiles the PTX to machine code too.
TEST_CASE("NVRTC compiles the generated CUDA source") {
	std::string why;
	const auto* nvrtc = gpu::cuda::compiler(why);
	if (nvrtc == nullptr) {
		if (std::getenv("NAUTILUS_GPU_REQUIRE_NVRTC") != nullptr) {
			FAIL(why);
		}
		SKIP(why);
	}
	const char* ptxas = std::getenv("NAUTILUS_PTXAS");
	const auto file =
	    (std::filesystem::temp_directory_path() / ("nautilus-" + std::to_string(getpid()) + ".ptx")).string();
	for (const auto& f : launchingFunctions()) {
		for (const bool fastMath : {false, true}) {
			engine::Options options;
			options.setOption("gpu.fastMath", fastMath);
			const auto source = gpu::deviceSourceOf(traceToNir(f.wrapper), gpu::DeviceKind::Cuda, options);
			INFO(f.name);
			std::string ptx;
			REQUIRE_NOTHROW(ptx = gpu::cuda::compileToPtx(*nvrtc, source, 75, fastMath));
			REQUIRE(ptx.find(".entry") != std::string::npos);
			if (ptxas != nullptr) {
				std::ofstream(file) << ptx;
				const auto command = "\"" + std::string(ptxas) + "\" --gpu-name sm_75 -o /dev/null \"" + file + "\"";
				REQUIRE(std::system(command.c_str()) == 0);
			}
		}
	}
	std::filesystem::remove(file);
}

TEST_CASE("NVRTC reports an error with the source and the log") {
	std::string why;
	const auto* nvrtc = gpu::cuda::compiler(why);
	if (nvrtc == nullptr) {
		SKIP(why);
	}
	try {
		gpu::cuda::compileToPtx(*nvrtc, "this is no CUDA", 75, false);
		FAIL("compiled");
	} catch (const gpu::GPUCompileError& e) {
		REQUIRE(e.source() == "this is no CUDA");
		REQUIRE(e.log().find("error") != std::string::npos);
	}
}
#endif

} // namespace nautilus::engine
