#pragma once

#include "runtime/Device.hpp"
#include <cstdint>
#include <functional>
#include <vector>

namespace nautilus::gpu::runtime {

/// Host memory that a launch copies to the device and back.
struct HostArray {
	uintptr_t begin = 0, end = 0;
	[[nodiscard]] uint64_t bytes() const {
		return end - begin;
	}
};

/// What the pointer arguments of a launch refer to.
struct PointerArguments {
	/// Disjoint, by address: two arguments that overlap share one copy, or the second copy back would undo the first.
	std::vector<HostArray> arrays;
	/// Per parameter the index in `arrays`, or -1 for a value, a null pointer and memory the device can access.
	std::vector<int> arrayOf;
};

/// Sorts out the pointer arguments of `launch`. `accessible(pointer)` says whether the device can use an address as it
/// is; a pointer it cannot use needs a declared size, or the launch is rejected.
PointerArguments resolvePointers(const Launch& launch, const std::function<bool(const void*)>& accessible);

} // namespace nautilus::gpu::runtime
