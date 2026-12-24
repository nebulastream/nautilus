#include "nautilus/logging.hpp"
#include "runtime/CudaApi.hpp"
#include "runtime/Device.hpp"
#include "runtime/HostArrays.hpp"
#include "runtime/Statistics.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <deque>

namespace nautilus::gpu::runtime {

namespace {

using namespace cuda;

class CudaDevice;

/// The primary context of the device, which the CUDA runtime API of the application uses too, current for a scope.
class ContextScope {
public:
	explicit ContextScope(const CudaDevice& device);
	~ContextScope();
	ContextScope(const ContextScope&) = delete;
	ContextScope& operator=(const ContextScope&) = delete;

private:
	const DriverApi& api_;
};

class CudaModule final : public DeviceModule {
public:
	explicit CudaModule(const CudaDevice& device) : device_(device) {
	}
	~CudaModule() override;
	DriverModule module = nullptr;

private:
	const CudaDevice& device_;
};

/// Two events of a stream, before and after a kernel. Used and destroyed with the context current.
class KernelTiming {
public:
	explicit KernelTiming(const DriverApi& api) : api_(api) {
	}
	~KernelTiming() {
		for (auto event : {start, end}) {
			if (event != nullptr) {
				api_.eventDestroy(event);
			}
		}
	}
	KernelTiming(const KernelTiming&) = delete;
	KernelTiming& operator=(const KernelTiming&) = delete;
	Event start = nullptr, end = nullptr;

private:
	const DriverApi& api_;
};

/// What a thread that launches keeps: its stream, which orders its launches, and device memory for host arrays.
struct ThreadState {
	const CudaDevice* device = nullptr;
	Stream stream = nullptr;
	struct Staging {
		DevicePointer pointer = 0;
		size_t bytes = 0;
	};
	std::vector<Staging> staging;
	/// Of the timed launches whose time is not known yet, in their order.
	std::deque<KernelTiming> timings;
	~ThreadState();
};

class CudaDevice final : public Device {
public:
	CudaDevice(const DriverApi& api, DeviceId id) : api(api), id_(id) {
		check(api.primaryCtxRetain(&context, id), "cuDevicePrimaryCtxRetain");
		info_.kind = DeviceKind::Cuda;
		char name[256] = {};
		check(api.deviceGetName(name, sizeof(name) - 1, id), "cuDeviceGetName");
		info_.name = name;
		size_t memory = 0;
		check(api.deviceTotalMem(&memory, id), "cuDeviceTotalMem");
		info_.totalMemory = memory;
		info_.maxThreadsPerBlock = static_cast<uint32_t>(attribute(DEVICE_MAX_THREADS_PER_BLOCK));
		info_.maxSharedBytes = static_cast<uint32_t>(attribute(DEVICE_MAX_SHARED_MEMORY_PER_BLOCK));
		capability_ = attribute(DEVICE_COMPUTE_CAPABILITY_MAJOR) * 10 + attribute(DEVICE_COMPUTE_CAPABILITY_MINOR);
		accessesHostMemory_ = attribute(DEVICE_PAGEABLE_MEMORY_ACCESS) != 0;
		check(api.driverGetVersion(&driverVersion_), "cuDriverGetVersion");
		log::warn(
		    "The CUDA device of the GPU plugin is experimental: its code is compiled in CI, but not executed there");
	}

	void check(Result result, const std::string& what) const {
		if (result == SUCCESS) {
			return;
		}
		const char *name = nullptr, *description = nullptr;
		api.getErrorName(result, &name);
		api.getErrorString(result, &description);
		throw GPUException(what + " failed: " + (name != nullptr ? name : "error " + std::to_string(result)) +
		                   (description != nullptr ? std::string(" (") + description + ")" : ""));
	}

	DeviceInfo info() const override {
		return info_;
	}

	std::string toolchain() const override {
		std::string why;
		int major = 0, minor = 0;
		if (const auto* nvrtc = compiler(why)) {
			nvrtc->version(&major, &minor);
		}
		return "cc" + std::to_string(capability_) + "-driver" + std::to_string(driverVersion_) + "-nvrtc" +
		       std::to_string(major) + "." + std::to_string(minor);
	}

