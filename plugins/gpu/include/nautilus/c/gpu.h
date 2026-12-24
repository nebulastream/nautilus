/*
 * Nautilus C API: the GPU plugin, as far as host code needs it: devices and their memory (docs/gpu.md).
 *
 * What compiled code does are intrinsics (nautilus_build_call_intrinsic). A kernel is a function of the module that
 * returns nothing. The host function launches it with
 *
 *     "gpu.launch"(PTR kernel, PTR null, U32 grid x, y, z, U32 block x, y, z, PTR arguments, U32 count)
 *
 * where `kernel` is nautilus_build_function_address() and `arguments` a stack slot with 8 bytes for each argument, a
 * narrow one in the low bytes. "gpu.launch" and "gpu.synchronize" may raise an error.
 */
#ifndef NAUTILUS_C_GPU_H
#define NAUTILUS_C_GPU_H

#include "nautilus/c/common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What runs a kernel (option "gpu.device"). */
typedef int32_t NautilusGpuDevice;
enum {
	NAUTILUS_GPU_DEVICE_CUDA = 0,
	NAUTILUS_GPU_DEVICE_METAL = 1,
	NAUTILUS_GPU_DEVICE_CPU = 2,
	NAUTILUS_GPU_DEVICE_EMULATOR = 3, /* the host with full grid semantics, for tests */
};

/* Whether kernels can run on the device in this process. */
NAUTILUS_C_API bool nautilus_gpu_device_is_available(NautilusGpuDevice device);

typedef struct {
	NautilusString name;
	uint64_t total_memory; /* bytes, 0 if unknown */
	uint32_t max_threads_per_block;
	uint32_t max_shared_bytes; /* shared memory of a block */
} NautilusGpuDeviceInfo;
/* Fails with NAUTILUS_ERROR_UNAVAILABLE for a device that is not available. `name` belongs to the caller. */
NAUTILUS_C_API NautilusStatus nautilus_gpu_device_info(NautilusGpuDevice device, NautilusGpuDeviceInfo* out);

/* The device that "gpu.device" selects in `options` (may be NULL), with the environment layered over them. "auto", the
 * default, fails with NAUTILUS_ERROR_UNAVAILABLE without a GPU: no program runs on the CPU without having asked. */
NAUTILUS_C_API NautilusStatus nautilus_gpu_device_of(NautilusOptionsRef options, NautilusGpuDevice* out);

/* Memory on a device, uninitialized. Owned by the caller. */
typedef struct NautilusOpaqueGpuBuffer* NautilusGpuBufferRef;

/* With `managed`, the host reads and writes the memory through the same pointer, though not while a launch that uses it
 * runs. NULL on failure. */
NAUTILUS_C_API NautilusGpuBufferRef nautilus_gpu_buffer_create(NautilusGpuDevice device, size_t bytes, bool managed);
NAUTILUS_C_API void nautilus_gpu_buffer_dispose(NautilusGpuBufferRef buffer);
/* The address that a kernel receives. Host code may use it only if the buffer is managed. */
NAUTILUS_C_API void* nautilus_gpu_buffer_data(NautilusGpuBufferRef buffer);
/* Copies between the host and the buffer, after the launches that the calling thread enqueued before. */
NAUTILUS_C_API NautilusStatus nautilus_gpu_buffer_write(NautilusGpuBufferRef buffer, size_t offset, const void* source,
                                                        size_t bytes);
NAUTILUS_C_API NautilusStatus nautilus_gpu_buffer_read(NautilusGpuBufferRef buffer, size_t offset, void* target,
                                                       size_t bytes);

/* Waits for every launch that the calling thread enqueued with "gpu.launch_async", and reports the error of one that
 * failed. */
NAUTILUS_C_API NautilusStatus nautilus_gpu_wait(void);

/* What the plugin did in this process so far. */
typedef struct {
	uint64_t launches;
	double launch_ms; /* time that the launching threads spent in launches */
	uint64_t device_compiles;
	uint64_t device_compile_hits; /* device modules that were compiled already */
} NautilusGpuStatistics;
NAUTILUS_C_API void nautilus_gpu_statistics(NautilusGpuStatistics* out);

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_GPU_H */
