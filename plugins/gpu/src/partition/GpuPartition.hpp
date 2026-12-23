#pragma once

#include "nautilus/extensions/PassInfo.hpp"
#include "nautilus/gpu/runtime.hpp"
#include "nautilus/nir/Module.hpp"
#include <optional>
#include <string>

namespace nautilus::gpu {

/// The pass `gpu.partition`: compiles the kernels that a module launches for the selected device, and makes the
/// launches refer to the compiled kernels. What is left of the module is plain host code for the engine's backend.
/// Returns nothing for a module without launches.
std::optional<nir::Module> partition(const nir::Module& in, const ext::PassEnvironment& env);

/// The source of the kernels that `in` launches, in CUDA C++ or MSL. Needs no device.
std::string deviceSourceOf(const nir::Module& in, DeviceKind kind, const engine::Options& options);

/// Registers `partition` as a required pass before lowering.
void registerPartitionPass();

} // namespace nautilus::gpu
