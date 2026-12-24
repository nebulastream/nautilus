#pragma once

#include "nautilus/options.hpp"
#include <cstdint>
#include <stdexcept>
#include <string>
#include <string_view>

/// Devices and errors of the GPU plugin, for host code.
namespace nautilus::gpu {

/// What runs a kernel (option `gpu.device`).
enum class DeviceKind : uint8_t {
	Cuda,     ///< an NVIDIA GPU, through the CUDA driver and NVRTC (experimental)
	Metal,    ///< an Apple GPU
	Cpu,      ///< the host
	Emulator, ///< the host with full grid semantics, for tests
};
std::string_view deviceName(DeviceKind kind);

/// A failed launch, allocation or copy; `what()` names the kernel and the cause.
class GPUException : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

/// Device code that a kernel may not contain (`NAUT-G…`), or that the device's compiler rejected. Raised when the
/// function that launches the kernel is compiled.
class GPUCompileError : public GPUException {
public:
	explicit GPUCompileError(const std::string& message, std::string source = {}, std::string log = {});
	/// The device source and the log of the device compiler; empty for an error found before the source was generated.
	[[nodiscard]] const std::string& source() const noexcept {
		return source_;
	}
	[[nodiscard]] const std::string& log() const noexcept {
		return log_;
	}

private:
	std::string source_;
	std::string log_;
};

struct DeviceInfo {
	DeviceKind kind = DeviceKind::Cpu;
	std::string name;
	uint64_t totalMemory = 0; ///< bytes, 0 if unknown
	uint32_t maxThreadsPerBlock = 0;
	uint32_t maxSharedBytes = 0; ///< shared memory of a block
};

/// Whether kernels can run on the device in this process. The first call for `Cuda` loads the driver.
bool isAvailable(DeviceKind kind);
/// Throws GPUException if the device is not available.
DeviceInfo deviceInfo(DeviceKind kind);

/// The device that `gpu.device` selects in `options` (with `NAUTILUS_OPTIONS` layered over them, as an engine does).
/// `auto`, the default, is CUDA if there is a CUDA device, else Metal if there is a Metal device, else a
/// GPUException: a program never runs on the CPU without having asked for it.
DeviceKind deviceOf(const engine::Options& options);
/// `deviceOf` without options of its own.
DeviceKind defaultDevice();

/// What the plugin did in this process so far.
struct Statistics {
	uint64_t launches = 0;
	double launchMs = 0; ///< time the launching threads spent in launches
	/// With `gpu.kernelTiming=true`: the time the device spent in kernels, and in how many launches. An asynchronous
	/// launch counts once the thread has waited for it.
	double kernelMs = 0;
	uint64_t timedLaunches = 0;
	uint64_t deviceCompiles = 0;    ///< device modules compiled
	uint64_t deviceCompileHits = 0; ///< device modules found compiled (another tier, an equal module)
};
Statistics statistics();

/// Waits for every launch the calling thread enqueued with `launchAsync` (declared in gpu.hpp as well).
void synchronize();

} // namespace nautilus::gpu
