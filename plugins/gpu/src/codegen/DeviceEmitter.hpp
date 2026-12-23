#pragma once

#include "codegen/DeviceBuiltins.hpp"
#include "partition/DeviceProgram.hpp"
#include "runtime/Device.hpp"

namespace nautilus::gpu::codegen {

/// The source of `program` in CUDA C++ or MSL. Both dialects come from one emitter, so that what executes on Metal
/// exercises the code that generates CUDA. Throws GPUCompileError for code the dialect cannot express.
runtime::DeviceSource emitDeviceSource(const DeviceProgram& program, Dialect dialect, bool fastMath);

} // namespace nautilus::gpu::codegen
