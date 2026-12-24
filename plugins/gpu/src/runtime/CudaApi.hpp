#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

// The part of the CUDA driver API and of NVRTC that the plugin uses, declared here and loaded with dlopen: a build of
// Nautilus needs no CUDA toolkit, and a binary with the CUDA backend starts on a machine without a driver.
namespace nautilus::gpu::cuda {

using Result = int; // CUresult, nvrtcResult
using DeviceId = int;
using Context = struct ContextOpaque*;
using DriverModule = struct ModuleOpaque*;
using Function = struct FunctionOpaque*;
using Stream = struct StreamOpaque*;
using Event = struct EventOpaque*;
using DevicePointer = unsigned long long;
using Program = struct ProgramOpaque*;

constexpr Result SUCCESS = 0;
constexpr Result ERROR_NOT_READY = 600;

// CUdevice_attribute
constexpr int DEVICE_MAX_THREADS_PER_BLOCK = 1;
constexpr int DEVICE_MAX_SHARED_MEMORY_PER_BLOCK = 8;
constexpr int DEVICE_COMPUTE_CAPABILITY_MAJOR = 75;
constexpr int DEVICE_COMPUTE_CAPABILITY_MINOR = 76;
constexpr int DEVICE_PAGEABLE_MEMORY_ACCESS = 88;
// CUfunction_attribute, CUpointer_attribute, CUjit_option, CUmemAttach_flags
constexpr int FUNCTION_MAX_THREADS_PER_BLOCK = 0;
constexpr int FUNCTION_LOCAL_SIZE_BYTES = 3;
constexpr int FUNCTION_NUM_REGS = 4;
constexpr int POINTER_DEVICE_POINTER = 3;
constexpr int JIT_ERROR_LOG_BUFFER = 5;
constexpr int JIT_ERROR_LOG_BUFFER_SIZE_BYTES = 6;
constexpr unsigned MEM_ATTACH_GLOBAL = 1;

// name of the member, name of the symbol (the `_v2` ones are what cuda.h maps the plain names to), parameters
#define NAUTILUS_CUDA_FUNCTIONS(X)                                                                                     \
	X(init, "cuInit", (unsigned) )                                                                                     \
	X(deviceGetCount, "cuDeviceGetCount", (int*) )                                                                     \
	X(deviceGet, "cuDeviceGet", (DeviceId*, int) )                                                                     \
	X(deviceGetName, "cuDeviceGetName", (char*, int, DeviceId))                                                        \
	X(deviceGetAttribute, "cuDeviceGetAttribute", (int*, int, DeviceId))                                               \
	X(deviceTotalMem, "cuDeviceTotalMem_v2", (size_t*, DeviceId))                                                      \
	X(driverGetVersion, "cuDriverGetVersion", (int*) )                                                                 \
	X(primaryCtxRetain, "cuDevicePrimaryCtxRetain", (Context*, DeviceId))                                              \
	X(ctxPushCurrent, "cuCtxPushCurrent_v2", (Context))                                                                \
	X(ctxSynchronize, "cuCtxSynchronize", ())                                                                          \
	X(ctxPopCurrent, "cuCtxPopCurrent_v2", (Context*) )                                                                \
	X(moduleLoadDataEx, "cuModuleLoadDataEx", (DriverModule*, const void*, unsigned, int*, void**) )                   \
	X(moduleUnload, "cuModuleUnload", (DriverModule))                                                                  \
	X(moduleGetFunction, "cuModuleGetFunction", (Function*, DriverModule, const char*) )                               \
	X(funcGetAttribute, "cuFuncGetAttribute", (int*, int, Function))                                                   \
	X(launchKernel, "cuLaunchKernel",                                                                                  \
	  (Function, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, unsigned, Stream, void**, void**) )       \
	X(streamCreate, "cuStreamCreate", (Stream*, unsigned) )                                                            \
	X(streamDestroy, "cuStreamDestroy_v2", (Stream))                                                                   \
	X(streamSynchronize, "cuStreamSynchronize", (Stream))                                                              \
	X(eventCreate, "cuEventCreate", (Event*, unsigned) )                                                               \
	X(eventDestroy, "cuEventDestroy_v2", (Event))                                                                      \
	X(eventRecord, "cuEventRecord", (Event, Stream))                                                                   \
	X(eventElapsedTime, "cuEventElapsedTime", (float*, Event, Event))                                                  \
	X(memAlloc, "cuMemAlloc_v2", (DevicePointer*, size_t) )                                                            \
	X(memAllocManaged, "cuMemAllocManaged", (DevicePointer*, size_t, unsigned) )                                       \
	X(memFree, "cuMemFree_v2", (DevicePointer))                                                                        \
	X(memcpyHtoDAsync, "cuMemcpyHtoDAsync_v2", (DevicePointer, const void*, size_t, Stream))                           \
	X(memcpyDtoHAsync, "cuMemcpyDtoHAsync_v2", (void*, DevicePointer, size_t, Stream))                                 \
	X(pointerGetAttribute, "cuPointerGetAttribute", (void*, int, DevicePointer))                                       \
	X(getErrorName, "cuGetErrorName", (Result, const char**) )                                                         \
	X(getErrorString, "cuGetErrorString", (Result, const char**) )

struct DriverApi {
#define NAUTILUS_CUDA_MEMBER(member, symbol, parameters) Result(*member) parameters = nullptr;
	NAUTILUS_CUDA_FUNCTIONS(NAUTILUS_CUDA_MEMBER)
#undef NAUTILUS_CUDA_MEMBER
};

#define NAUTILUS_NVRTC_FUNCTIONS(X)                                                                                    \
	X(Result, version, "nvrtcVersion", (int*, int*) )                                                                  \
	X(Result, getNumSupportedArchs, "nvrtcGetNumSupportedArchs", (int*) )                                              \
	X(Result, getSupportedArchs, "nvrtcGetSupportedArchs", (int*) )                                                    \
	X(Result, createProgram, "nvrtcCreateProgram",                                                                     \
	  (Program*, const char*, const char*, int, const char* const*, const char* const*) )                              \
	X(Result, destroyProgram, "nvrtcDestroyProgram", (Program*) )                                                      \
	X(Result, compileProgram, "nvrtcCompileProgram", (Program, int, const char* const*) )                              \
	X(Result, getProgramLogSize, "nvrtcGetProgramLogSize", (Program, size_t*) )                                        \
	X(Result, getProgramLog, "nvrtcGetProgramLog", (Program, char*) )                                                  \
	X(Result, getPtxSize, "nvrtcGetPTXSize", (Program, size_t*) )                                                      \
	X(Result, getPtx, "nvrtcGetPTX", (Program, char*) )                                                                \
	X(const char*, getErrorString, "nvrtcGetErrorString", (Result))

struct CompilerApi {
#define NAUTILUS_NVRTC_MEMBER(result, member, symbol, parameters) result(*member) parameters = nullptr;
	NAUTILUS_NVRTC_FUNCTIONS(NAUTILUS_NVRTC_MEMBER)
#undef NAUTILUS_NVRTC_MEMBER
};

/// The driver, or null with the reason in `why`. Loaded once.
const DriverApi* driver(std::string& why);
/// NVRTC, or null with the reason in `why`. Loaded once; needs no driver.
const CompilerApi* compiler(std::string& why);

/// Compiles CUDA C++ to PTX for compute capability `capability` (75 is 7.5), or for the highest one below it that this
/// NVRTC knows. Throws GPUCompileError with the source and the log.
std::string compileToPtx(const CompilerApi& nvrtc, const std::string& source, int capability, bool fastMath);

} // namespace nautilus::gpu::cuda
