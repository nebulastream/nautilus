#pragma once

#include "nautilus/function.hpp"
#include "nautilus/gpu/intrinsic_targets.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <tuple>
#include <type_traits>
#include <utility>

/// The GPU API of traced code: kernels, launches and the operations of device code. docs/gpu.md is the guide;
/// `nautilus/gpu/memory.hpp` has the buffers, `nautilus/gpu/runtime.hpp` the devices and the errors.
namespace nautilus::gpu {

// ============================================================================
// Kernel function type
// ============================================================================

/// A NautilusFunction that runs on the device, once per thread of a launch. `launch` accepts only this type, which
/// keeps the intent visible where the kernel is defined.
template <class F>
class NautilusKernelFunction : public NautilusFunction<F> {
public:
	NautilusKernelFunction(std::string name, F f) : NautilusFunction<F>(std::move(name), std::move(f)) {
		this->definition_.setAttribute("kernel", "true");
	}

	NautilusKernelFunction(const NautilusKernelFunction&) = delete;
	NautilusKernelFunction& operator=(const NautilusKernelFunction&) = delete;
	NautilusKernelFunction(NautilusKernelFunction&&) = delete;
	NautilusKernelFunction& operator=(NautilusKernelFunction&&) = delete;
};

template <class F>
NautilusKernelFunction(std::string, F) -> NautilusKernelFunction<std::decay_t<F>>;

// ============================================================================
// Thread indexing
// ============================================================================
//
// Inside a launch these describe the running thread, on every device. Outside a launch (a direct call of a function
// that uses them) the indices are 0 and the dimensions 1.

/// The index of the thread in its block.
val<uint32_t> threadIdx_x();
val<uint32_t> threadIdx_y();
val<uint32_t> threadIdx_z();

/// The index of the block in the grid.
val<uint32_t> blockIdx_x();
val<uint32_t> blockIdx_y();
val<uint32_t> blockIdx_z();

/// The number of threads of a block.
val<uint32_t> blockDim_x();
val<uint32_t> blockDim_y();
val<uint32_t> blockDim_z();

/// The number of blocks of the grid.
val<uint32_t> gridDim_x();
val<uint32_t> gridDim_y();
val<uint32_t> gridDim_z();

/// The index of the thread in the whole grid along x: `blockIdx_x() * blockDim_x() + threadIdx_x()`.
val<uint32_t> globalIdx_x();

// ============================================================================
// Block-level synchronization and shared memory
// ============================================================================

/// A barrier: every thread of the block waits here until all of them arrived, and sees the writes to shared and device
/// memory the others made before it. Every thread of a block must reach the same barriers.
void syncThreads();

namespace details {
val<uint8_t*> sharedAlloca(uint32_t bytes, uint32_t align);
} // namespace details

/// `Count` elements of memory that the threads of a block share (CUDA `__shared__`, Metal `threadgroup`): much faster
/// than device memory, uninitialized, and gone when the block ends. Each call in the kernel is an array of its own;
/// every thread of a block gets the same address from the same call.
template <typename T, uint32_t Count>
    requires std::is_arithmetic_v<T>
val<T*> sharedArray() {
	static_assert(Count > 0, "a shared array has at least one element");
	static_assert(static_cast<uint64_t>(Count) * sizeof(T) <= UINT32_MAX, "a shared array is smaller than 4 GiB");
	return static_cast<val<T*>>(details::sharedAlloca(Count * static_cast<uint32_t>(sizeof(T)), alignof(T)));
}

// ============================================================================
// Atomic operations
// ============================================================================
//
// Relaxed read-modify-write operations on device or shared memory; each returns the value from before the operation.
// Defined for uint32_t, int32_t, uint64_t and int64_t; `atomicAdd` also for float. Metal has no 64-bit atomics.

template <typename T>
concept AtomicInteger =
    std::same_as<T, uint32_t> || std::same_as<T, int32_t> || std::same_as<T, uint64_t> || std::same_as<T, int64_t>;
template <typename T>
concept AtomicAddable = AtomicInteger<T> || std::same_as<T, float>;

template <AtomicAddable T>
val<T> atomicAdd(val<T*> address, val<std::type_identity_t<T>> value);
template <AtomicInteger T>
val<T> atomicSub(val<T*> address, val<std::type_identity_t<T>> value);
template <AtomicInteger T>
val<T> atomicMin(val<T*> address, val<std::type_identity_t<T>> value);
template <AtomicInteger T>
val<T> atomicMax(val<T*> address, val<std::type_identity_t<T>> value);
template <AtomicInteger T>
val<T> atomicAnd(val<T*> address, val<std::type_identity_t<T>> value);
template <AtomicInteger T>
val<T> atomicOr(val<T*> address, val<std::type_identity_t<T>> value);
template <AtomicInteger T>
val<T> atomicXor(val<T*> address, val<std::type_identity_t<T>> value);
template <AtomicInteger T>
val<T> atomicExchange(val<T*> address, val<std::type_identity_t<T>> value);
/// Stores `desired` if the memory holds `expected`; the exchange happened exactly when the result equals `expected`.
template <AtomicInteger T>
val<T> atomicCompareExchange(val<T*> address, val<std::type_identity_t<T>> expected,
                             val<std::type_identity_t<T>> desired);

// ============================================================================
// Warp operations
// ============================================================================
//
// A warp (a SIMD-group on Metal) is a group of 32 threads of a block that run in lockstep. Every thread of the warp
// must reach the same warp operation.

template <typename T>
concept WarpValue = AtomicAddable<T>;

/// The position of the thread in its warp, and the number of threads of a full warp.
val<uint32_t> laneIdx();
val<uint32_t> warpSize();

/// The `value` that lane `lane` of the warp passed.
template <WarpValue T>
val<T> warpShuffle(val<T> value, val<uint32_t> lane);
/// The `value` that lane `laneIdx() ^ mask` passed.
template <WarpValue T>
val<T> warpShuffleXor(val<T> value, val<uint32_t> mask);
/// Whether the condition holds on any lane, on every lane; and a word with one bit per lane.
val<bool> warpAny(val<bool> condition);
val<bool> warpAll(val<bool> condition);
val<uint32_t> warpBallot(val<bool> condition);

// ============================================================================
// Kernel launch
// ============================================================================

/// Grid dimensions for kernel launch (number of thread blocks).
struct GridDim {
	val<uint32_t> x;
	val<uint32_t> y;
	val<uint32_t> z;