	std::shared_ptr<DeviceModule> load(const DeviceSource& source) override {
		std::string why;
		const auto* nvrtc = compiler(why);
		if (nvrtc == nullptr) {
			throw GPUException("the CUDA device needs NVRTC to compile kernels: " + why);
		}
		const auto ptx = compileToPtx(*nvrtc, source.source, capability_, source.fastMath);

		ContextScope scope(*this);
		auto result = std::make_shared<CudaModule>(*this);
		std::array<char, 8192> log {};
		int options[] = {JIT_ERROR_LOG_BUFFER, JIT_ERROR_LOG_BUFFER_SIZE_BYTES};
		// the driver takes an integer option in the bits of a pointer
		void* values[] = {log.data(), reinterpret_cast<void*>(static_cast<uintptr_t>(log.size() - 1))};
		const auto loaded = api.moduleLoadDataEx(&result->module, ptx.c_str(), 2, options, values);
		if (loaded != SUCCESS) {
			result->module = nullptr;
			const char* name = nullptr;
			api.getErrorName(loaded, &name);
			throw GPUCompileError(std::string("the CUDA driver rejected the device code: ") +
			                          (name != nullptr ? name : "unknown error") + "\n" + log.data(),
			                      source.source, log.data());
		}
		for (const auto& entry : source.kernels) {
			auto kernel = std::make_unique<Kernel>(entry.kernel);
			Function function = nullptr;
			check(api.moduleGetFunction(&function, result->module, entry.symbol.c_str()),
			      "cuModuleGetFunction for kernel '" + kernel->name + "'");
			int limit = 0;
			check(api.funcGetAttribute(&limit, FUNCTION_MAX_THREADS_PER_BLOCK, function), "cuFuncGetAttribute");
			kernel->device = this;
			kernel->kind = DeviceKind::Cuda;
			kernel->native = function;
			kernel->maxThreadsPerBlock = static_cast<uint32_t>(limit);
			for (const auto& [name, which] :
			     {std::pair {"registers", FUNCTION_NUM_REGS}, std::pair {"localBytes", FUNCTION_LOCAL_SIZE_BYTES}}) {
				int value = 0;
				if (api.funcGetAttribute(&value, which, function) == SUCCESS) {
					kernel->resources.emplace_back(name, value);
				}
			}
			result->kernels.push_back(std::move(kernel));
		}
		return result;
	}

	void launch(const Launch& l) override {
		ContextScope scope(*this);
		auto& thread = threadState();
		const auto& kernel = *l.kernel;
		const auto what = "launch of kernel '" + kernel.name + "'";
		const auto count = kernel.params.size();

		// The driver copies the values while it enqueues the launch, so an asynchronous one keeps nothing of the
		// caller.
		std::vector<uint64_t> values(l.argv, l.argv + count);
		const auto pointers = resolvePointers(l, [&](const void* p) { return accessible(p); });
		// a launch that fails halfway leaves no copy behind that uses the arrays of the caller
		struct Settle {
			const DriverApi& api;
			Stream stream;
			bool needed;
			~Settle() {
				if (needed) {
					api.streamSynchronize(stream);
				}
			}
		} settle {api, thread.stream, !pointers.arrays.empty()};
		for (size_t i = 0; i < pointers.arrays.size(); ++i) {
			const auto& array = pointers.arrays[i];
			const auto target = staging(thread, i, array.bytes());
			if (array.copyIn) {
				check(api.memcpyHtoDAsync(target, reinterpret_cast<const void*>(array.begin), array.bytes(),
				                          thread.stream),
				      what + ": copy to the device");
			}
		}
		std::vector<void*> parameters(count);
		for (size_t i = 0; i < count; ++i) {
			if (const int a = pointers.arrayOf[i]; a >= 0) {
				const auto n = static_cast<size_t>(a);
				values[i] = thread.staging[n].pointer + (values[i] - pointers.arrays[n].begin);
			}
			parameters[i] = &values[i];
		}
		if (kernel.timed) {
			auto& timing = thread.timings.emplace_back(api);
			check(api.eventCreate(&timing.start, 0), "cuEventCreate");
			check(api.eventCreate(&timing.end, 0), "cuEventCreate");
			check(api.eventRecord(timing.start, thread.stream), "cuEventRecord");
		}
		check(api.launchKernel(static_cast<Function>(kernel.native), l.grid.x, l.grid.y, l.grid.z, l.block.x, l.block.y,
		                       l.block.z, 0, thread.stream, parameters.data(), nullptr),
		      what);
		if (kernel.timed) {
			check(api.eventRecord(thread.timings.back().end, thread.stream), "cuEventRecord");
			readTimings(thread); // of the launches before this one that have finished
		}
		for (size_t i = 0; i < pointers.arrays.size(); ++i) {
			const auto& array = pointers.arrays[i];
			if (array.copyOut) {
				check(api.memcpyDtoHAsync(reinterpret_cast<void*>(array.begin), thread.staging[i].pointer,
				                          array.bytes(), thread.stream),
				      what + ": copy from the device");
			}
		}
		if (!l.async || !pointers.arrays.empty()) {
			settle.needed = false;
			wait(thread, what);
		}
	}

	void synchronize() override {
		ContextScope scope(*this);
		wait(threadState(), "an asynchronous launch");
	}

	void* allocate(size_t bytes, bool managed) override {
		ContextScope scope(*this);
		DevicePointer pointer = 0;
		check(managed ? api.memAllocManaged(&pointer, bytes, MEM_ATTACH_GLOBAL) : api.memAlloc(&pointer, bytes),
		      "allocation of " + std::to_string(bytes) + " bytes of " + (managed ? "managed" : "device") + " memory");
		return reinterpret_cast<void*>(static_cast<uintptr_t>(pointer));
	}
	void release(void* pointer, bool) noexcept override {
		// waits for the kernels that run, as the driver documents; an error has no one to go to
		api.ctxPushCurrent(context);
		api.memFree(address(pointer));
		Context popped = nullptr;
		api.ctxPopCurrent(&popped);
	}
	// both copies go through the stream of the thread, behind the launches it enqueued
	void copyToDevice(void* target, const void* source, size_t bytes) override {
		ContextScope scope(*this);
		auto& thread = threadState();
		check(api.memcpyHtoDAsync(address(target), source, bytes, thread.stream), "copy to the device");
		wait(thread, "copy to the device");
	}
	void copyToHost(void* target, const void* source, size_t bytes) override {
		ContextScope scope(*this);
		auto& thread = threadState();
		check(api.memcpyDtoHAsync(target, address(source), bytes, thread.stream), "copy from the device");
		wait(thread, "copy from the device");
	}

