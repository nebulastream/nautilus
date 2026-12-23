#include "nautilus/gpu/gpu.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include "nautilus/function.hpp"
#include "nautilus/gpu/config.hpp"
#include "nautilus/gpu/parallel.hpp"
#include "nautilus/gpu/runtime.hpp"
#include "partition/GpuPartition.hpp"
#include "runtime/Emulator.hpp"
#include <cstring>
#include <map>
#include <mutex>

// ---- the device operations on the host -----------------------------------------------------------------------------
// Each one is the native fallback of an intrinsic: the partition pass recognizes a device operation by the address of
// its fallback, and the emitters map it by its name.

extern "C" {

using nautilus::gpu::runtime::position;

uint32_t nautilus_gpu_thread_idx_x() noexcept {
	return position().thread.x;
}
uint32_t nautilus_gpu_thread_idx_y() noexcept {
	return position().thread.y;
}
uint32_t nautilus_gpu_thread_idx_z() noexcept {
	return position().thread.z;
}

uint32_t nautilus_gpu_block_idx_x() noexcept {
	return position().block.x;
}
uint32_t nautilus_gpu_block_idx_y() noexcept {
	return position().block.y;
}
uint32_t nautilus_gpu_block_idx_z() noexcept {
	return position().block.z;
}

uint32_t nautilus_gpu_block_dim_x() noexcept {
	return position().blockDim.x;
}
uint32_t nautilus_gpu_block_dim_y() noexcept {
	return position().blockDim.y;
}
uint32_t nautilus_gpu_block_dim_z() noexcept {
	return position().blockDim.z;
}

uint32_t nautilus_gpu_grid_dim_x() noexcept {
	return position().gridDim.x;
}
uint32_t nautilus_gpu_grid_dim_y() noexcept {
	return position().gridDim.y;
}
uint32_t nautilus_gpu_grid_dim_z() noexcept {
	return position().gridDim.z;
}

uint32_t nautilus_gpu_lane_idx() noexcept {
	return position().lane;
}
uint32_t nautilus_gpu_warp_size() noexcept {
	return position().warpSize;
}

void nautilus_gpu_sync_threads() noexcept {
	nautilus::gpu::runtime::barrier();
}

void* nautilus_gpu_shared_alloca(uint32_t bytes, uint32_t align, uint32_t offset) noexcept {
	return nautilus::gpu::runtime::sharedMemory(bytes, align, offset);
}

void nautilus_gpu_set_grid(uint32_t, uint32_t, uint32_t) noexcept {
}
void nautilus_gpu_set_block(uint32_t, uint32_t, uint32_t) noexcept {
}

} // extern "C"