	/// 1D grid.
	GridDim(val<uint32_t> x) : x(x), y((uint32_t) 1), z((uint32_t) 1) {
	}

	/// 3D grid.
	GridDim(val<uint32_t> x, val<uint32_t> y, val<uint32_t> z) : x(x), y(y), z(z) {
	}
};

/// Block dimensions for kernel launch (threads per block).
struct BlockDim {
	val<uint32_t> x;
	val<uint32_t> y;
	val<uint32_t> z;

	/// 1D block.
	BlockDim(val<uint32_t> x) : x(x), y((uint32_t) 1), z((uint32_t) 1) {
	}

	/// 3D block.
	BlockDim(val<uint32_t> x, val<uint32_t> y, val<uint32_t> z) : x(x), y(y), z(z) {
	}
};

/// Which way a launch copies a host array.
enum class Copy : uint32_t {
	In = NAUTILUS_GPU_COPY_IN,   ///< to the device, before the kernel runs
	Out = NAUTILUS_GPU_COPY_OUT, ///< back to the host, after it
	InOut = In | Out             ///< both
};

/// An ordinary host array as an argument of one launch, which copies it. For data a program launches on repeatedly, a
/// `DeviceBuffer` (nautilus/gpu/memory.hpp) avoids the copies.
template <typename T>
struct HostBuffer {
	val<T*> pointer;
	val<uint64_t> bytes;
	Copy copy = Copy::InOut;
};

/// `count` elements that the kernel only reads.
template <typename T>
HostBuffer<T> copyIn(val<T*> pointer, val<uint64_t> count) {
	return {pointer, count * uint64_t(sizeof(T)), Copy::In};
}
/// `count` elements that the kernel writes, every one of them: they are not copied to the device, so what the kernel
/// does not write is undefined afterwards.
template <typename T>
    requires(!std::is_const_v<T>)
HostBuffer<T> copyOut(val<T*> pointer, val<uint64_t> count) {
	return {pointer, count * uint64_t(sizeof(T)), Copy::Out};
}
/// `count` elements that the kernel reads and writes, or writes in part.
template <typename T>
    requires(!std::is_const_v<T>)
HostBuffer<T> copyInOut(val<T*> pointer, val<uint64_t> count) {
	return {pointer, count * uint64_t(sizeof(T)), Copy::InOut};
}
/// `copyInOut` with a size in bytes.
template <typename T>
HostBuffer<T> hostBuffer(val<T*> pointer, val<uint64_t> bytes) {
	return {pointer, bytes, Copy::InOut};
}

/// No-ops since 0.4: a launch takes its dimensions as arguments. Kept so that code written for 0.3 compiles.
void setGrid(val<uint32_t> x, val<uint32_t> y, val<uint32_t> z);
void setBlock(val<uint32_t> x, val<uint32_t> y, val<uint32_t> z);

/// Waits for every launch the calling thread enqueued with `launchAsync` and raises the error of one that failed.
/// Works in traced code and in host code.
void synchronize();

namespace details {

template <typename F>
struct KernelSignature;
template <typename... Args>
struct KernelSignature<void (*)(Args...)> {
	using Values = std::tuple<val<Args>...>;
};

template <typename Param, typename Arg>
Param kernelArgument(Arg&& arg) {
	return Param(std::forward<Arg>(arg));
}
/// Declares the size of a host pointer to the launch that follows and passes the pointer.
template <typename Param, typename T>
Param kernelArgument(HostBuffer<T> buffer) {
	invoke<void, void*, uint64_t, uint32_t>(nautilus_gpu_host_buffer, static_cast<val<void*>>(buffer.pointer),
	                                        buffer.bytes, val<uint32_t>(static_cast<uint32_t>(buffer.copy)));
	return Param(buffer.pointer);
}

/// Runs `body` once per thread of the grid on the calling thread (interpreted mode).
void launchInterpreted(const char* kernel, const uint32_t (&dims)[6], const std::function<void()>& body);

template <typename Values, typename... Args, size_t... I>
Values kernelArguments(std::index_sequence<I...>, Args&&... args) {
	// braces: the arguments are converted, and host buffers declared, from left to right
	return Values {kernelArgument<std::tuple_element_t<I, Values>>(std::forward<Args>(args))...};
}

template <bool Async, typename F, typename... Args>
void launch(NautilusKernelFunction<F>& kernel, const GridDim& grid, const BlockDim& block, Args&&... args) {
	using Values = typename KernelSignature<nautilus_raw_func_ptr_t<F>>::Values;
	constexpr size_t count = std::tuple_size_v<Values>;
	static_assert(sizeof...(Args) == count, "a launch passes one argument per kernel parameter");
	Values values = kernelArguments<Values>(std::index_sequence_for<Args...> {}, std::forward<Args>(args)...);
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		// one 8-byte slot per argument, a narrow value in the low bytes of its slot
		auto argv = val<uint8_t*>(tracing::traceAlloca(8 * (count == 0 ? 1 : count), 8));
		[&]<size_t... I>(std::index_sequence<I...>) {
			(
			    [&] {
				    using Raw = typename std::tuple_element_t<I, Values>::raw_type;
				    *static_cast<val<Raw*>>(argv + val<uint64_t>(8 * I)) = std::get<I>(values);
			    }(),
			    ...);
		}(std::make_index_sequence<count> {});
		invoke<void, void*, void*, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, void*, uint32_t>(
		    Async ? nautilus_gpu_launch_async : nautilus_gpu_launch, static_cast<val<void*>>(kernel.getFuncPtr()),
		    val<void*>(nullptr), grid.x, grid.y, grid.z, block.x, block.y, block.z, static_cast<val<void*>>(argv),
		    val<uint32_t>(static_cast<uint32_t>(count)));
		return;
	}
#endif
	auto raw = [](const val<uint32_t>& v) {
		return nautilus::details::RawValueResolver<uint32_t>::getRawValue(v);
	};
	const uint32_t dims[6] = {raw(grid.x), raw(grid.y), raw(grid.z), raw(block.x), raw(block.y), raw(block.z)};
	launchInterpreted(kernel.name().c_str(), dims, [&] { std::apply(kernel, values); });
}

} // namespace details

