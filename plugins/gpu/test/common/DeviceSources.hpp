#pragma once

#include "DeviceFunctions.hpp"
#include "Golden.hpp"
#include "NirTestUtil.hpp"
#include "partition/GpuPartition.hpp"
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace nautilus::engine {

/// Requires that @p actual is `data/gpu-tests/<group>/<file>` (nautilus/test/README.md: how to update it).
inline void checkGpuDump(const std::string& actual, const std::string& group, const std::string& file) {
	testing::checkGolden(std::filesystem::path(NAUTILUS_PROGRAM_DATA) / "gpu-tests" / group / file, actual);
}

struct LaunchingFunction {
	std::string name;
	std::function<void()> wrapper;
	bool onMetal = true;
};

/// The functions whose device code has reference files.
inline std::vector<LaunchingFunction> launchingFunctions() {
	using details::createFunctionWrapper;
	return {
	    {"gpuLaunchVecAdd", createFunctionWrapper(gpuLaunchVecAdd)},
	    {"gpuLaunchVecAddDynamic", createFunctionWrapper(gpuLaunchVecAddDynamic)},
	    {"gpuLaunchVecAddBounded", createFunctionWrapper(gpuLaunchVecAddBounded)},
	    {"gpuLaunchClassify", createFunctionWrapper(gpuLaunchClassify)},
	    {"gpuLaunchSaxpy", createFunctionWrapper(gpuLaunchSaxpy)},
	    {"gpuLaunchVecScale", createFunctionWrapper(gpuLaunchVecScale)},
	    {"gpuLaunchPrefixSum", createFunctionWrapper(gpuLaunchPrefixSum)},
	    {"positions", createFunctionWrapper(launchPositions)},
	    {"arguments", createFunctionWrapper(launchArguments)},
	    {"divideI32", createFunctionWrapper(launchDivide<int32_t>)},
	    {"divideI16", createFunctionWrapper(launchDivide<int16_t>)},
	    {"divideI64", createFunctionWrapper(launchDivide<int64_t>)},
	    {"integers", createFunctionWrapper(launchIntegers)},
	    {"bits", createFunctionWrapper(launchBits)},
	    {"floats", createFunctionWrapper(launchFloats)},
	    {"doubles", createFunctionWrapper(launchDoubles), false},
	    {"collatz", createFunctionWrapper(launchCollatz)},
	    {"nestedLoops", createFunctionWrapper(launchNestedLoops)},
	    {"calls", createFunctionWrapper(launchCalls)},
	    {"blockSum", createFunctionWrapper(launchBlockSum)},
	    {"atomics", createFunctionWrapper(launchAtomics)},
	    {"wideAtomics", createFunctionWrapper(launchWideAtomics), false},
	    {"sharedAtomics", createFunctionWrapper(launchSharedAtomics)},
	    {"warps", createFunctionWrapper(launchWarps)},
	    {"pipeline", createFunctionWrapper(launchPipeline)},
	    {"loopSaxpy", createFunctionWrapper(loopSaxpy)},
	    {"loopPlane", createFunctionWrapper(loopPlane)},
	    {"reduceSum", createFunctionWrapper(reduceSum)},
	    {"reduceMin", createFunctionWrapper(reduceMin)},
	    {"loopHostArrays", createFunctionWrapper(loopHostArrays)},
	};
}

} // namespace nautilus::engine
