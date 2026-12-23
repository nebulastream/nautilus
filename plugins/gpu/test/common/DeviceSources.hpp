#pragma once

#include "DeviceFunctions.hpp"
#include "nautilus/CompilableFunction.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include "partition/GpuPartition.hpp"
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <list>
#include <sstream>
#include <string>
#include <vector>

namespace nautilus::engine {

/// The SSA module that the pipeline makes of a function.
inline nir::Module traceToNir(std::function<void()> wrapper) {
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", std::move(wrapper));
	common::Arena arena;
	return conversion::convert(tracing::nirtrace::NirTracer::Trace(functions, engine::Options(), arena).module);
}

/// Compares with `data/gpu-tests/<group>/<name><extension>`. A missing file is written and the check fails, as for the
/// reference dumps of nautilus/test/data.
inline bool checkGpuDump(const std::string& actual, const std::string& group, const std::string& name,
                         const std::string& extension) {
	const auto path = std::filesystem::path(GPU_TEST_DATA_FOLDER) / "gpu-tests" / group / (name + extension);
	if (!std::filesystem::exists(path)) {
		std::cerr << "File does not exist: " << path << " Initializing with current dump. Please Rerun.\n";
		std::filesystem::create_directories(path.parent_path());
		std::ofstream(path) << actual;
		return false;
	}
	std::stringstream expected;
	expected << std::ifstream(path).rdbuf();
	if (expected.str() == actual) {
		return true;
	}
	std::cerr << path << " differs from:\n" << actual;
	return false;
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
