#include "common/DeviceSources.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include <catch2/catch_all.hpp>
#include <regex>

namespace nautilus::engine {

// Reference files of the module that the partition pass receives: how device operations and launches are traced.
TEST_CASE("GPU Trace Test") {
	using details::createFunctionWrapper;
	const std::vector<std::pair<std::string, std::function<void()>>> tests {
	    {"gpuThreadIdxX", createFunctionWrapper(gpuThreadIdxX)},
	    {"gpuGlobalThreadIdx", createFunctionWrapper(gpuGlobalThreadIdx)},
	    {"gpuThreadIdx3D", createFunctionWrapper(gpuThreadIdx3D)},
	    {"gpuSyncThreadsOnly", createFunctionWrapper(gpuSyncThreadsOnly)},
	    {"gpuBoundedIndex", createFunctionWrapper(gpuBoundedIndex)},
	    {"gpuVectorAdd", createFunctionWrapper(gpuVectorAdd)},
	    {"gpuLaunchVecAdd", createFunctionWrapper(gpuLaunchVecAdd)},
	    {"gpuLaunchVecAddDynamic", createFunctionWrapper(gpuLaunchVecAddDynamic)},
	    {"gpuLaunchSaxpy", createFunctionWrapper(gpuLaunchSaxpy)},
	    {"gpuLaunchClassify", createFunctionWrapper(gpuLaunchClassify)},
	    {"gpuLaunchPrefixSum", createFunctionWrapper(gpuLaunchPrefixSum)},
	    {"blockSum", createFunctionWrapper(launchBlockSum)},
	    {"hostArrays", createFunctionWrapper(launchHostArrays)},
	    {"pipeline", createFunctionWrapper(launchPipeline)},
	};
	for (const auto& [name, wrapper] : tests) {
		DYNAMIC_SECTION(name) {
			const auto module = traceToNir(wrapper);
			REQUIRE(nir::verify(module).empty());
			// host addresses differ from run to run
			const auto text = std::regex_replace(nir::print(module), std::regex("0x[0-9a-f]+"), "0x0");
			REQUIRE(checkGpuDump(text, "nir", name, ".nir"));
		}
	}
}

} // namespace nautilus::engine
