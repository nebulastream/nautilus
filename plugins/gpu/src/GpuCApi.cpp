#include "nautilus/api/c/CApiInternal.hpp"
#include "nautilus/c/gpu.h"
#include "nautilus/gpu/memory.hpp"
#include "nautilus/gpu/runtime.hpp"

using namespace nautilus;
using namespace nautilus::capi;

struct NautilusOpaqueGpuBuffer {
	gpu::details::Allocation allocation;
	size_t bytes;
};

namespace {

static_assert(NAUTILUS_GPU_DEVICE_CUDA == static_cast<int>(gpu::DeviceKind::Cuda));
static_assert(NAUTILUS_GPU_DEVICE_METAL == static_cast<int>(gpu::DeviceKind::Metal));
static_assert(NAUTILUS_GPU_DEVICE_CPU == static_cast<int>(gpu::DeviceKind::Cpu));
static_assert(NAUTILUS_GPU_DEVICE_EMULATOR == static_cast<int>(gpu::DeviceKind::Emulator));

gpu::DeviceKind kindOf(NautilusGpuDevice device) {
	require(device >= NAUTILUS_GPU_DEVICE_CUDA && device <= NAUTILUS_GPU_DEVICE_EMULATOR, "unknown device");
	return static_cast<gpu::DeviceKind>(device);
}

void requireWithin(const NautilusOpaqueGpuBuffer& buffer, size_t offset, size_t bytes) {
	require(offset <= buffer.bytes && bytes <= buffer.bytes - offset, "the range is not inside of the buffer");
}

} // namespace

bool nautilus_gpu_device_is_available(NautilusGpuDevice device) {
	return guarded(false, [&] { return gpu::isAvailable(kindOf(device)); });
}

NautilusStatus nautilus_gpu_device_info(NautilusGpuDevice device, NautilusGpuDeviceInfo* out) {
	return status([&] {
		require(out != nullptr, "out is NULL");
		*out = {};
		const auto kind = kindOf(device);
		const auto info = reportAs(NAUTILUS_ERROR_UNAVAILABLE, [&] { return gpu::deviceInfo(kind); });
		*out = {own(info.name), info.totalMemory, info.maxThreadsPerBlock, info.maxSharedBytes};
	});
}

NautilusStatus nautilus_gpu_device_of(NautilusOptionsRef options, NautilusGpuDevice* out) {
	return status([&] {
		require(out != nullptr, "out is NULL");
		*out = static_cast<NautilusGpuDevice>(
		    reportAs(NAUTILUS_ERROR_UNAVAILABLE, [&] { return gpu::deviceOf(optionsOf(options)); }));
	});
}

NautilusGpuBufferRef nautilus_gpu_buffer_create(NautilusGpuDevice device, size_t bytes, bool managed) {
	return guarded<NautilusGpuBufferRef>(nullptr, [&] {
		const auto kind = kindOf(device);
		return new NautilusOpaqueGpuBuffer {gpu::details::Allocation(bytes, kind, managed), bytes};
	});
}

void nautilus_gpu_buffer_dispose(NautilusGpuBufferRef buffer) {
	delete buffer;
}

void* nautilus_gpu_buffer_data(NautilusGpuBufferRef buffer) {
	return buffer == nullptr ? nullptr : buffer->allocation.get();
}

NautilusStatus nautilus_gpu_buffer_write(NautilusGpuBufferRef buffer, size_t offset, const void* source, size_t bytes) {
	return status([&] {
		require(buffer != nullptr && (source != nullptr || bytes == 0), "buffer or source is NULL");
		requireWithin(*buffer, offset, bytes);
		buffer->allocation.write(offset, source, bytes);
	});
}

NautilusStatus nautilus_gpu_buffer_read(NautilusGpuBufferRef buffer, size_t offset, void* target, size_t bytes) {
	return status([&] {
		require(buffer != nullptr && (target != nullptr || bytes == 0), "buffer or target is NULL");
		requireWithin(*buffer, offset, bytes);
		buffer->allocation.read(offset, target, bytes);
	});
}

NautilusStatus nautilus_gpu_wait(void) {
	return status([] { reportAs(NAUTILUS_ERROR_EXCEPTION, [] { gpu::synchronize(); }); });
}

void nautilus_gpu_statistics(NautilusGpuStatistics* out) {
	if (out != nullptr) {
		const auto statistics = gpu::statistics();
		*out = {statistics.launches, statistics.launchMs, statistics.deviceCompiles, statistics.deviceCompileHits};
	}
}