	const DriverApi& api;
	Context context = nullptr;

private:
	static DevicePointer address(const void* pointer) {
		return static_cast<DevicePointer>(reinterpret_cast<uintptr_t>(pointer));
	}
	int attribute(int which) const {
		int value = 0;
		check(api.deviceGetAttribute(&value, which, id_), "cuDeviceGetAttribute");
		return value;
	}
	/// Device, managed and mapped host memory is known to the driver. With unified addressing the device uses the same
	/// address; page-locked memory that was mapped elsewhere is not accessible through the pointer the host has.
	bool accessible(const void* pointer) const {
		if (accessesHostMemory_) {
			return true;
		}
		DevicePointer mapped = 0;
		return api.pointerGetAttribute(&mapped, POINTER_DEVICE_POINTER, address(pointer)) == SUCCESS &&
		       mapped == address(pointer);
	}
	/// Waits for the launches and copies of the thread.
	void wait(ThreadState& thread, const std::string& what) const {
		const auto result = api.streamSynchronize(thread.stream);
		readTimings(thread);
		check(result, what);
	}
	/// Records the times of the launches that have finished. One that failed has none.
	void readTimings(ThreadState& thread) const {
		while (!thread.timings.empty()) {
			const auto& timing = thread.timings.front();
			float milliseconds = 0;
			const auto result = api.eventElapsedTime(&milliseconds, timing.start, timing.end);
			if (result == ERROR_NOT_READY) {
				return;
			}
			if (result == SUCCESS) {
				recordKernelTime(static_cast<double>(milliseconds) / 1e3);
			}
			thread.timings.pop_front();
		}
	}
	ThreadState& threadState() const {
		thread_local ThreadState state;
		if (state.stream == nullptr) {
			state.device = this;
			check(api.streamCreate(&state.stream, 0), "cuStreamCreate");
		}
		return state;
	}
	/// Device memory for the `index`-th host array of a launch, kept for the next one.
	DevicePointer staging(ThreadState& thread, size_t index, size_t bytes) const {
		if (thread.staging.size() <= index) {
			thread.staging.resize(index + 1);
		}
		auto& s = thread.staging[index];
		if (s.bytes < bytes) {
			if (s.pointer != 0) {
				api.memFree(s.pointer);
				s = {};
			}
			check(api.memAlloc(&s.pointer, bytes),
			      "allocation of " + std::to_string(bytes) + " bytes for a host array");
			s.bytes = bytes;
		}
		return s.pointer;
	}

	DeviceId id_;
	DeviceInfo info_;
	int capability_ = 0;
	int driverVersion_ = 0;
	bool accessesHostMemory_ = false;
};

ContextScope::ContextScope(const CudaDevice& device) : api_(device.api) {
	device.check(api_.ctxPushCurrent(device.context), "cuCtxPushCurrent");
}
ContextScope::~ContextScope() {
	Context popped = nullptr;
	api_.ctxPopCurrent(&popped);
}

CudaModule::~CudaModule() {
	if (module != nullptr) {
		device_.api.ctxPushCurrent(device_.context);
		device_.api.ctxSynchronize(); // an asynchronous launch may still run its code
		device_.api.moduleUnload(module);
		Context popped = nullptr;
		device_.api.ctxPopCurrent(&popped);
	}
}

ThreadState::~ThreadState() {
	if (stream != nullptr) {
		// at the end of the process the driver may be gone already; it then returns an error, which is fine
		device->api.ctxPushCurrent(device->context);
		timings.clear();
		for (const auto& s : staging) {
			if (s.pointer != 0) {
				device->api.memFree(s.pointer);
			}
		}
		device->api.streamDestroy(stream);
		Context popped = nullptr;
		device->api.ctxPopCurrent(&popped);
	}
}

} // namespace

std::unique_ptr<Device> makeCudaDevice(std::string& why) {
	const auto* api = driver(why);
	if (api == nullptr) {
		return nullptr;
	}
	int count = 0;
	DeviceId id = 0;
	if (api->init(0) != SUCCESS || api->deviceGetCount(&count) != SUCCESS || count == 0 ||
	    api->deviceGet(&id, 0) != SUCCESS) {
		why = "the NVIDIA driver finds no device";
		return nullptr;
	}
	try {
		return std::make_unique<CudaDevice>(*api, id);
	} catch (const GPUException& e) {
		why = e.what();
		return nullptr;
	}
}

} // namespace nautilus::gpu::runtime
