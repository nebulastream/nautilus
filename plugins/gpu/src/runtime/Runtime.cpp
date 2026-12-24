#include "nautilus/gpu/runtime.hpp"
#include "nautilus/gpu/config.hpp"
#include "nautilus/gpu/intrinsic_targets.hpp"
#include "nautilus/gpu/memory.hpp"
#include "runtime/Device.hpp"
#include "runtime/Statistics.hpp"
#include <algorithm>
#include <array>
#include <cstdlib>
#include <cstring>
#include <mutex>

namespace nautilus::gpu {

std::string_view deviceName(DeviceKind kind) {
	switch (kind) {
	case DeviceKind::Cuda:
		return "cuda";
	case DeviceKind::Metal:
		return "metal";
	case DeviceKind::Cpu:
		return "cpu";
	case DeviceKind::Emulator:
		return "emulator";
	}
	return "unknown";
}

GPUCompileError::GPUCompileError(const std::string& message, std::string source, std::string log)
    : GPUException(message), source_(std::move(source)), log_(std::move(log)) {
}

namespace runtime {
namespace {

struct DeviceSlot {
	std::once_flag once;
	Device* device = nullptr;
	std::string why;
};

DeviceSlot& slotOf(DeviceKind kind) {
	static std::array<DeviceSlot, 4> slots;
	auto& slot = slots[static_cast<size_t>(kind)];
	std::call_once(slot.once, [&] {
		std::unique_ptr<Device> device;
		switch (kind) {
		case DeviceKind::Cuda:
#ifdef ENABLE_CUDA_BACKEND
			device = makeCudaDevice(slot.why);
#else
			slot.why = "Nautilus was built without ENABLE_CUDA_BACKEND";
#endif
			break;
		case DeviceKind::Metal:
#if defined(ENABLE_METAL_BACKEND) && defined(__APPLE__)
			device = makeMetalDevice(slot.why);
#elif defined(ENABLE_METAL_BACKEND)
			slot.why = "Metal exists on macOS only";
#else
			slot.why = "Nautilus was built without ENABLE_METAL_BACKEND";
#endif
			break;
		case DeviceKind::Cpu:
		case DeviceKind::Emulator:
			device = makeHostDevice(kind);
			break;
		}
		// Never destroyed: a buffer or a module of static storage duration may outlive any order of destruction we
		// could choose, and the driver releases its resources with the process.
		slot.device = device.release();
	});
	return slot;
}

/// The host arrays a thread declared for its next launch: a kernel has a handful of them.
thread_local std::vector<HostArray> declaredArrays;

/// Devices on which this thread has launched asynchronously and not yet synchronized.
thread_local std::array<bool, 4> pendingAsync {};

void validate(const Kernel& kernel, const Dim3& block, uint32_t argc) {
	auto text = [](const Dim3& d) {
		return std::to_string(d.x) + " x " + std::to_string(d.y) + " x " + std::to_string(d.z);
	};
	const auto where = "launch of kernel '" + kernel.name + "': ";
	if (argc != kernel.params.size()) {
		throw GPUException(where + std::to_string(argc) + " arguments for " + std::to_string(kernel.params.size()) +
		                   " parameters");
	}
	if (block.count() == 0) {
		throw GPUException(where + "the block " + text(block) + " has a dimension of 0");
	}
	const auto limit = kernel.maxThreadsPerBlock;
	if (limit != 0 && (block.x > limit || block.y > limit || block.z > limit || block.count() > limit)) {
		throw GPUException(where + "a block of " + text(block) + " threads exceeds the limit of " +
		                   std::to_string(limit) + " threads per block of the device " +
		                   std::string(deviceName(kernel.kind)));
	}
}

void launchKernel(void* handle, void* hostEntry, Dim3 grid, Dim3 block, void* argv, uint32_t argc, bool async) {
	ClearDeclarations clear;
	uint64_t magic = 0;
	std::memcpy(&magic, handle, sizeof(magic));
	if (magic != Kernel::MAGIC) {
		throw GPUException("a kernel launch was compiled without the pass 'gpu.partition': GPU launches need the "
		                   "default pipeline (tracing.nirTracer=true)");
	}
	auto& kernel = *static_cast<Kernel*>(handle);
	if (kernel.device == nullptr) {
		throw GPUException("kernel '" + kernel.name + "' was generated with gpu.codegenOnly=true and cannot run");
	}
	validate(kernel, block, argc);
	if (grid.count() == 0) {
		// a grid computed from an empty input: nothing to run, on every device (CUDA itself would raise an error)
		return;
	}
	Launch launch;
	launch.kernel = &kernel;
	launch.hostEntry = reinterpret_cast<void (*)(void*)>(hostEntry);
	launch.grid = grid;
	launch.block = block;
	launch.argv = static_cast<uint64_t*>(argv);
	launch.async = async;
	pendingAsync[static_cast<size_t>(kernel.kind)] |= async;
	LaunchTimer timer;
	kernel.device->launch(launch);
}

} // namespace

Device* findDevice(DeviceKind kind) {
	return slotOf(kind).device;
}

void replaceDevice(DeviceKind kind, std::unique_ptr<Device> device) {
	slotOf(kind).device = device.release();
}

Device& requireDevice(DeviceKind kind) {
	auto& slot = slotOf(kind);
	if (slot.device == nullptr) {
		throw GPUException("no " + std::string(deviceName(kind)) + " device: " + slot.why +
		                   ". Set gpu.device=cpu or gpu.device=emulator to run kernels on the host");
	}
	return *slot.device;
}

ClearDeclarations::~ClearDeclarations() {
	declaredArrays.clear();
}

HostArray declaredHostArray(const void* pointer) {
	HostArray result;
	for (const auto& array : declaredArrays) {
		if (array.begin == reinterpret_cast<uintptr_t>(pointer) && array.bytes() != 0) {
			// an array may be passed twice, for example to be read and to be written
			result = result.bytes() == 0 ? array : result.unite(array);
		}
	}
	return result;
}

std::string describeArgument(const Kernel& kernel, size_t index) {
	return "kernel '" + kernel.name + "', argument " + std::to_string(index);
}

void rejectPointer(const Kernel& kernel, size_t index) {
	throw GPUException(describeArgument(kernel, index) + ": the pointer is not in memory the device " +
	                   std::string(deviceName(kernel.kind)) +
	                   " can access. Allocate the data with gpu::DeviceBuffer or gpu::ManagedBuffer, or pass "
	                   "gpu::copyIn, copyOut or copyInOut(pointer, count) to have the launch copy it");
}

} // namespace runtime

runtime::Counters& runtime::counters() {
	static Counters counters;
	return counters;
}

Statistics statistics() {
	const auto& c = runtime::counters();
	return {.launches = c.launches.load(),
	        .launchMs = static_cast<double>(c.launchNanoseconds.load()) / 1e6,
	        .kernelMs = static_cast<double>(c.kernelNanoseconds.load()) / 1e6,
	        .timedLaunches = c.timedLaunches.load(),
	        .deviceCompiles = c.deviceCompiles.load(),
	        .deviceCompileHits = c.deviceCompileHits.load()};
}

bool isAvailable(DeviceKind kind) {
	return runtime::findDevice(kind) != nullptr;
}

DeviceInfo deviceInfo(DeviceKind kind) {
	return runtime::requireDevice(kind).info();
}

namespace {

/// The value of `key` in NAUTILUS_OPTIONS, which an engine layers over the options it is given.
std::string environmentOption(std::string_view key) {
	const char* text = std::getenv("NAUTILUS_OPTIONS");
	std::string value;
	for (std::string_view rest = text != nullptr ? text : ""; !rest.empty();) {
		const auto end = rest.find(';');
		const auto entry = rest.substr(0, end);
		rest = end == std::string_view::npos ? std::string_view {} : rest.substr(end + 1);
		if (entry.size() > key.size() && entry.starts_with(key) && entry[key.size()] == '=') {
			value = entry.substr(key.size() + 1);
		}
	}
	return value;
}

DeviceKind resolveDevice(const std::string& name) {
	for (auto kind : {DeviceKind::Cuda, DeviceKind::Metal, DeviceKind::Cpu, DeviceKind::Emulator}) {
		if (name == deviceName(kind)) {
			return kind;
		}
	}
	if (name != "auto") {
		throw GPUException("gpu.device='" + name + "' is not one of cuda, metal, cpu, emulator and auto");
	}
	for (auto kind : {DeviceKind::Cuda, DeviceKind::Metal}) {
		if (isAvailable(kind)) {
			return kind;
		}
	}
	throw GPUException("gpu.device=auto found no GPU (cuda: " + runtime::slotOf(DeviceKind::Cuda).why + "; metal: " +
	                   runtime::slotOf(DeviceKind::Metal).why + "). Set gpu.device=cpu to run kernels on the host");
}

} // namespace

DeviceKind runtime::deviceOfEngine(const engine::Options& options) {
	return resolveDevice(options.getOptionOrDefault("gpu.device", std::string("auto")));
}

DeviceKind deviceOf(const engine::Options& options) {
	auto fromEnvironment = environmentOption("gpu.device");
	return fromEnvironment.empty() ? runtime::deviceOfEngine(options) : resolveDevice(fromEnvironment);
}

DeviceKind defaultDevice() {
	return deviceOf(engine::Options());
}

void runtime::synchronizeDevices() {
	// every device is waited for even if the first one raises an error
	std::exception_ptr error;
	for (size_t i = 0; i < runtime::pendingAsync.size(); ++i) {
		if (!runtime::pendingAsync[i]) {
			continue;
		}
		runtime::pendingAsync[i] = false;
		try {
			runtime::requireDevice(static_cast<DeviceKind>(i)).synchronize();
		} catch (...) {
			error = error ? error : std::current_exception();
		}
	}
	if (error) {
		std::rethrow_exception(error);
	}
}

namespace details {

Allocation::Allocation(size_t bytes, DeviceKind device, bool managed)
    // an empty buffer still has an address of its own, which a kernel can receive
    : pointer_(runtime::requireDevice(device).allocate(std::max<size_t>(bytes, 1), managed)), bytes_(bytes),
      device_(device), managed_(managed) {
}

Allocation::~Allocation() {
	if (pointer_ != nullptr) {
		runtime::requireDevice(device_).release(pointer_, managed_);
	}
}

void Allocation::check(size_t offset, size_t bytes) const {
	if (offset > bytes_ || bytes > bytes_ - offset) {
		throw GPUException("a copy of " + std::to_string(bytes) + " bytes at offset " + std::to_string(offset) +
		                   " exceeds a buffer of " + std::to_string(bytes_) + " bytes");
	}
}

void Allocation::write(size_t offset, const void* source, size_t bytes) {
	check(offset, bytes);
	if (bytes != 0) {
		runtime::requireDevice(device_).copyToDevice(static_cast<char*>(pointer_) + offset, source, bytes);
	}
}

void Allocation::read(size_t offset, void* target, size_t bytes) const {
	check(offset, bytes);
	if (bytes != 0) {
		runtime::requireDevice(device_).copyToHost(target, static_cast<const char*>(pointer_) + offset, bytes);
	}
}

} // namespace details
} // namespace nautilus::gpu

