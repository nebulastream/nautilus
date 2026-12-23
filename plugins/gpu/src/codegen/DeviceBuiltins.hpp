#pragma once

#include "nautilus/gpu/runtime.hpp"
#include <string>
#include <string_view>
#include <vector>

// What the intrinsics that a kernel may call are on each device.
namespace nautilus::gpu::codegen {

enum class Dialect : uint8_t { Cuda, Metal };

/// The expression of a mathematical or bit intrinsic (`std.sqrt_f32`) in a dialect: `$0`, `$1` … are its operands,
/// integers in their unsigned type. Null if the device has none.
const char* builtinExpression(std::string_view intrinsic, Dialect dialect);

/// Whether any device implements the intrinsic: the mathematical functions, the operations of device code (`gpu.*`) and
/// `memcpy` and its siblings. The rest of the host's functions does not exist on a device.
bool isDeviceFunction(std::string_view intrinsic);

/// The operations that make the threads of a block wait for each other or share memory.
bool interleavesThreads(std::string_view intrinsic);

/// Host functions of the plugin, which device code may not call.
bool isLaunch(std::string_view intrinsic);
bool isHostOperation(std::string_view intrinsic);

/// The definition of a helper function of generated code (`naut_…`), written once per module that uses it.
std::string_view helperDefinition(std::string_view name, Dialect dialect);

} // namespace nautilus::gpu::codegen
