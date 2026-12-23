#include <algorithm>
#include <cstdint>
#include <iostream>
#include <nautilus/Engine.hpp>
#include <nautilus/gpu/memory.hpp>
#include <nautilus/gpu/parallel.hpp>
#include <string>
#include <vector>

using namespace nautilus;

// Runs on the host; the bodies of the loops run on the device, once per element.
val<float> addAll(val<const float*> a, val<const float*> b, val<float*> c, val<uint32_t> n) {
	gpu::parallelFor(
	    "add", n, [](val<uint32_t> i, val<const float*> a, val<const float*> b, val<float*> c) { c[i] = a[i] + b[i]; },
	    a, b, c);
	return gpu::parallelReduce("largest", n, gpu::Max {}, [](val<uint32_t> i, val<float*> c) { return c[i]; }, c);
}

// demo-gpu [auto|cuda|metal|cpu|emulator]
int main(int argc, char** argv) {
	constexpr uint32_t N = 1000000;

	try {
		engine::Options options;
		options.setOption("gpu.device", std::string(argc > 1 ? argv[1] : "auto"));
		const auto device = gpu::deviceOf(options);
		std::cout << "Device: " << gpu::deviceInfo(device).name << "\n";

		std::vector<float> a(N), b(N);
		for (uint32_t i = 0; i < N; ++i) {
			a[i] = float(i);
			b[i] = float(2 * i);
		}
		// Memory of the device; it stays there between launches.
		gpu::DeviceBuffer deviceA(a, device), deviceB(b, device);
		gpu::DeviceBuffer<float> deviceC(N, device);

		engine::NautilusEngine engine(options);
		auto fn = engine.registerFunction(addAll);
		const float largest = fn(deviceA.get(), deviceB.get(), deviceC.get(), N);
		const auto c = deviceC.toVector();

		std::cout << "Adding " << N << " floats: a[i] + b[i] = i + 2*i = 3*i\n";
		std::cout << "  c[1]  = " << c[1] << "  (expected 3)\n";
		std::cout << "  c[42] = " << c[42] << "  (expected 126)\n";
		std::cout << "  max   = " << largest << "  (expected " << *std::max_element(c.begin(), c.end()) << ")\n";
		for (uint32_t i = 0; i < N; ++i) {
			if (c[i] != float(i) + float(2 * i)) {
				std::cout << "MISMATCH at " << i << "\n";
				return 1;
			}
		}
		if (largest != c[N - 1]) {
			std::cout << "MISMATCH of the reduction\n";
			return 1;
		}
		std::cout << "OK\n";
		return 0;
	} catch (const gpu::GPUException& e) {
		std::cerr << e.what() << "\n";
		return 1;
	}
}