namespace nautilus::gpu {
namespace {

// the __atomic builtins instead of std::atomic_ref, which the libc++ of older Xcode versions lacks

template <typename T, typename F>
T atomicUpdate(T* address, F&& next) noexcept {
	T old;
	__atomic_load(address, &old, __ATOMIC_RELAXED);
	T desired = next(old);
	while (!__atomic_compare_exchange(address, &old, &desired, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) {
		desired = next(old);
	}
	return old;
}
template <typename T>
T hostAtomicAdd(T* address, T value) noexcept {
	if constexpr (std::is_integral_v<T>) {
		return __atomic_fetch_add(address, value, __ATOMIC_RELAXED);
	} else {
		return atomicUpdate(address, [value](T old) { return old + value; });
	}
}
template <typename T>
T hostAtomicSub(T* address, T value) noexcept {
	return __atomic_fetch_sub(address, value, __ATOMIC_RELAXED);
}
template <typename T>
T hostAtomicMin(T* address, T value) noexcept {
	return atomicUpdate(address, [value](T old) { return old < value ? old : value; });
}
template <typename T>
T hostAtomicMax(T* address, T value) noexcept {
	return atomicUpdate(address, [value](T old) { return old > value ? old : value; });
}
template <typename T>
T hostAtomicAnd(T* address, T value) noexcept {
	return __atomic_fetch_and(address, value, __ATOMIC_RELAXED);
}
template <typename T>
T hostAtomicOr(T* address, T value) noexcept {
	return __atomic_fetch_or(address, value, __ATOMIC_RELAXED);
}
template <typename T>
T hostAtomicXor(T* address, T value) noexcept {
	return __atomic_fetch_xor(address, value, __ATOMIC_RELAXED);
}
template <typename T>
T hostAtomicExchange(T* address, T value) noexcept {
	return __atomic_exchange_n(address, value, __ATOMIC_RELAXED);
}
template <typename T>
T hostAtomicCompareExchange(T* address, T expected, T desired) noexcept {
	__atomic_compare_exchange_n(address, &expected, desired, false, __ATOMIC_RELAXED, __ATOMIC_RELAXED);
	return expected;
}

template <typename T>
T shuffle(runtime::WarpOp op, T value, uint32_t operand) noexcept {
	uint64_t word = 0;
	std::memcpy(&word, &value, sizeof(T));
	word = runtime::warpExchange(op, word, operand);
	std::memcpy(&value, &word, sizeof(T));
	return value;
}
template <typename T>
T hostWarpShuffle(T value, uint32_t lane) noexcept {
	return shuffle(runtime::WarpOp::Shuffle, value, lane);
}
template <typename T>
T hostWarpShuffleXor(T value, uint32_t mask) noexcept {
	return shuffle(runtime::WarpOp::ShuffleXor, value, mask);
}
bool hostWarpAny(bool condition) noexcept {
	return runtime::warpExchange(runtime::WarpOp::Any, condition, 0) != 0;
}
bool hostWarpAll(bool condition) noexcept {
	return runtime::warpExchange(runtime::WarpOp::All, condition, 0) != 0;
}
uint32_t hostWarpBallot(bool condition) noexcept {
	return static_cast<uint32_t>(runtime::warpExchange(runtime::WarpOp::Ballot, condition, 0));
}

/// An index or a dimension is the same for the whole invocation of a kernel: a repeated query is one query.
constexpr FunctionAttributes CONSTANT_OF_THREAD {.modRefInfo = ModRefInfo::NoModRef, .willReturn = true};
constexpr FunctionAttributes ATOMIC {.modRefInfo = ModRefInfo::ModRef, .willReturn = true, .argMemOnly = true};

template <typename R, typename... Args>
val<R> query(R (*function)(Args...) noexcept) {
	return invoke(CONSTANT_OF_THREAD, function);
}

} // namespace

// ---- the API of device code ----------------------------------------------------------------------------------------

val<uint32_t> threadIdx_x() {
	return query(nautilus_gpu_thread_idx_x);
}
val<uint32_t> threadIdx_y() {
	return query(nautilus_gpu_thread_idx_y);
}
val<uint32_t> threadIdx_z() {
	return query(nautilus_gpu_thread_idx_z);
}

val<uint32_t> blockIdx_x() {
	return query(nautilus_gpu_block_idx_x);
}
val<uint32_t> blockIdx_y() {
	return query(nautilus_gpu_block_idx_y);
}
val<uint32_t> blockIdx_z() {
	return query(nautilus_gpu_block_idx_z);
}

val<uint32_t> blockDim_x() {
	return query(nautilus_gpu_block_dim_x);
}
val<uint32_t> blockDim_y() {
	return query(nautilus_gpu_block_dim_y);
}
val<uint32_t> blockDim_z() {
	return query(nautilus_gpu_block_dim_z);
}

val<uint32_t> gridDim_x() {
	return query(nautilus_gpu_grid_dim_x);
}
val<uint32_t> gridDim_y() {
	return query(nautilus_gpu_grid_dim_y);
}
val<uint32_t> gridDim_z() {
	return query(nautilus_gpu_grid_dim_z);
}

val<uint32_t> globalIdx_x() {
	return blockIdx_x() * blockDim_x() + threadIdx_x();
}

val<uint32_t> laneIdx() {
	return query(nautilus_gpu_lane_idx);
}
val<uint32_t> warpSize() {
	return query(nautilus_gpu_warp_size);
}

void syncThreads() {
	invoke(nautilus_gpu_sync_threads);
}

val<uint8_t*> details::sharedAlloca(uint32_t bytes, uint32_t align) {
	// a call the optimizer may neither merge with another one nor move: each is an allocation of its own
	return static_cast<val<uint8_t*>>(
	    invoke(nautilus_gpu_shared_alloca, val<uint32_t>(bytes), val<uint32_t>(align), val<uint32_t>(UINT32_MAX)));
}

#define NAUTILUS_GPU_ATOMIC(Name, Concept)                                                                             \
	template <Concept T>                                                                                               \
	val<T> atomic##Name(val<T*> address, val<std::type_identity_t<T>> value) {                                         \
		return invoke(ATOMIC, hostAtomic##Name<T>, address, value);                                                    \
	}
NAUTILUS_GPU_ATOMIC(Add, AtomicAddable)
NAUTILUS_GPU_ATOMIC(Sub, AtomicInteger)
NAUTILUS_GPU_ATOMIC(Min, AtomicInteger)
NAUTILUS_GPU_ATOMIC(Max, AtomicInteger)
NAUTILUS_GPU_ATOMIC(And, AtomicInteger)
NAUTILUS_GPU_ATOMIC(Or, AtomicInteger)
NAUTILUS_GPU_ATOMIC(Xor, AtomicInteger)
NAUTILUS_GPU_ATOMIC(Exchange, AtomicInteger)
#undef NAUTILUS_GPU_ATOMIC

template <AtomicInteger T>
val<T> atomicCompareExchange(val<T*> address, val<std::type_identity_t<T>> expected,
                             val<std::type_identity_t<T>> desired) {
	return invoke(ATOMIC, hostAtomicCompareExchange<T>, address, expected, desired);
}

// a warp operation reads the other lanes: like a barrier it stays where it is, which a call without attributes does
template <WarpValue T>
val<T> warpShuffle(val<T> value, val<uint32_t> lane) {
	return invoke(hostWarpShuffle<T>, value, lane);
}
template <WarpValue T>
val<T> warpShuffleXor(val<T> value, val<uint32_t> mask) {
	return invoke(hostWarpShuffleXor<T>, value, mask);
}
val<bool> warpAny(val<bool> condition) {
	return invoke(hostWarpAny, condition);
}
val<bool> warpAll(val<bool> condition) {
	return invoke(hostWarpAll, condition);
}
val<uint32_t> warpBallot(val<bool> condition) {
	return invoke(hostWarpBallot, condition);
}

#define NAUTILUS_GPU_FOR_INTEGERS(X) X(uint32_t, u32) X(int32_t, i32) X(uint64_t, u64) X(int64_t, i64)
#define NAUTILUS_GPU_INSTANTIATE_ATOMIC(Name, T) template val<T> atomic##Name<T>(val<T*>, val<std::type_identity_t<T>>);
#define NAUTILUS_GPU_INSTANTIATE_WARP(T)                                                                               \
	template val<T> warpShuffle<T>(val<T>, val<uint32_t>);                                                             \
	template val<T> warpShuffleXor<T>(val<T>, val<uint32_t>);
#define NAUTILUS_GPU_INSTANTIATE(T, suffix)                                                                            \
	NAUTILUS_GPU_INSTANTIATE_ATOMIC(Add, T)                                                                            \
	NAUTILUS_GPU_INSTANTIATE_ATOMIC(Sub, T)                                                                            \
	NAUTILUS_GPU_INSTANTIATE_ATOMIC(Min, T)                                                                            \
	NAUTILUS_GPU_INSTANTIATE_ATOMIC(Max, T)                                                                            \
	NAUTILUS_GPU_INSTANTIATE_ATOMIC(And, T)                                                                            \
	NAUTILUS_GPU_INSTANTIATE_ATOMIC(Or, T)                                                                             \
	NAUTILUS_GPU_INSTANTIATE_ATOMIC(Xor, T)                                                                            \
	NAUTILUS_GPU_INSTANTIATE_ATOMIC(Exchange, T)                                                                       \
	template val<T> atomicCompareExchange<T>(val<T*>, val<std::type_identity_t<T>>, val<std::type_identity_t<T>>);     \
	NAUTILUS_GPU_INSTANTIATE_WARP(T)
NAUTILUS_GPU_FOR_INTEGERS(NAUTILUS_GPU_INSTANTIATE)
NAUTILUS_GPU_INSTANTIATE_ATOMIC(Add, float)
NAUTILUS_GPU_INSTANTIATE_WARP(float)

// ---- the API of host code ------------------------------------------------------------------------------------------

void setGrid(val<uint32_t> x, val<uint32_t> y, val<uint32_t> z) {
	invoke(nautilus_gpu_set_grid, x, y, z);
}
void setBlock(val<uint32_t> x, val<uint32_t> y, val<uint32_t> z) {
	invoke(nautilus_gpu_set_block, x, y, z);
}

void synchronize() {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		invoke<void>(nautilus_gpu_synchronize);
		return;
	}
#endif
	runtime::synchronizeDevices();
}

std::string details::uniqueKernelName(std::string_view name, const void* identity) {
	static std::mutex mutex;
	static std::map<std::string, const void*, std::less<>> names;
	std::lock_guard lock(mutex);
	std::string candidate(name);
	for (unsigned i = 2;; ++i) {
		const auto [entry, added] = names.try_emplace(candidate, identity);
		if (added || entry->second == identity) {
			return candidate;
		}
		candidate = std::string(name) + "_" + std::to_string(i);
	}
}

void details::launchInterpreted(const char* kernel, const uint32_t (&dims)[6], const std::function<void()>& body) {
	const runtime::Dim3 grid {dims[0], dims[1], dims[2]}, block {dims[3], dims[4], dims[5]};
	constexpr uint64_t limit = 1024;
	if (block.count() == 0 || block.count() > limit) {
		throw GPUException("launch of kernel '" + std::string(kernel) + "': a block of " +
		                   std::to_string(block.count()) + " threads is not between 1 and " + std::to_string(limit));
	}
	const runtime::ClearDeclarations clear;
	// what the kernel does is not known before it runs, so its threads are always able to wait for each other
	runtime::runGrid(kernel, grid, block, 0, true, body);
}

// ---- registration --------------------------------------------------------------------------------------------------

namespace {

void registerDeviceOperations() {
	using namespace nautilus::ext;
	constexpr uint32_t PURE =
	    AttrNoArgRead | AttrNoArgWrite | AttrNoOtherRead | AttrNoOtherWrite | AttrNoUnwind | AttrWillReturn;
	constexpr uint32_t ARGUMENT_MEMORY = AttrNoOtherRead | AttrNoOtherWrite | AttrNoUnwind | AttrWillReturn;
#define NAUTILUS_GPU_REGISTER_XYZ(name)                                                                                \
	registerIntrinsicFor("gpu." #name "_x", nautilus_gpu_##name##_x, PURE);                                            \
	registerIntrinsicFor("gpu." #name "_y", nautilus_gpu_##name##_y, PURE);                                            \
	registerIntrinsicFor("gpu." #name "_z", nautilus_gpu_##name##_z, PURE)
	NAUTILUS_GPU_REGISTER_XYZ(thread_idx);
	NAUTILUS_GPU_REGISTER_XYZ(block_idx);
	NAUTILUS_GPU_REGISTER_XYZ(block_dim);
	NAUTILUS_GPU_REGISTER_XYZ(grid_dim);
	registerIntrinsicFor("gpu.lane_idx", nautilus_gpu_lane_idx, PURE);
	registerIntrinsicFor("gpu.warp_size", nautilus_gpu_warp_size, PURE);
	registerIntrinsicFor("gpu.sync_threads", nautilus_gpu_sync_threads);
	registerIntrinsicFor("gpu.shared_alloca", nautilus_gpu_shared_alloca);
#define NAUTILUS_GPU_REGISTER_TYPED(T, suffix)                                                                         \
	registerIntrinsicFor("gpu.atomic_add_" #suffix, hostAtomicAdd<T>, ARGUMENT_MEMORY);                                \
	registerIntrinsicFor("gpu.atomic_sub_" #suffix, hostAtomicSub<T>, ARGUMENT_MEMORY);                                \
	registerIntrinsicFor("gpu.atomic_min_" #suffix, hostAtomicMin<T>, ARGUMENT_MEMORY);                                \
	registerIntrinsicFor("gpu.atomic_max_" #suffix, hostAtomicMax<T>, ARGUMENT_MEMORY);                                \
	registerIntrinsicFor("gpu.atomic_and_" #suffix, hostAtomicAnd<T>, ARGUMENT_MEMORY);                                \
	registerIntrinsicFor("gpu.atomic_or_" #suffix, hostAtomicOr<T>, ARGUMENT_MEMORY);                                  \
	registerIntrinsicFor("gpu.atomic_xor_" #suffix, hostAtomicXor<T>, ARGUMENT_MEMORY);                                \
	registerIntrinsicFor("gpu.atomic_xchg_" #suffix, hostAtomicExchange<T>, ARGUMENT_MEMORY);                          \
	registerIntrinsicFor("gpu.atomic_cas_" #suffix, hostAtomicCompareExchange<T>, ARGUMENT_MEMORY);                    \
	registerIntrinsicFor("gpu.warp_shuffle_" #suffix, hostWarpShuffle<T>);                                             \
	registerIntrinsicFor("gpu.warp_shuffle_xor_" #suffix, hostWarpShuffleXor<T>);
	NAUTILUS_GPU_FOR_INTEGERS(NAUTILUS_GPU_REGISTER_TYPED)
	registerIntrinsicFor("gpu.atomic_add_f32", hostAtomicAdd<float>, ARGUMENT_MEMORY);
	registerIntrinsicFor("gpu.warp_shuffle_f32", hostWarpShuffle<float>);
	registerIntrinsicFor("gpu.warp_shuffle_xor_f32", hostWarpShuffleXor<float>);
	registerIntrinsicFor("gpu.warp_any", hostWarpAny);
	registerIntrinsicFor("gpu.warp_all", hostWarpAll);
	registerIntrinsicFor("gpu.warp_ballot", hostWarpBallot);
	registerIntrinsicFor("gpu.launch", nautilus_gpu_launch);
	registerIntrinsicFor("gpu.launch_async", nautilus_gpu_launch_async);
	registerIntrinsicFor("gpu.host_buffer", nautilus_gpu_host_buffer);
	registerIntrinsicFor("gpu.reduction_slots", nautilus_gpu_reduction_slots);
	registerIntrinsicFor("gpu.synchronize", nautilus_gpu_synchronize);
	registerIntrinsicFor("gpu.set_grid", nautilus_gpu_set_grid, PURE);
	registerIntrinsicFor("gpu.set_block", nautilus_gpu_set_block, PURE);
}

/// `engine.backend=cuda` and `engine.backend=metal` of 0.3: the module is compiled for that device, and its host code
/// by the best host backend of the build. New code sets `gpu.device`.
class DeviceAliasBackend final : public compiler::CompilationBackend {
public:
	std::unique_ptr<compiler::Executable>
	compile(const std::shared_ptr<compiler::ir::IRGraph>& ir, const compiler::DumpHandler& dumpHandler,
	        const engine::Options& options, compiler::CompilationStatistics* statistics,
	        const compiler::nirbackend::CancellationToken* cancellation) const override {
		return host().compile(ir, dumpHandler, options, statistics, cancellation);
	}
	compiler::ExceptionPropagationMode getExceptionPropagationMode() const override {
		return host().getExceptionPropagationMode();
	}
	bool compilesNir() const override {
		return host().compilesNir();
	}

private:
	static const compiler::CompilationBackend& host() {
		const auto* registry = compiler::CompilationBackendRegistry::getInstance();
		for (const auto* name : {"asmjit", "mlir", "tbc", "cpp"}) {
			if (registry->hasBackend(name)) {
				return *registry->getBackend(name);
			}
		}
		throw GPUException("this build of Nautilus has no backend that compiles host code");
	}
};

// Runs at static initialization: every user of the API above pulls this object file out of the archive, so the plugin
// needs no whole-archive linking.
struct GpuPluginInit {
	GpuPluginInit() {
		registerDeviceOperations();
		registerPartitionPass();
		auto* backends = compiler::CompilationBackendRegistry::getInstance();
#ifdef ENABLE_CUDA_BACKEND
		backends->registerBackend("cuda", std::make_unique<DeviceAliasBackend>());
#endif
#ifdef ENABLE_METAL_BACKEND
		backends->registerBackend("metal", std::make_unique<DeviceAliasBackend>());
#endif
	}
};
const GpuPluginInit pluginInit_;

} // namespace
} // namespace nautilus::gpu
