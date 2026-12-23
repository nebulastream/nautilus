#include <cstdint>
#include <iostream>
#include <nautilus/Engine.hpp>
#include <nautilus/gpu/gpu.hpp>
#include <nautilus/gpu/memory.hpp>
#include <string>
#include <vector>

using namespace nautilus;

// vecAdd kernel: c[i] = a[i] + b[i], one thread per element.
static auto vecAddKernel =
    gpu::NautilusKernelFunction {"vecAdd", [](val<float*> a, val<float*> b, val<float*> c, val<uint32_t> n) {
	                                 auto i = gpu::globalIdx_x();
	                                 if (i < n) {
		                                 c[i] = a[i] + b[i];
	                                 }
                                 }};

// Host function: launches as many blocks of 256 threads as n elements need.
void launchVecAdd(val<float*> a, val<float*> b, val<float*> c, val<uint32_t> n) {
	gpu::launch(vecAddKernel, gpu::GridDim {(n + 255u) / 256u}, gpu::BlockDim {256u}, a, b, c, n);
}

// demo-gpu [auto|cuda|metal|cpu|emulator]
int main(int argc, char** argv) {
	constexpr uint32_t N = 1000000;

	try {
		engine::Options options;
		options.setOption("gpu.device", std::string(argc > 1 ? argv[1] : "auto"));
		const auto device = gpu::deviceOf(options);
		std::cout << "Device: " << gpu::deviceInfo(device).name << "\n";

		std::vector<float> a(N), b(N), c(N);
		for (uint32_t i = 0; i < N; ++i) {
			a[i] = float(i);
			b[i] = float(2 * i);
		}
		// Memory of the device; it stays there between launches.
		gpu::DeviceBuffer<float> deviceA(a, device), deviceB(b, device), deviceC(N, device);

		engine::NautilusEngine engine(options);
		auto fn = engine.registerFunction(launchVecAdd);
		fn(deviceA.get(), deviceB.get(), deviceC.get(), N);
		deviceC.copyTo(c);

		std::cout << "vecAdd over " << N << " floats: a[i] + b[i] = i + 2*i = 3*i\n";
		std::cout << "  c[1]  = " << c[1] << "  (expected 3)\n";
		std::cout << "  c[42] = " << c[42] << "  (expected 126)\n";
		for (uint32_t i = 0; i < N; ++i) {
			if (c[i] != float(i) + float(2 * i)) {
				std::cout << "MISMATCH at " << i << "\n";
				return 1;
			}
		}
		std::cout << "OK\n";
		return 0;
	} catch (const gpu::GPUException& e) {
		std::cerr << e.what() << "\n";
		return 1;
	}
}
