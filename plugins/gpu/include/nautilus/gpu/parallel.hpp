#pragma once

#include "nautilus/gpu/gpu.hpp"
#include "nautilus/select.hpp"
#include <algorithm>
#include <concepts>
#include <cstdint>
#include <limits>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>

/// Loops and reductions on the device, without writing a kernel (docs/gpu.md, "Parallel loops"). They choose the grid
/// and the block, define the kernel and launch it; `gpu::launch` is there for what they do not cover.
///
/// The body of a loop is a lambda that captures nothing: it is compiled for the device, where the variables of the host
/// function do not exist. What it needs is passed after it and arrives as its parameters.
namespace nautilus::gpu {

/// The sizes of a two-dimensional loop.
struct Extent {
	val<uint32_t> x;
	val<uint32_t> y;
};

// The operations of `parallelReduce`. An operation of your own is a type like these: `identity<T>()`, and a call that
// combines two values and works on the device and on the host. It must be associative and commutative.

struct Sum {
	template <typename T>
	static constexpr T identity() {
		return T(0);
	}
	template <typename T>
	val<T> operator()(val<T> a, val<T> b) const {
		return a + b;
	}
};
struct Product {
	template <typename T>
	static constexpr T identity() {
		return T(1);
	}
	template <typename T>
	val<T> operator()(val<T> a, val<T> b) const {
		return a * b;
	}
};
struct Min {
	template <typename T>
	static constexpr T identity() {
		return std::numeric_limits<T>::has_infinity ? std::numeric_limits<T>::infinity()
		                                            : std::numeric_limits<T>::max();
	}
	template <typename T>
	val<T> operator()(val<T> a, val<T> b) const {
		return select(b < a, b, a);
	}
};
struct Max {
	template <typename T>
	static constexpr T identity() {
		return std::numeric_limits<T>::has_infinity ? -std::numeric_limits<T>::infinity()
		                                            : std::numeric_limits<T>::lowest();
	}
	template <typename T>
	val<T> operator()(val<T> a, val<T> b) const {
		return select(a < b, b, a);
	}
};

namespace details {

/// The type a kernel receives for an argument: a value for an element (`a[i]`), a pointer for a host array.
template <typename Arg>
struct KernelParameter {
	static_assert(std::is_arithmetic_v<Arg> || std::is_pointer_v<Arg>,
	              "a kernel takes numbers, pointers and host arrays (gpu::copyIn, copyOut, copyInOut)");
	using Type = val<Arg>;
};
template <typename T>
struct KernelParameter<val<T>> {
	using Type = val<std::remove_cvref_t<T>>;
};
template <typename T>
struct KernelParameter<HostBuffer<T>> {
	using Type = val<T*>;
};
template <typename Arg>
using KernelParameterOf = typename KernelParameter<std::remove_cvref_t<Arg>>::Type;

/// The type of the index of a loop over `N` elements: the type of the count, at least 32 bits wide.
template <typename N>
using IndexOf = decltype(+std::declval<typename KernelParameterOf<N>::raw_type>());

template <typename Body>
constexpr void checkBody() {
	static_assert(
	    std::is_empty_v<Body> && std::default_initializable<Body>,
	    "the body of a parallel loop is a lambda without captures: it runs on the device, where the variables "
	    "of the host function do not exist. Pass what it needs as arguments after the body");
}

/// `name`, or a variation of it if another loop of the process has it: functions are told apart by their names.
/// `identity` stands for the loop.
std::string uniqueKernelName(std::string_view name, const void* identity);

/// The one kernel object of a kernel type; it must outlive the functions that launch it.
template <typename Kernel>
NautilusKernelFunction<Kernel>& kernelOf(std::string_view name) {
	static const char identity = 0;
	static NautilusKernelFunction<Kernel> kernel {uniqueKernelName(name, &identity), Kernel {}};
	return kernel;
}

/// The number of elements as an unsigned value; a negative count is an empty loop.
template <typename Index, typename N>
val<std::make_unsigned_t<Index>> elementCount(N&& n) {
	val<Index> count = std::forward<N>(n);
	if constexpr (std::is_signed_v<Index>) {
		count = select(count < val<Index>(0), val<Index>(0), count);
	}
	return static_cast<val<std::make_unsigned_t<Index>>>(count);
}

/// The blocks of `size` threads that `count` elements need. Not `(count + size - 1) / size`, which can overflow.
template <typename Count>
val<uint32_t> blocksFor(const val<Count>& count, const val<uint32_t>& size) {
	const auto divisor = static_cast<val<Count>>(size);
	return static_cast<val<uint32_t>>(count / divisor) +
	       select(count % divisor != val<Count>(0), val<uint32_t>(1u), val<uint32_t>(0u));
}

constexpr uint32_t LOOP_BLOCK = 256;
constexpr uint32_t LOOP_TILE = 16;

template <typename Index, typename Body, typename... Params>
struct LoopKernel {
	using Count = std::make_unsigned_t<Index>;
	void operator()(val<Count> count, Params... args) const {
		// compared unsigned: the threads after the last element have indices the signed type may not hold
		const val<Count> i = static_cast<val<Count>>(blockIdx_x()) * static_cast<val<Count>>(blockDim_x()) +
		                     static_cast<val<Count>>(threadIdx_x());
		if (i < count) {
			Body {}(static_cast<val<Index>>(i), args...);
		}
	}
};

template <typename Body, typename... Params>
struct PlaneKernel {
	void operator()(val<uint32_t> width, val<uint32_t> height, Params... args) const {
		const val<uint32_t> x = blockIdx_x() * blockDim_x() + threadIdx_x();
		const val<uint32_t> y = blockIdx_y() * blockDim_y() + threadIdx_y();
		if (x < width && y < height) {
			Body {}(x, y, args...);
		}
	}
};

template <bool Async, typename N, typename Body, typename... Args>
    requires(!std::same_as<std::remove_cvref_t<N>, Extent>)
void parallelFor(std::string_view name, N&& n, Body, Args&&... args) {
	checkBody<Body>();
	using Index = IndexOf<N>;
	static_assert(std::is_integral_v<Index>, "a parallel loop runs over an integral number of elements");
	static_assert(std::invocable<Body, val<Index>, KernelParameterOf<Args>...>,
	              "the body of a parallel loop takes the index, which has the type of the count, and the arguments");
	const auto count = elementCount<Index>(std::forward<N>(n));
	auto& kernel = kernelOf<LoopKernel<Index, Body, KernelParameterOf<Args>...>>(name);
	launch<Async>(kernel, GridDim {blocksFor(count, LOOP_BLOCK)}, BlockDim {LOOP_BLOCK}, count,
	              std::forward<Args>(args)...);
}

template <bool Async, typename Body, typename... Args>
void parallelFor(std::string_view name, const Extent& extent, Body, Args&&... args) {
	checkBody<Body>();
	static_assert(std::invocable<Body, val<uint32_t>, val<uint32_t>, KernelParameterOf<Args>...>,
	              "the body of a two-dimensional loop takes x and y as val<uint32_t>, and the arguments");
	auto& kernel = kernelOf<PlaneKernel<Body, KernelParameterOf<Args>...>>(name);
	launch<Async>(kernel, GridDim {blocksFor(extent.x, LOOP_TILE), blocksFor(extent.y, LOOP_TILE), 1u},
	              BlockDim {LOOP_TILE, LOOP_TILE, 1u}, extent.x, extent.y, std::forward<Args>(args)...);
}

/// Reduces a range of `perBlock` elements per block. A thread takes every 256th element of the range, so that the
/// threads of a warp read neighbors; the block combines its threads in shared memory and writes one result.
template <typename Index, typename Op, typename T, typename Body, typename... Params>
struct ReduceKernel {
	void operator()(val<uint64_t> count, val<uint64_t> perBlock, val<T*> results, Params... args) const {
		constexpr uint32_t roots = 16; // two rounds of 16 instead of eight of 2: a barrier costs more than a few reads
		static_assert(roots * roots == LOOP_BLOCK);
		auto shared = sharedArray<T, LOOP_BLOCK>();
		const val<uint32_t> thread = threadIdx_x();
		const val<uint64_t> begin = static_cast<val<uint64_t>>(blockIdx_x()) * perBlock;
		const val<uint64_t> end = select(count < begin + perBlock, count, begin + perBlock);
		val<T> result(Op::template identity<T>());
		for (val<uint64_t> i = begin + static_cast<val<uint64_t>>(thread); i < end; i = i + uint64_t(LOOP_BLOCK)) {
			result = Op {}(result, val<T>(Body {}(static_cast<val<Index>>(i), args...)));
		}
		shared[thread] = result;
		syncThreads();
		if (thread < roots) {
			for (val<uint32_t> i = thread + roots; i < LOOP_BLOCK; i = i + roots) {
				result = Op {}(result, val<T>(shared[i]));
			}
			shared[thread] = result;
		}
		syncThreads();
		if (thread == 0u) {
			for (val<uint32_t> i = 1u; i < roots; i = i + 1u) {
				result = Op {}(result, val<T>(shared[i]));
			}
			results[blockIdx_x()] = result;
		}
	}
};

} // namespace details

/// Runs `body(i, args...)` for every `i` in `[0, n)` on the device, in any order and in parallel, and returns when all
/// are done. The index has the type of `n`. `name` names the kernel in errors, dumps and profilers; no
/// kernel or NautilusFunction of the module may have it.
///
/// @code
/// void saxpy(val<float> a, val<const float*> x, val<float*> y, val<uint32_t> n) {
///     gpu::parallelFor("saxpy", n, [](val<uint32_t> i, val<float> a, val<const float*> x, val<float*> y) {
///         y[i] = a * x[i] + y[i];
///     }, a, x, y);
/// }
/// @endcode
///
/// With an `Extent` the loop has two dimensions and calls `body(x, y, args...)`.
template <typename N, typename Body, typename... Args>
void parallelFor(std::string_view name, N&& n, Body body, Args&&... args) {
	details::parallelFor<false>(name, std::forward<N>(n), body, std::forward<Args>(args)...);
}

/// As `parallelFor`, but returns once the loop is enqueued; see `launchAsync`.
template <typename N, typename Body, typename... Args>
void parallelForAsync(std::string_view name, N&& n, Body body, Args&&... args) {
	details::parallelFor<true>(name, std::forward<N>(n), body, std::forward<Args>(args)...);
}

/// Combines `body(i, args...)` for every `i` in `[0, n)` with `op` (`Sum`, `Product`, `Min`, `Max` or your own) and
/// returns the result to the host; the identity of `op` if `n` is 0. The result has the type the body returns, so widen
/// there what could overflow. The order in which values are combined depends on `n` alone: a sum of floating-point
/// numbers is the same in every run.
///
/// @code
/// val<uint64_t> total = gpu::parallelReduce("total", n, gpu::Sum {},
///     [](val<uint32_t> i, val<const uint32_t*> price) { return val<uint64_t>(price[i]); }, price);
/// @endcode
template <typename N, typename Op, typename Body, typename... Args>
auto parallelReduce(std::string_view name, N&& n, Op, Body, Args&&... args) {
	details::checkBody<Body>();
	static_assert(std::is_empty_v<Op> && std::default_initializable<Op>, "the operation of a reduction has no state");
	using Index = details::IndexOf<N>;
	static_assert(std::is_integral_v<Index>, "a reduction runs over an integral number of elements");
	static_assert(std::invocable<Body, val<Index>, details::KernelParameterOf<Args>...>,
	              "the body of a reduction takes the index, which has the type of the count, and the arguments");
	using Result = std::invoke_result_t<Body, val<Index>, details::KernelParameterOf<Args>...>;
	using T = typename details::KernelParameterOf<Result>::raw_type;
	static_assert(std::is_arithmetic_v<T> && !std::same_as<T, bool>,
	              "the body of a reduction returns a number; use select(condition, 1, 0) to count");

	// Enough blocks to fill the largest devices, few enough that the host combines their results in no time.
	constexpr uint32_t maxBlocks = NAUTILUS_GPU_REDUCTION_SLOTS;
	const auto count = static_cast<val<uint64_t>>(details::elementCount<Index>(std::forward<N>(n)));
	const val<uint32_t> needed = details::blocksFor(count, details::LOOP_BLOCK);
	const val<uint32_t> blocks = select(needed < maxBlocks, needed, val<uint32_t>(maxBlocks));
	// a multiple of the block, so that every thread has the same number of elements; blocks is 0 for an empty range
	const val<uint32_t> divisor = select(blocks == 0u, val<uint32_t>(1u), blocks);
	const val<uint64_t> perBlock =
	    static_cast<val<uint64_t>>(details::blocksFor(static_cast<val<uint64_t>>(needed), divisor)) *
	    uint64_t(details::LOOP_BLOCK);

	auto results = static_cast<val<T*>>(invoke(nautilus_gpu_reduction_slots));
	auto& kernel =
	    details::kernelOf<details::ReduceKernel<Index, Op, T, Body, details::KernelParameterOf<Args>...>>(name);
	launch(kernel, GridDim {blocks}, BlockDim {details::LOOP_BLOCK}, count, perBlock,
	       copyOut(results, static_cast<val<uint64_t>>(blocks)), std::forward<Args>(args)...);
	val<T> result(Op::template identity<T>());
	for (val<uint32_t> i = 0u; i < blocks; i = i + 1u) {
		result = Op {}(result, val<T>(results[i]));
	}
	return result;
}

} // namespace nautilus::gpu
