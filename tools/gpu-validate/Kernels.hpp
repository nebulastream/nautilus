#pragma once

#include "nautilus/gpu/gpu.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include <cstdint>

/// The kernels of 17-gpu.md §4.8 in Nautilus, and the functions that launch them. `kernels.metal` and `kernels.cu` are
/// the same algorithms written by hand; a change here belongs there too.
namespace nautilus::gpu::validate {

constexpr uint32_t BLOCK = 256;
/// Blocks of a reduction: enough to fill the largest devices, few enough for the host to combine.
constexpr uint32_t REDUCTION_BLOCKS = 1024;

inline val<uint32_t> blocksFor(val<uint32_t> n) {
	return n / BLOCK + nautilus::select(n % BLOCK != 0u, val<uint32_t>(1u), val<uint32_t>(0u));
}

static NautilusKernelFunction vecAddKernel {
    "vecAdd", [](val<const float*> a, val<const float*> b, val<float*> c, val<uint32_t> n) {
	    auto i = globalIdx_x();
	    if (i < n) {
		    c[i] = a[i] + b[i];
	    }
    }};
inline void vecAdd(val<const float*> a, val<const float*> b, val<float*> c, val<uint32_t> n) {
	launch(vecAddKernel, GridDim {blocksFor(n)}, BlockDim {BLOCK}, a, b, c, n);
}

static NautilusKernelFunction saxpyKernel {"saxpy",
                                           [](val<const float*> x, val<float*> y, val<float> a, val<uint32_t> n) {
	                                           auto i = globalIdx_x();
	                                           if (i < n) {
		                                           y[i] = a * x[i] + y[i];
	                                           }
                                           }};
inline void saxpy(val<const float*> x, val<float*> y, val<float> a, val<uint32_t> n) {
	launch(saxpyKernel, GridDim {blocksFor(n)}, BlockDim {BLOCK}, x, y, a, n);
}

/// The prefix sums within each block, by doubling distances in shared memory, and the sum of each block.
static NautilusKernelFunction scanBlocksKernel {
    "scanBlocks", [](val<const uint32_t*> in, val<uint32_t*> out, val<uint32_t*> sums, val<uint32_t> n) {
	    auto values = sharedArray<uint32_t, 2 * BLOCK>();
	    const val<uint32_t> t = threadIdx_x();
	    const val<uint32_t> i = globalIdx_x();
	    val<uint32_t> value(0u);
	    if (i < n) {
		    value = in[i];
	    }
	    uint32_t round = 0;
	    for (static_val<uint32_t> distance = 1; distance < BLOCK; distance = distance * 2) {
		    values[t + round * BLOCK] = value;
		    syncThreads();
		    if (t >= uint32_t(distance)) {
			    value = value + values[t - uint32_t(distance) + round * BLOCK];
		    }
		    round = 1 - round;
	    }
	    if (i < n) {
		    out[i] = value;
	    }
	    if (t == BLOCK - 1) {
		    sums[blockIdx_x()] = value;
	    }
    }};
static NautilusKernelFunction addOffsetsKernel {"addOffsets",
                                                [](val<uint32_t*> out, val<const uint32_t*> sums, val<uint32_t> n) {
	                                                const val<uint32_t> i = globalIdx_x();
	                                                const val<uint32_t> block = blockIdx_x();
	                                                if (i < n && block > 0u) {
		                                                out[i] = out[i] + sums[block - 1u];
	                                                }
                                                }};
/// Three levels of blocks reach 2^24 elements. The sums of the levels are in `sums`, one level after the other.
inline void prefixSum(val<const uint32_t*> in, val<uint32_t*> out, val<uint32_t*> sums, val<uint32_t> n) {
	const val<uint32_t> n1 = blocksFor(n);
	const val<uint32_t> n2 = blocksFor(n1);
	val<uint32_t*> level1 = sums;
	val<uint32_t*> level2 = level1 + n1;
	val<uint32_t*> level3 = level2 + n2;
	const BlockDim block {BLOCK};
	launch(scanBlocksKernel, GridDim {n1}, block, in, out, level1, n);
	launch(scanBlocksKernel, GridDim {n2}, block, level1, level1, level2, n1);
	launch(scanBlocksKernel, GridDim {blocksFor(n2)}, block, level2, level2, level3, n2);
	launch(addOffsetsKernel, GridDim {n2}, block, level1, level2, n1);
	launch(addOffsetsKernel, GridDim {n1}, block, out, level1, n);
}

/// A sum with shared memory and warp shuffles.
static NautilusKernelFunction reductionKernel {
    "reduction", [](val<const uint32_t*> in, val<uint32_t*> results, val<uint32_t> n, val<uint32_t> perBlock) {
	    auto warps = sharedArray<uint32_t, BLOCK / 32>();
	    const val<uint32_t> t = threadIdx_x();
	    const val<uint32_t> begin = blockIdx_x() * perBlock;
	    const val<uint32_t> end = nautilus::select(begin + perBlock < n, begin + perBlock, n);
	    val<uint32_t> sum(0u);
	    for (val<uint32_t> i = begin + t; i < end; i = i + BLOCK) {
		    sum = sum + in[i];
	    }
	    for (static_val<uint32_t> mask = 16; mask != uint32_t(0); mask = mask / 2) {
		    sum = sum + warpShuffleXor(sum, uint32_t(mask));
	    }
	    if (laneIdx() == 0u) {
		    warps[t / 32u] = sum;
	    }
	    syncThreads();
	    if (t == 0u) {
		    for (val<uint32_t> w = 1u; w < BLOCK / 32; w = w + 1u) {
			    sum = sum + warps[w];
		    }
		    results[blockIdx_x()] = sum;
	    }
    }};
inline void reduction(val<const uint32_t*> in, val<uint32_t*> results, val<uint32_t> n, val<uint32_t> perBlock,
                      val<uint32_t> blocks) {
	launch(reductionKernel, GridDim {blocks}, BlockDim {BLOCK}, in, results, n, perBlock);
}

/// TPC-H Q6: the revenue lost to discounts in a year. Dates are days since 1970, discounts percent, prices cents.
static NautilusKernelFunction filterAggregateKernel {
    "filterAggregate", [](val<const int32_t*> shipdate, val<const int32_t*> discount, val<const int32_t*> quantity,
                          val<const int32_t*> price, val<int64_t*> results, val<uint32_t> n, val<uint32_t> perBlock) {
	    constexpr uint32_t roots = 16;
	    auto shared = sharedArray<int64_t, BLOCK>();
	    const val<uint32_t> t = threadIdx_x();
	    const val<uint32_t> begin = blockIdx_x() * perBlock;
	    const val<uint32_t> end = nautilus::select(begin + perBlock < n, begin + perBlock, n);
	    val<int64_t> sum(int64_t(0));
	    for (val<uint32_t> i = begin + t; i < end; i = i + BLOCK) {
		    if (shipdate[i] >= 8766 && shipdate[i] < 9131 && discount[i] >= 5 && discount[i] <= 7 && quantity[i] < 24) {
			    sum = sum + static_cast<val<int64_t>>(val<int32_t>(price[i])) *
			                    static_cast<val<int64_t>>(val<int32_t>(discount[i]));
		    }
	    }
	    shared[t] = sum;
	    syncThreads();
	    if (t < roots) {
		    for (val<uint32_t> i = t + roots; i < BLOCK; i = i + roots) {
			    sum = sum + shared[i];
		    }
		    shared[t] = sum;
	    }
	    syncThreads();
	    if (t == 0u) {
		    for (val<uint32_t> i = 1u; i < roots; i = i + 1u) {
			    sum = sum + shared[i];
		    }
		    results[blockIdx_x()] = sum;
	    }
    }};
inline void filterAggregate(val<const int32_t*> shipdate, val<const int32_t*> discount, val<const int32_t*> quantity,
                            val<const int32_t*> price, val<int64_t*> results, val<uint32_t> n, val<uint32_t> perBlock,
                            val<uint32_t> blocks) {
	launch(filterAggregateKernel, GridDim {blocks}, BlockDim {BLOCK}, shipdate, discount, quantity, price, results, n,
	       perBlock);
}

} // namespace nautilus::gpu::validate