/// Runs a kernel once per thread of the grid and returns when it has finished. The grid and block dimensions are traced
/// values, so they can depend on the data (`GridDim {(n + 255) / 256}`). An argument is converted to the type of the
/// kernel's parameter. Which device runs the kernel is the option `gpu.device`; the function that launches is compiled
/// by the engine's normal backend.
///
/// A pointer argument must point into memory the device can access (`DeviceBuffer`, `ManagedBuffer`), or be wrapped
/// in `copyIn`, `copyOut` or `copyInOut(pointer, count)`. Errors are raised from this call as `GPUException`.
///
/// @code
/// static auto myKernel = gpu::NautilusKernelFunction {"vecAdd",
///     [](val<float*> a, val<float*> b, val<float*> c, val<uint32_t> n) {
///         auto i = gpu::globalIdx_x();
///         if (i < n) {
///             c[i] = a[i] + b[i];
///         }
///     }};
///
/// void host(val<float*> a, val<float*> b, val<float*> c, val<uint32_t> n) {
///     gpu::launch(myKernel, gpu::GridDim {(n + 255) / 256}, gpu::BlockDim {256}, a, b, c, n);
/// }
/// @endcode
template <typename F, typename... Args>
void launch(NautilusKernelFunction<F>& kernel, GridDim grid, BlockDim block, Args&&... args) {
	details::launch<false>(kernel, grid, block, std::forward<Args>(args)...);
}

/// As `launch`, but returns as soon as the kernel is enqueued. Launches of one thread run in order; `synchronize()`
/// waits for them. An error of the kernel is raised by the next launch or `synchronize()` of the thread. The `cpu` and
/// `emulator` devices run the kernel before they return, and so does a launch with a host array.
template <typename F, typename... Args>
void launchAsync(NautilusKernelFunction<F>& kernel, GridDim grid, BlockDim block, Args&&... args) {
	details::launch<true>(kernel, grid, block, std::forward<Args>(args)...);
}

} // namespace nautilus::gpu
