#pragma once

#include "runtime/Device.hpp"
#include <memory>

namespace nautilus::gpu::validate {

/// Dispatches a loaded kernel with the calls of the vendor's API alone, as a program without the plugin does: the
/// reference for the overhead of a launch. One pointer to device memory of its own, one block, and it waits.
class DirectDispatch {
public:
	virtual ~DirectDispatch() = default;
	virtual void run() = 0;
};

/// Null if this build has no API for the device.
std::unique_ptr<DirectDispatch> makeDirectDispatch(const runtime::Kernel& kernel, uint32_t block);

#ifdef __APPLE__
std::unique_ptr<DirectDispatch> makeMetalDispatch(const runtime::Kernel& kernel, uint32_t block);
#endif

} // namespace nautilus::gpu::validate
