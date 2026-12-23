#pragma once

#include <cstdint>

// The native entry points of the GPU plugin. Traced code calls them, and the `gpu.partition` pass recognizes the calls
// by these functions: in device code they become built-ins of the device, in host code a launch keeps calling
// `nautilus_gpu_launch`.
//
// The device operations below are also their own CPU implementation: inside a launch on `gpu.device=cpu` or `emulator`
// they answer for the running thread; outside a launch the indices are 0, the dimensions 1 and a barrier does nothing.

extern "C" {

uint32_t nautilus_gpu_thread_idx_x() noexcept;
uint32_t nautilus_gpu_thread_idx_y() noexcept;
uint32_t nautilus_gpu_thread_idx_z() noexcept;

uint32_t nautilus_gpu_block_idx_x() noexcept;
uint32_t nautilus_gpu_block_idx_y() noexcept;
uint32_t nautilus_gpu_block_idx_z() noexcept;

uint32_t nautilus_gpu_block_dim_x() noexcept;
uint32_t nautilus_gpu_block_dim_y() noexcept;
uint32_t nautilus_gpu_block_dim_z() noexcept;

uint32_t nautilus_gpu_grid_dim_x() noexcept;
uint32_t nautilus_gpu_grid_dim_y() noexcept;
uint32_t nautilus_gpu_grid_dim_z() noexcept;

uint32_t nautilus_gpu_lane_idx() noexcept;
uint32_t nautilus_gpu_warp_size() noexcept;

void nautilus_gpu_sync_threads() noexcept;

/// The address of `bytes` bytes of memory that the block shares. `offset` is the place of the allocation in the block's
/// shared memory, which the partition pass assigns; UINT32_MAX as traced.
void* nautilus_gpu_shared_alloca(uint32_t bytes, uint32_t align, uint32_t offset) noexcept;

/// Launches `kernel` on the device its module was compiled for. `argv` holds one 8-byte slot per kernel parameter.
/// As traced, `kernel` is the kernel function and `hostEntry` null; the partition pass replaces them by the kernel's
/// handle and, on the `cpu` and `emulator` devices, by the function that runs one thread. Throws GPUException.
void nautilus_gpu_launch(void* kernel, void* hostEntry, uint32_t gridX, uint32_t gridY, uint32_t gridZ, uint32_t blockX,
                         uint32_t blockY, uint32_t blockZ, void* argv, uint32_t argc);
void nautilus_gpu_launch_async(void* kernel, void* hostEntry, uint32_t gridX, uint32_t gridY, uint32_t gridZ,
                               uint32_t blockX, uint32_t blockY, uint32_t blockZ, void* argv, uint32_t argc);

/// Declares that the next launch of this thread may copy `bytes` bytes at `pointer`, to the device, back, or both.
#define NAUTILUS_GPU_COPY_IN 1u
#define NAUTILUS_GPU_COPY_OUT 2u
void nautilus_gpu_host_buffer(void* pointer, uint64_t bytes, uint32_t copy);

/// Host memory of the calling thread for the results of the blocks of a reduction: 8 bytes for each of
/// NAUTILUS_GPU_REDUCTION_SLOTS blocks, valid until its next reduction.
#define NAUTILUS_GPU_REDUCTION_SLOTS 1024
void* nautilus_gpu_reduction_slots() noexcept;

/// Waits for the asynchronous launches of this thread. Throws GPUException if one failed.
void nautilus_gpu_synchronize();

// 0.3 passed the launch dimensions through these; they do nothing.
void nautilus_gpu_set_grid(uint32_t x, uint32_t y, uint32_t z) noexcept;
void nautilus_gpu_set_block(uint32_t x, uint32_t y, uint32_t z) noexcept;

} // extern "C"
