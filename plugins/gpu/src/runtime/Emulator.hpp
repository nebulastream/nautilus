#pragma once

#include "runtime/Device.hpp"
#include <cstdint>
#include <functional>
#include <string>

// Launches on the host: the `cpu` and `emulator` devices, and interpreted mode.
namespace nautilus::gpu::runtime {

constexpr uint32_t WARP_SIZE = 32;

/// Runs `thread` once per thread of the grid, block by block. With `interleave`, the threads of a block are fibers that
/// can wait for each other, and `sharedBytes` of shared memory exist per block; without it they run one after the
/// other. Throws GPUException for a barrier or warp operation that not every thread it needs reaches, and what a thread
/// throws.
void runGrid(const std::string& kernel, const Dim3& grid, const Dim3& block, uint32_t sharedBytes, bool interleave,
             const std::function<void()>& thread);

// The device operations on the host, for the running thread of the calling OS thread; see gpu.cpp.

/// What the running thread is; zeros and ones outside a launch.
struct ThreadPosition {
	Dim3 thread {0, 0, 0}, block {0, 0, 0}, blockDim, gridDim;
	uint32_t lane = 0;
	uint32_t warpSize = 1;
};
const ThreadPosition& position() noexcept;

void barrier() noexcept;
/// Memory of the block; see `nautilus_gpu_shared_alloca`.
void* sharedMemory(uint32_t bytes, uint32_t align, uint32_t offset) noexcept;

/// The operations of a warp exchange 64-bit words.
enum class WarpOp : uint8_t { Shuffle, ShuffleXor, Any, All, Ballot };
uint64_t warpExchange(WarpOp op, uint64_t value, uint32_t operand) noexcept;

} // namespace nautilus::gpu::runtime