using namespace nautilus::gpu;

extern "C" {

void nautilus_gpu_launch(void* kernel, void* hostEntry, uint32_t gridX, uint32_t gridY, uint32_t gridZ, uint32_t blockX,
                         uint32_t blockY, uint32_t blockZ, void* argv, uint32_t argc) {
	runtime::launchKernel(kernel, hostEntry, {gridX, gridY, gridZ}, {blockX, blockY, blockZ}, argv, argc, false);
}

void nautilus_gpu_launch_async(void* kernel, void* hostEntry, uint32_t gridX, uint32_t gridY, uint32_t gridZ,
                               uint32_t blockX, uint32_t blockY, uint32_t blockZ, void* argv, uint32_t argc) {
	runtime::launchKernel(kernel, hostEntry, {gridX, gridY, gridZ}, {blockX, blockY, blockZ}, argv, argc, true);
}

void nautilus_gpu_host_buffer(void* pointer, uint64_t bytes, uint32_t copy) {
	const auto begin = reinterpret_cast<uintptr_t>(pointer);
	runtime::declaredArrays.push_back(
	    {begin, begin + bytes, (copy & NAUTILUS_GPU_COPY_IN) != 0, (copy & NAUTILUS_GPU_COPY_OUT) != 0});
}

void* nautilus_gpu_reduction_slots() noexcept {
	thread_local std::array<uint64_t, NAUTILUS_GPU_REDUCTION_SLOTS> slots;
	return slots.data();
}

void nautilus_gpu_synchronize() {
	runtime::synchronizeDevices();
}

} // extern "C"
