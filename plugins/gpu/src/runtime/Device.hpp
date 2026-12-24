#pragma once

#include "nautilus/gpu/runtime.hpp"
#include <algorithm>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// The runtime of the GPU plugin: one `Device` per device kind, which owns the context, the queues and the memory, and
// the kernels of the compiled modules. Host code reaches it through the C entry points of intrinsic_targets.hpp.
namespace nautilus::gpu::runtime {

struct Dim3 {
	uint32_t x = 1, y = 1, z = 1;
	[[nodiscard]] uint64_t count() const {
		return static_cast<uint64_t>(x) * y * z;
	}
};

class Device;

/// A kernel of a compiled module. The code of a launch holds its address, so the launch finds the device and the loaded
/// function without a lookup; the executable owns it (through its device module).
struct Kernel {
	/// First in the object: a launch that was not partitioned passes the address of a function instead of a kernel.
	static constexpr uint64_t MAGIC = 0x4c4e524b5550474eull; // "NGPUKRNL"
	uint64_t magic = MAGIC;
	Device* device = nullptr;
	DeviceKind kind = DeviceKind::Cpu;
	std::string name;
	/// One entry per parameter: whether it is a pointer, and its size.
	struct Param {
		bool pointer = false;
		uint8_t size = 8;
	};
	std::vector<Param> params;
	/// Shared memory of a block.
	uint32_t sharedBytes = 0;
	/// Whether its threads must interleave (barriers, shared memory or warp operations): the emulator runs a kernel
	/// without them thread by thread.
	bool interleaves = false;
	/// The deprecated option `gpu.metal.bufferSize`: how many bytes to copy for a host pointer of undeclared size.
	uint64_t undeclaredHostBytes = 0;
	/// The function (CUDA) or pipeline state (Metal), owned by the device module.
	void* native = nullptr;
	uint32_t maxThreadsPerBlock = 0;
	/// `gpu.kernelTiming`: launches record the time the device spent in the kernel (`gpu::Statistics::kernelMs`).
	bool timed = false;
	/// What the device says about the compiled code, by name (`registers`), for the statistics and `explain()`.
	std::vector<std::pair<std::string, int64_t>> resources;
};

/// What a device compiles.
struct DeviceSource {
	std::string source;
	struct Entry {
		std::string symbol; ///< the name in the source
		Kernel kernel;      ///< without `device` and `native`
	};
	std::vector<Entry> kernels;
	bool fastMath = false;
};

/// The loaded code of a module and its kernels; released with the last executable that launches them.
class DeviceModule {
public:
	virtual ~DeviceModule() = default;
	std::vector<std::unique_ptr<Kernel>> kernels; ///< in the order of `DeviceSource::kernels`
};

struct Launch {
	Kernel* kernel = nullptr;
	/// Runs one thread of the kernel, for the devices on the host.
	void (*hostEntry)(void* argv) = nullptr;
	Dim3 grid, block;
	uint64_t* argv = nullptr;
	bool async = false;
};

class Device {
public:
	virtual ~Device() = default;
	[[nodiscard]] virtual DeviceInfo info() const = 0;
	/// Distinguishes the compiled code of two drivers or toolkits in the cache of device modules.
	[[nodiscard]] virtual std::string toolchain() const = 0;

	virtual std::shared_ptr<DeviceModule> load(const DeviceSource& source) = 0;
	/// Runs a launch whose dimensions are not zero and whose block fits `info()`.
	virtual void launch(const Launch& launch) = 0;
	virtual void synchronize() = 0;

	virtual void* allocate(size_t bytes, bool managed) = 0;
	virtual void release(void* pointer, bool managed) noexcept = 0;
	virtual void copyToDevice(void* target, const void* source, size_t bytes) = 0;
	virtual void copyToHost(void* target, const void* source, size_t bytes) = 0;
};

/// The device of a kind, made on first use and kept until the process ends; null if this process has none.
Device* findDevice(DeviceKind kind);
/// As `findDevice`, but throws a GPUException that says why there is none.
Device& requireDevice(DeviceKind kind);

/// Puts `device` in the place of the device of a kind, for tests. Nothing may use the old one.
void replaceDevice(DeviceKind kind, std::unique_ptr<Device> device);

/// The device that the options of an engine, which include NAUTILUS_OPTIONS already, select (`gpu::deviceOf`).
DeviceKind deviceOfEngine(const engine::Options& options);

// one factory per backend; null (with the reason in `why`) if the backend finds no device
std::unique_ptr<Device> makeHostDevice(DeviceKind kind);
std::unique_ptr<Device> makeCudaDevice(std::string& why);
std::unique_ptr<Device> makeMetalDevice(std::string& why);

/// Waits for the asynchronous launches of the calling thread on every device; raises the first error.
void synchronizeDevices();

/// Host memory that a launch copies to the device, back, or both.
struct HostArray {
	uintptr_t begin = 0, end = 0;
	bool copyIn = true, copyOut = true;
	[[nodiscard]] uint64_t bytes() const {
		return end - begin;
	}
	/// One array for two that overlap.
	[[nodiscard]] HostArray unite(const HostArray& other) const {
		const bool same = begin == other.begin && end == other.end;
		const bool out = copyOut || other.copyOut;
		// what is copied back must have been copied there, or been declared as written by the kernel
		return {std::min(begin, other.begin), std::max(end, other.end), copyIn || other.copyIn || (out && !same), out};
	}
};

/// What the calling thread declared about a host pointer (`copyIn` and the like) since its last launch; no bytes if
/// nothing.
HostArray declaredHostArray(const void* pointer);
/// Ends the declarations of the calling thread: they are for one launch, whether it succeeds or not.
struct ClearDeclarations {
	~ClearDeclarations();
};

/// "kernel 'name', argument 3".
std::string describeArgument(const Kernel& kernel, size_t index);

/// The message for a pointer argument the device cannot access.
[[noreturn]] void rejectPointer(const Kernel& kernel, size_t index);

} // namespace nautilus::gpu::runtime
