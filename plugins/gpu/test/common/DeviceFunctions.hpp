#pragma once

#include "GPUFunctions.hpp"
#include "nautilus/gpu/memory.hpp"
#include "nautilus/gpu/runtime.hpp"
#include "nautilus/select.hpp"
#include "nautilus/std/bit.h"
#include "nautilus/std/cmath.h"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstring>
#include <limits>
#include <numeric>
#include <vector>

// Kernels for every feature of device code, and the behavior every device must show for them. One suite runs them on
// the emulator, on the generated CUDA and Metal sources, and on a GPU where there is one.
namespace nautilus::engine {

template <typename T>
using Buffer = gpu::ManagedBuffer<T>;

template <typename T>
void fill(Buffer<T>& buffer, const std::vector<T>& values) {
	std::copy(values.begin(), values.end(), buffer.data());
}

// ---- indices -------------------------------------------------------------------------------------------------------

/// Every thread of a 3-dimensional grid writes who it is.
static auto positionsKernel =
    gpu::NautilusKernelFunction {"positions", [](val<uint32_t*> out) {
	                                 auto x = gpu::blockIdx_x() * gpu::blockDim_x() + gpu::threadIdx_x();
	                                 auto y = gpu::blockIdx_y() * gpu::blockDim_y() + gpu::threadIdx_y();
	                                 auto z = gpu::blockIdx_z() * gpu::blockDim_z() + gpu::threadIdx_z();
	                                 auto width = gpu::gridDim_x() * gpu::blockDim_x();
	                                 auto height = gpu::gridDim_y() * gpu::blockDim_y();
	                                 out[x + width * (y + height * z)] =
	                                     x + y * val<uint32_t>(100u) + z * val<uint32_t>(10000u);
                                 }};
inline void launchPositions(val<uint32_t*> out) {
	gpu::launch(positionsKernel, gpu::GridDim {val<uint32_t>(3u), val<uint32_t>(2u), val<uint32_t>(2u)},
	            gpu::BlockDim {val<uint32_t>(4u), val<uint32_t>(3u), val<uint32_t>(2u)}, out);
}

// ---- arguments -----------------------------------------------------------------------------------------------------

/// A parameter of every scalar type, between pointers.
static auto argumentsKernel = gpu::NautilusKernelFunction {
    "arguments",
    [](val<int64_t*> out, val<bool> b, val<int8_t> i8, val<uint8_t> u8, val<int16_t> i16, val<uint16_t> u16,
       val<float*> floats, val<int32_t> i32, val<uint32_t> u32, val<int64_t> i64, val<float> f32) {
	    if (gpu::globalIdx_x() == 0u) {
		    out[0] = static_cast<val<int64_t>>(i8);
		    out[1] = static_cast<val<int64_t>>(u8);
		    out[2] = static_cast<val<int64_t>>(i16);
		    out[3] = static_cast<val<int64_t>>(u16);
		    out[4] = static_cast<val<int64_t>>(i32);
		    out[5] = static_cast<val<int64_t>>(u32);
		    out[6] = i64;
		    if (b) {
			    out[7] = val<int64_t>(int64_t(1));
		    } else {
			    out[7] = val<int64_t>(int64_t(2));
		    }
		    floats[0] = f32;
	    }
    }};
inline void launchArguments(val<int64_t*> out, val<bool> b, val<int8_t> i8, val<uint8_t> u8, val<int16_t> i16,
                            val<uint16_t> u16, val<float*> floats, val<int32_t> i32, val<uint32_t> u32,
                            val<int64_t> i64, val<float> f32) {
	gpu::launch(argumentsKernel, gpu::GridDim {val<uint32_t>(1u)}, gpu::BlockDim {val<uint32_t>(4u)}, out, b, i8, u8,
	            i16, u16, floats, i32, u32, i64, f32);
}

// ---- integer arithmetic --------------------------------------------------------------------------------------------

/// Divisions that a host traps on or that are undefined in C++; `in` holds pairs.
template <typename T>
void divideBody(val<T*> in, val<T*> out, val<uint32_t> n) {
	auto i = gpu::globalIdx_x();
	if (i < n) {
		val<T> a = in[i * 2u];
		val<T> b = in[i * 2u + 1u];
		out[i * 4u] = a / b;
		out[i * 4u + 1u] = a % b;
		out[i * 4u + 2u] = a / val<T>(T(7));
		out[i * 4u + 3u] = a % val<T>(static_cast<T>(-1));
	}
}
static auto divideI32Kernel = gpu::NautilusKernelFunction {"divideI32", divideBody<int32_t>};
static auto divideI64Kernel = gpu::NautilusKernelFunction {"divideI64", divideBody<int64_t>};
static auto divideU32Kernel = gpu::NautilusKernelFunction {"divideU32", divideBody<uint32_t>};
static auto divideI16Kernel = gpu::NautilusKernelFunction {"divideI16", divideBody<int16_t>};
template <typename T>
void launchDivide(val<T*> in, val<T*> out, val<uint32_t> n) {
	const gpu::GridDim grid {(n + 7u) / 8u};
	const gpu::BlockDim block {val<uint32_t>(8u)};
	if constexpr (std::is_same_v<T, int32_t>) {
		gpu::launch(divideI32Kernel, grid, block, in, out, n);
	} else if constexpr (std::is_same_v<T, int64_t>) {
		gpu::launch(divideI64Kernel, grid, block, in, out, n);
	} else if constexpr (std::is_same_v<T, uint32_t>) {
		gpu::launch(divideU32Kernel, grid, block, in, out, n);
	} else {
		gpu::launch(divideI16Kernel, grid, block, in, out, n);
	}
}

/// Shifts, bit operations and wrap-around in narrow and wide types.
static auto integerKernel = gpu::NautilusKernelFunction {
    "integers", [](val<int32_t*> a, val<uint8_t*> bytes, val<int64_t*> out, val<uint32_t> n) {
	    auto i = gpu::globalIdx_x();
	    if (i < n) {
		    val<int32_t> x = a[i];
		    val<uint8_t> small = bytes[i];
		    val<int64_t*> o = out + i * 10u;
		    o[0] = static_cast<val<int64_t>>(x * x + val<int32_t>(17));
		    o[1] = static_cast<val<int64_t>>(x >> val<int32_t>(3));
		    o[2] = static_cast<val<int64_t>>(static_cast<val<uint32_t>>(x) >> val<uint32_t>(3u));
		    o[3] = static_cast<val<int64_t>>(x << val<int32_t>(5));
		    o[4] = static_cast<val<int64_t>>((x & val<int32_t>(0xFF)) | (x ^ val<int32_t>(0x0F0F)));
		    o[5] = static_cast<val<int64_t>>(static_cast<val<uint8_t>>(small + val<uint8_t>(uint8_t(200))));
		    o[6] = static_cast<val<int64_t>>(static_cast<val<int8_t>>(small));
		    o[7] = static_cast<val<int64_t>>(x) * static_cast<val<int64_t>>(x);
		    o[8] = static_cast<val<int64_t>>(~x);
		    o[9] = nautilus::select(x < val<int32_t>(0), static_cast<val<int64_t>>(-x), static_cast<val<int64_t>>(x));
	    }
    }};
inline void launchIntegers(val<int32_t*> a, val<uint8_t*> bytes, val<int64_t*> out, val<uint32_t> n) {
	gpu::launch(integerKernel, gpu::GridDim {(n + 15u) / 16u}, gpu::BlockDim {val<uint32_t>(16u)}, a, bytes, out, n);
}

/// The bit functions of nautilus/std/bit.h.
static auto bitsKernel = gpu::NautilusKernelFunction {
    "bits", [](val<uint32_t*> in, val<uint64_t*> wide, val<uint64_t*> out, val<uint32_t> n) {
	    auto i = gpu::globalIdx_x();
	    if (i < n) {
		    val<uint32_t> x = in[i];
		    val<uint64_t> w = wide[i];
		    val<uint64_t*> o = out + i * 7u;
		    o[0] = static_cast<val<uint64_t>>(nautilus::countl_zero(x));
		    o[1] = static_cast<val<uint64_t>>(nautilus::countr_zero(x));
		    o[2] = static_cast<val<uint64_t>>(nautilus::popcount(x));
		    o[3] = static_cast<val<uint64_t>>(nautilus::countl_zero(w));
		    o[4] = static_cast<val<uint64_t>>(nautilus::countr_zero(w));
		    o[5] = static_cast<val<uint64_t>>(nautilus::rotl(x, val<uint32_t>(9u)));
		    o[6] = nautilus::rotr(w, val<uint64_t>(uint64_t(13)));
	    }
    }};
inline void launchBits(val<uint32_t*> in, val<uint64_t*> wide, val<uint64_t*> out, val<uint32_t> n) {
	gpu::launch(bitsKernel, gpu::GridDim {val<uint32_t>(1u)}, gpu::BlockDim {val<uint32_t>(32u)}, in, wide, out, n);
}

// ---- floating point ------------------------------------------------------------------------------------------------

static auto floatKernel = gpu::NautilusKernelFunction {
    "floats", [](val<float*> in, val<float*> out, val<int32_t*> ints, val<uint32_t> n) {
	    auto i = gpu::globalIdx_x();
	    if (i < n) {
		    val<float> x = in[i];
		    val<float*> o = out + i * 6u;
		    o[0] = x * val<float>(0.1f) + val<float>(1.5f); // two roundings: no fused multiply-add
		    o[1] = x / val<float>(3.0f) - x;
		    o[2] = nautilus::sqrt(nautilus::fabs(x));
		    o[3] = nautilus::floor(x) + nautilus::ceil(x);
		    o[4] = nautilus::select(x < val<float>(0.0f), -x, x);
		    o[5] = static_cast<val<float>>(static_cast<val<int32_t>>(i) - val<int32_t>(3));
		    ints[i * 2u] = static_cast<val<int32_t>>(x);
		    ints[i * 2u + 1u] = static_cast<val<int32_t>>(x > val<float>(1.0f));
	    }
    }};
inline void launchFloats(val<float*> in, val<float*> out, val<int32_t*> ints, val<uint32_t> n) {
	gpu::launch(floatKernel, gpu::GridDim {(n + 15u) / 16u}, gpu::BlockDim {val<uint32_t>(16u)}, in, out, ints, n);
}

static auto doubleKernel =
    gpu::NautilusKernelFunction {"doubles", [](val<double*> in, val<double*> out, val<uint32_t> n) {
	                                 auto i = gpu::globalIdx_x();
	                                 if (i < n) {
		                                 val<double> x = in[i];
		                                 out[i] = nautilus::sqrt(x * x + val<double>(0.25));
	                                 }
                                 }};
inline void launchDoubles(val<double*> in, val<double*> out, val<uint32_t> n) {
	gpu::launch(doubleKernel, gpu::GridDim {val<uint32_t>(1u)}, gpu::BlockDim {val<uint32_t>(64u)}, in, out, n);
}

// ---- control flow --------------------------------------------------------------------------------------------------

/// Steps of the Collatz sequence of the thread's number, with an early exit: a loop whose length differs per thread.
static auto collatzKernel =
    gpu::NautilusKernelFunction {"collatz", [](val<uint32_t*> out, val<uint32_t> n, val<uint32_t> limit) {
	                                 auto i = gpu::globalIdx_x();
	                                 if (i >= n) {
		                                 return;
	                                 }
	                                 val<uint32_t> x = i + 1u;
	                                 val<uint32_t> steps = 0u;
	                                 while (x != 1u) {
		                                 if (steps == limit) {
			                                 out[i] = val<uint32_t>(999u);
			                                 return;
		                                 }
		                                 if ((x & 1u) == 0u) {
			                                 x = x / 2u;
		                                 } else {
			                                 x = x * 3u + 1u;
		                                 }
		                                 steps = steps + 1u;
	                                 }
	                                 out[i] = steps;
                                 }};
inline void launchCollatz(val<uint32_t*> out, val<uint32_t> n, val<uint32_t> limit) {
	gpu::launch(collatzKernel, gpu::GridDim {(n + 31u) / 32u}, gpu::BlockDim {val<uint32_t>(32u)}, out, n, limit);
}

/// Nested loops with `break` out of the inner one, `continue`, and values that swap on the back edge.
static auto nestedLoopsKernel =
    gpu::NautilusKernelFunction {"nestedLoops", [](val<uint32_t*> out, val<uint32_t> n) {
	                                 auto i = gpu::globalIdx_x();
	                                 val<uint32_t> a = i;
	                                 val<uint32_t> b = 1u;
	                                 val<uint32_t> sum = 0u;
	                                 for (val<uint32_t> row = 0u; row < n; row = row + 1u) {
		                                 if ((row + i) % 3u == 1u) {
			                                 continue;
		                                 }
		                                 for (val<uint32_t> column = 0u; column < n; column = column + 1u) {
			                                 if (column * row > i + 4u) {
				                                 break;
			                                 }
			                                 if (sum > 5000u) {
				                                 out[i] = sum;
				                                 return;
			                                 }
			                                 sum = sum + column * a + b;
		                                 }
		                                 val<uint32_t> t = a;
		                                 a = b;
		                                 b = t;
	                                 }
	                                 out[i] = sum + 100000u;
                                 }};
inline void launchNestedLoops(val<uint32_t*> out, val<uint32_t> n) {
	gpu::launch(nestedLoopsKernel, gpu::GridDim {val<uint32_t>(2u)}, gpu::BlockDim {val<uint32_t>(32u)}, out, n);
}

// ---- functions -----------------------------------------------------------------------------------------------------

static auto clampSquare = NautilusFunction {"clampSquare", [](val<uint32_t> x, val<uint32_t> limit) -> val<uint32_t> {
	                                            val<uint32_t> square = x * x;
	                                            if (square > limit) {
		                                            return limit;
	                                            }
	                                            return square;
                                            }};
/// A device function that takes and uses a pointer.
static auto sumRange =
    NautilusFunction {"sumRange", [](val<uint32_t*> data, val<uint32_t> from, val<uint32_t> to) -> val<uint32_t> {
	                      val<uint32_t> sum = 0u;
	                      for (val<uint32_t> i = from; i < to; i = i + 1u) {
		                      sum = sum + clampSquare(data[i], val<uint32_t>(50u));
	                      }
	                      return sum;
                      }};
static auto callsKernel = gpu::NautilusKernelFunction {
    "calls", [](val<uint32_t*> data, val<uint32_t*> out, val<uint32_t> n) {
	    auto i = gpu::globalIdx_x();
	    if (i < n) {
		    out[i] = sumRange(data, val<uint32_t>(0u), i) + clampSquare(i, val<uint32_t>(1000u));
	    }
    }};
inline void launchCalls(val<uint32_t*> data, val<uint32_t*> out, val<uint32_t> n) {
	gpu::launch(callsKernel, gpu::GridDim {(n + 15u) / 16u}, gpu::BlockDim {val<uint32_t>(16u)}, data, out, n);
}

// ---- synchronization -----------------------------------------------------------------------------------------------

/// Reverses the values of a block through shared memory, then sums them in thread 0.
static auto blockSumKernel = gpu::NautilusKernelFunction {
    "blockSum", [](val<uint32_t*> in, val<uint32_t*> reversed, val<uint32_t*> sums) {
	    auto values = gpu::sharedArray<uint32_t, 64>();
	    auto flags = gpu::sharedArray<uint8_t, 3>(); // makes the next array start at an aligned offset
	    auto partial = gpu::sharedArray<uint64_t, 64>();
	    auto t = gpu::threadIdx_x();
	    auto size = gpu::blockDim_x();
	    values[t] = val<uint32_t>(in[gpu::globalIdx_x()]);
	    if (t < 3u) {
		    flags[t] = val<uint8_t>(uint8_t(t == 0u ? 7 : 9));
	    }
	    gpu::syncThreads();
	    val<uint32_t> other = values[size - 1u - t];
	    reversed[gpu::globalIdx_x()] = other;
	    partial[t] = static_cast<val<uint64_t>>(other) * val<uint64_t>(uint64_t(2));
	    gpu::syncThreads();
	    if (t == 0u) {
		    val<uint64_t> sum = uint64_t(0);
		    for (val<uint32_t> i = 0u; i < size; i = i + 1u) {
			    sum = sum + partial[i];
		    }
		    val<uint8_t> flag = flags[0];
		    sums[gpu::blockIdx_x()] = static_cast<val<uint32_t>>(sum) + static_cast<val<uint32_t>>(flag);
	    }
    }};
inline void launchBlockSum(val<uint32_t*> in, val<uint32_t*> reversed, val<uint32_t*> sums, val<uint32_t> blocks) {
	gpu::launch(blockSumKernel, gpu::GridDim {blocks}, gpu::BlockDim {val<uint32_t>(64u)}, in, reversed, sums);
}

/// A histogram and every other atomic operation. `out` starts as the identity of each operation.
static auto atomicsKernel = gpu::NautilusKernelFunction {
    "atomics", [](val<uint32_t*> in, val<uint32_t*> bins, val<uint32_t*> out, val<int32_t*> minmax, val<float*> total) {
	    auto i = gpu::globalIdx_x();
	    val<uint32_t> v = in[i];
	    gpu::atomicAdd(bins + v % 8u, val<uint32_t>(1u));
	    gpu::atomicSub(out + 0u, v);
	    gpu::atomicAnd(out + 1u, v);
	    gpu::atomicOr(out + 2u, v);
	    gpu::atomicXor(out + 3u, v);
	    gpu::atomicMin(out + 4u, v);
	    gpu::atomicMax(out + 5u, v);
	    val<int32_t> negative = val<int32_t>(5) - static_cast<val<int32_t>>(v);
	    gpu::atomicMin(minmax + 0u, negative);
	    gpu::atomicMax(minmax + 1u, negative);
	    gpu::atomicAdd(total, val<float>(0.5f));
	    // exactly one thread claims the flag
	    if (gpu::atomicCompareExchange(out + 6u, val<uint32_t>(0u), val<uint32_t>(1u)) == 0u) {
		    gpu::atomicAdd(out + 7u, val<uint32_t>(1u));
	    }
	    gpu::atomicExchange(out + 8u, val<uint32_t>(77u));
    }};
inline void launchAtomics(val<uint32_t*> in, val<uint32_t*> bins, val<uint32_t*> out, val<int32_t*> minmax,
                          val<float*> total) {
	gpu::launch(atomicsKernel, gpu::GridDim {val<uint32_t>(4u)}, gpu::BlockDim {val<uint32_t>(64u)}, in, bins, out,
	            minmax, total);
}

/// 64-bit atomics, and atomics on shared memory.
static auto wideAtomicsKernel = gpu::NautilusKernelFunction {
    "wideAtomics", [](val<uint64_t*> out, val<int64_t*> signedOut) {
	    auto i = static_cast<val<uint64_t>>(gpu::globalIdx_x());
	    gpu::atomicAdd(out + 0u, i * val<uint64_t>(uint64_t(1) << 33));
	    gpu::atomicMax(out + 1u, i);
	    gpu::atomicSub(signedOut + 0u, static_cast<val<int64_t>>(i));
	    gpu::atomicMin(signedOut + 1u, val<int64_t>(int64_t(3)) - static_cast<val<int64_t>>(i));
    }};
inline void launchWideAtomics(val<uint64_t*> out, val<int64_t*> signedOut) {
	gpu::launch(wideAtomicsKernel, gpu::GridDim {val<uint32_t>(2u)}, gpu::BlockDim {val<uint32_t>(64u)}, out,
	            signedOut);
}

static auto sharedAtomicsKernel =
    gpu::NautilusKernelFunction {"sharedAtomics", [](val<uint32_t*> counts, val<float*> totals) {
	                                 auto count = gpu::sharedArray<uint32_t, 1>();
	                                 auto total = gpu::sharedArray<float, 1>();
	                                 auto t = gpu::threadIdx_x();
	                                 if (t == 0u) {
		                                 count[0] = val<uint32_t>(0u);
		                                 total[0] = val<float>(0.0f);
	                                 }
	                                 gpu::syncThreads();
	                                 gpu::atomicAdd(count, t);
	                                 gpu::atomicAdd(total, val<float>(0.25f));
	                                 gpu::syncThreads();
	                                 if (t == 0u) {
		                                 counts[gpu::blockIdx_x()] = val<uint32_t>(count[0]);
		                                 totals[gpu::blockIdx_x()] = val<float>(total[0]);
	                                 }
                                 }};
inline void launchSharedAtomics(val<uint32_t*> counts, val<float*> totals) {
	gpu::launch(sharedAtomicsKernel, gpu::GridDim {val<uint32_t>(3u)}, gpu::BlockDim {val<uint32_t>(64u)}, counts,
	            totals);
}

/// Warp operations, written for any warp size.
static auto warpKernel = gpu::NautilusKernelFunction {
    "warps", [](val<uint32_t*> out) {
	    auto i = gpu::threadIdx_x();
	    auto lane = gpu::laneIdx();
	    val<uint32_t*> o = out + i * 6u;
	    o[0] = gpu::warpShuffleXor(i, val<uint32_t>(1u));
	    o[1] = gpu::warpShuffle(i * 10u, val<uint32_t>(0u)); // the value of lane 0
	    o[2] = nautilus::select(gpu::warpAny(lane == 3u), val<uint32_t>(1u), val<uint32_t>(0u));
	    o[3] = nautilus::select(gpu::warpAll(lane < 3u), val<uint32_t>(1u), val<uint32_t>(0u));
	    o[4] = gpu::warpBallot(lane < 5u);
	    o[5] = gpu::warpSize();
    }};
inline void launchWarps(val<uint32_t*> out) {
	gpu::launch(warpKernel, gpu::GridDim {val<uint32_t>(1u)}, gpu::BlockDim {val<uint32_t>(64u)}, out);
}

// ---- launches ------------------------------------------------------------------------------------------------------

static auto incrementKernel = gpu::NautilusKernelFunction {"increment", [](val<uint32_t*> data, val<uint32_t> by) {
	                                                           auto i = gpu::globalIdx_x();
	                                                           data[i] = data[i] + by;
                                                           }};
static auto doubleValuesKernel = gpu::NautilusKernelFunction {"doubleValues", [](val<uint32_t*> data) {
	                                                              auto i = gpu::globalIdx_x();
	                                                              data[i] = data[i] * 2u;
                                                              }};
/// Two kernels in a host loop, enqueued without waiting.
inline val<uint32_t> launchPipeline(val<uint32_t*> data, val<uint32_t> blocks, val<uint32_t> rounds) {
	const gpu::BlockDim block {val<uint32_t>(32u)};
	for (val<uint32_t> r = 0u; r < rounds; r = r + 1u) {
		gpu::launchAsync(incrementKernel, gpu::GridDim {blocks}, block, data, r);
		gpu::launchAsync(doubleValuesKernel, gpu::GridDim {blocks}, block, data);
	}
	gpu::synchronize();
	return data[val<uint32_t>(0u)];
}
/// One of two kernels.
inline void launchEither(val<uint32_t*> data, val<bool> which) {
	const gpu::GridDim grid {val<uint32_t>(1u)};
	const gpu::BlockDim block {val<uint32_t>(32u)};
	if (which) {
		gpu::launch(incrementKernel, grid, block, data, val<uint32_t>(5u));
	} else {
		gpu::launch(doubleValuesKernel, grid, block, data);
	}
}
/// Host arrays that the launch copies.
inline void launchHostArrays(val<uint32_t*> a, val<uint32_t*> b, val<uint32_t*> c, val<uint32_t> n) {
	const auto bytes = static_cast<val<uint64_t>>(n) * val<uint64_t>(uint64_t(4));
	gpu::launch(vecAddBoundedKernel, gpu::GridDim {(n + 255u) / 256u}, gpu::BlockDim {val<uint32_t>(256u)},
	            gpu::hostBuffer(a, bytes), gpu::hostBuffer(b, bytes), gpu::hostBuffer(c, bytes), n);
}

// ---- the behavior --------------------------------------------------------------------------------------------------

/// What the device under test has.
struct DeviceFeatures {
	bool interleaving = true; ///< barriers, shared memory, warp operations
	bool doubles = true;
	bool wideAtomics = true;
	bool totalDivision = true; ///< interpreted mode divides as C++ does, and traps
};

template <typename T>
T expectedQuotient(T a, T b) {
	using Wide = __int128;
	return b == 0 ? T(0) : static_cast<T>(static_cast<Wide>(a) / static_cast<Wide>(b));
}
template <typename T>
T expectedRemainder(T a, T b) {
	using Wide = __int128;
	return b == 0 ? a : static_cast<T>(static_cast<Wide>(a) % static_cast<Wide>(b));
}

template <typename T>
void checkDivision(engine::NautilusEngine& engine, gpu::DeviceKind kind) {
	const T low = std::numeric_limits<T>::min(), high = std::numeric_limits<T>::max();
	const std::vector<T> interesting {
	    0, 1, 2, 7, static_cast<T>(-1), static_cast<T>(-7), low, high, static_cast<T>(high - 1)};
	std::vector<T> pairs;
	for (T a : interesting) {
		for (T b : interesting) {
			pairs.push_back(a);
			pairs.push_back(b);
		}
	}
	const auto n = static_cast<uint32_t>(pairs.size() / 2);
	Buffer<T> in(pairs.size(), kind), out(4 * n, kind);
	fill(in, pairs);
	auto f = engine.registerFunction(launchDivide<T>);
	f(in.data(), out.data(), n);
	for (uint32_t i = 0; i < n; ++i) {
		const T a = pairs[2 * i], b = pairs[2 * i + 1];
		INFO(+a << " and " << +b);
		REQUIRE(out[4 * i] == expectedQuotient(a, b));
		REQUIRE(out[4 * i + 1] == expectedRemainder(a, b));
		REQUIRE(out[4 * i + 2] == expectedQuotient(a, T(7)));
		REQUIRE(out[4 * i + 3] == expectedRemainder(a, static_cast<T>(-1)));
	}
}

inline void deviceBehaviorTest(engine::NautilusEngine& engine, gpu::DeviceKind kind,
                               const DeviceFeatures& features = {}) {
	SECTION("indices of a 3-dimensional grid") {
		constexpr uint32_t width = 12, height = 6, depth = 4;
		Buffer<uint32_t> out(width * height * depth, kind);
		std::fill_n(out.data(), out.size(), 0u);
		auto f = engine.registerFunction(launchPositions);
		f(out.data());
		for (uint32_t z = 0; z < depth; ++z) {
			for (uint32_t y = 0; y < height; ++y) {
				for (uint32_t x = 0; x < width; ++x) {
					REQUIRE(out[x + width * (y + height * z)] == x + 100 * y + 10000 * z);
				}
			}
		}
	}
	SECTION("arguments of every type") {
		Buffer<int64_t> out(8, kind);
		Buffer<float> floats(1, kind);
		auto f = engine.registerFunction(launchArguments);
		f(out.data(), true, int8_t(-5), uint8_t(250), int16_t(-3000), uint16_t(60000), floats.data(), -70000,
		  4000000000u, int64_t(-5000000000), 1.25f);
		const std::vector<int64_t> expected {-5, 250, -3000, 60000, -70000, 4000000000, -5000000000, 1};
		REQUIRE(std::vector<int64_t>(out.data(), out.data() + 8) == expected);
		REQUIRE(floats[0] == 1.25f);
	}
	if (features.totalDivision) {
		SECTION("division has a value for every operand") {
			checkDivision<int32_t>(engine, kind);
			checkDivision<int64_t>(engine, kind);
			checkDivision<uint32_t>(engine, kind);
			checkDivision<int16_t>(engine, kind);
		}
	}
	SECTION("integer arithmetic") {
		const std::vector<int32_t> values {0, 1, -1, 5, -100, 123456789, -123456789, INT32_MAX, INT32_MIN, 77, -78};
		const auto n = static_cast<uint32_t>(values.size());
		Buffer<int32_t> in(n, kind);
		Buffer<uint8_t> bytes(n, kind);
		Buffer<int64_t> out(10 * n, kind);
		fill(in, values);
		for (uint32_t i = 0; i < n; ++i) {
			bytes[i] = static_cast<uint8_t>(i * 25);
		}
		auto f = engine.registerFunction(launchIntegers);
		f(in.data(), bytes.data(), out.data(), n);
		for (uint32_t i = 0; i < n; ++i) {
			const int32_t x = values[i];
			const auto u = static_cast<uint32_t>(x);
			const std::vector<int64_t> expected {static_cast<int32_t>(u * u + 17u),
			                                     x >> 3,
			                                     u >> 3,
			                                     static_cast<int32_t>(u << 5),
			                                     (x & 0xFF) | (x ^ 0x0F0F),
			                                     static_cast<uint8_t>(bytes[i] + 200),
			                                     static_cast<int8_t>(bytes[i]),
			                                     static_cast<int64_t>(x) * x,
			                                     ~x,
			                                     x < 0 ? static_cast<int32_t>(0u - u) : x};
			INFO(x);
			REQUIRE(std::vector<int64_t>(out.data() + 10 * i, out.data() + 10 * (i + 1)) == expected);
		}
	}
	SECTION("bit functions") {
		const std::vector<uint32_t> values {0, 1, 0x80000000u, 0x00F0F000u, 0xFFFFFFFFu};
		const std::vector<uint64_t> wides {0, 1, uint64_t(1) << 63, uint64_t(0xF0F0) << 28, ~uint64_t(0)};
		Buffer<uint32_t> in(5, kind);
		Buffer<uint64_t> wide(5, kind), out(35, kind);
		fill(in, values);
		fill(wide, wides);
		auto f = engine.registerFunction(launchBits);
		f(in.data(), wide.data(), out.data(), 5u);
		for (size_t i = 0; i < 5; ++i) {
			const auto x = values[i];
			const auto w = wides[i];
			const std::vector<uint64_t> expected {static_cast<uint64_t>(std::countl_zero(x)),
			                                      static_cast<uint64_t>(std::countr_zero(x)),
			                                      static_cast<uint64_t>(std::popcount(x)),
			                                      static_cast<uint64_t>(std::countl_zero(w)),
			                                      static_cast<uint64_t>(std::countr_zero(w)),
			                                      std::rotl(x, 9),
			                                      std::rotr(w, 13)};
			INFO(x);
			REQUIRE(std::vector<uint64_t>(out.data() + 7 * i, out.data() + 7 * (i + 1)) == expected);
		}
	}
	SECTION("float arithmetic is that of the host") {
		const float inf = std::numeric_limits<float>::infinity();
		const std::vector<float> values {0.0f, 1.0f, -1.5f, 3.3f, 1e10f, -1e10f, 0.7f, 1234.567f, inf, -inf, NAN, 2.0f};
		const auto n = static_cast<uint32_t>(values.size());
		Buffer<float> in(n, kind), out(6 * n, kind);
		Buffer<int32_t> ints(2 * n, kind);
		fill(in, values);
		auto f = engine.registerFunction(launchFloats);
		f(in.data(), out.data(), ints.data(), n);
		auto same = [](float a, float b) {
			return (std::isnan(a) && std::isnan(b)) || a == b;
		};
		for (uint32_t i = 0; i < n; ++i) {
			const float x = values[i];
			const volatile float product = x * 0.1f, quotient = x / 3.0f; // rounded on their own
			INFO(x);
			REQUIRE(same(out[6 * i], product + 1.5f));
			REQUIRE(same(out[6 * i + 1], quotient - x));
			REQUIRE(same(out[6 * i + 2], std::sqrt(std::fabs(x))));
			REQUIRE(same(out[6 * i + 3], std::floor(x) + std::ceil(x)));
			REQUIRE(same(out[6 * i + 4], x < 0 ? -x : x));
			REQUIRE(out[6 * i + 5] == static_cast<float>(static_cast<int>(i) - 3));
			const int32_t truncated = std::isnan(x)  ? 0
			                          : x >= 0x1p31f ? INT32_MAX
			                          : x < -0x1p31f ? INT32_MIN
			                                         : static_cast<int32_t>(x);
			if (std::isfinite(x) && std::fabs(x) < 0x1p31f) {
				REQUIRE(ints[2 * i] == truncated);
			}
			REQUIRE(ints[2 * i + 1] == (x > 1.0f ? 1 : 0));
		}
	}
	if (features.doubles) {
		SECTION("double arithmetic") {
			Buffer<double> in(64, kind), out(64, kind);
			for (size_t i = 0; i < 64; ++i) {
				in[i] = static_cast<double>(i) * 1.7;
			}
			auto f = engine.registerFunction(launchDoubles);
			f(in.data(), out.data(), 64u);
			for (size_t i = 0; i < 64; ++i) {
				const volatile double square = in[i] * in[i];
				REQUIRE(out[i] == std::sqrt(square + 0.25));
			}
		}
	}
	SECTION("loops of different length with an early return") {
		Buffer<uint32_t> out(100, kind);
		auto f = engine.registerFunction(launchCollatz);
		f(out.data(), 100u, 100u);
		for (uint32_t i = 0; i < 100; ++i) {
			uint32_t steps = 0;
			for (uint32_t x = i + 1; x != 1 && steps < 101; ++steps) {
				x = x % 2 == 0 ? x / 2 : 3 * x + 1;
			}
			INFO(i);
			REQUIRE(out[i] == (steps > 100 ? 999u : steps));
		}
	}
	SECTION("nested loops with break, continue and return") {
		Buffer<uint32_t> out(64, kind);
		auto f = engine.registerFunction(launchNestedLoops);
		f(out.data(), 9u);
		for (uint32_t i = 0; i < 64; ++i) {
			const uint32_t expected = [i] {
				uint32_t a = i, b = 1, sum = 0;
				for (uint32_t row = 0; row < 9; ++row) {
					if ((row + i) % 3 == 1) {
						continue;
					}
					for (uint32_t column = 0; column < 9; ++column) {
						if (column * row > i + 4) {
							break;
						}
						if (sum > 5000) {
							return sum;
						}
						sum += column * a + b;
					}
					std::swap(a, b);
				}
				return sum + 100000;
			}();
			INFO(i);
			REQUIRE(out[i] == expected);
		}
	}
	SECTION("device functions") {
		Buffer<uint32_t> data(40, kind), out(40, kind);
		std::iota(data.data(), data.data() + 40, 0u);
		auto f = engine.registerFunction(launchCalls);
		f(data.data(), out.data(), 40u);
		uint32_t sum = 0;
		for (uint32_t i = 0; i < 40; ++i) {
			REQUIRE(out[i] == sum + std::min(i * i, 1000u));
			sum += std::min(i * i, 50u);
		}
	}
	SECTION("atomic operations") {
		constexpr uint32_t n = 256;
		Buffer<uint32_t> in(n, kind), bins(8, kind), out(9, kind);
		Buffer<int32_t> minmax(2, kind);
		Buffer<float> total(1, kind);
		std::vector<uint32_t> values(n);
		for (uint32_t i = 0; i < n; ++i) {
			values[i] = (i * 2654435761u) >> 8 | 0x10u;
		}
		fill(in, values);
		fill(bins, std::vector<uint32_t>(8, 0u));
		fill(out, std::vector<uint32_t> {0, ~0u, 0, 0, ~0u, 0, 0, 0, 0});
		fill(minmax, std::vector<int32_t> {INT32_MAX, INT32_MIN});
		total[0] = 0;
		auto f = engine.registerFunction(launchAtomics);
		f(in.data(), bins.data(), out.data(), minmax.data(), total.data());
		std::vector<uint32_t> expectedBins(8, 0);
		std::vector<uint32_t> expected {0, ~0u, 0, 0, ~0u, 0, 1, 1, 77};
		for (auto v : values) {
			++expectedBins[v % 8];
			expected[0] -= v;
			expected[1] &= v;
			expected[2] |= v;
			expected[3] ^= v;
			expected[4] = std::min(expected[4], v);
			expected[5] = std::max(expected[5], v);
		}
		REQUIRE(std::vector<uint32_t>(bins.data(), bins.data() + 8) == expectedBins);
		REQUIRE(std::vector<uint32_t>(out.data(), out.data() + 9) == expected);
		REQUIRE(minmax[0] == 5 - static_cast<int32_t>(expected[5]));
		REQUIRE(minmax[1] == 5 - static_cast<int32_t>(expected[4]));
		REQUIRE(total[0] == n * 0.5f);
	}
	if (features.wideAtomics) {
		SECTION("64-bit atomic operations") {
			Buffer<uint64_t> out(2, kind);
			Buffer<int64_t> signedOut(2, kind);
			fill(out, std::vector<uint64_t> {0, 0});
			fill(signedOut, std::vector<int64_t> {0, 100});
			auto f = engine.registerFunction(launchWideAtomics);
			f(out.data(), signedOut.data());
			REQUIRE(out[0] == (uint64_t(127 * 128 / 2) << 33));
			REQUIRE(out[1] == 127);
			REQUIRE(signedOut[0] == -127 * 128 / 2);
			REQUIRE(signedOut[1] == 3 - 127);
		}
	}
	if (features.interleaving) {
		SECTION("barriers and shared memory") {
			constexpr uint32_t blocks = 5;
			Buffer<uint32_t> in(64 * blocks, kind), reversed(64 * blocks, kind), sums(blocks, kind);
			std::iota(in.data(), in.data() + in.size(), 1000u);
			auto f = engine.registerFunction(launchBlockSum);
			f(in.data(), reversed.data(), sums.data(), blocks);
			for (uint32_t b = 0; b < blocks; ++b) {
				uint32_t sum = 0;
				for (uint32_t t = 0; t < 64; ++t) {
					REQUIRE(reversed[64 * b + t] == in[64 * b + 63 - t]);
					sum += in[64 * b + t];
				}
				REQUIRE(sums[b] == 2 * sum + 7);
			}
		}
		SECTION("atomic operations on shared memory") {
			Buffer<uint32_t> counts(3, kind);
			Buffer<float> totals(3, kind);
			auto f = engine.registerFunction(launchSharedAtomics);
			f(counts.data(), totals.data());
			for (size_t b = 0; b < 3; ++b) {
				REQUIRE(counts[b] == 63 * 64 / 2);
				REQUIRE(totals[b] == 16.0f);
			}
		}
		SECTION("warp operations") {
			Buffer<uint32_t> out(64 * 6, kind);
			auto f = engine.registerFunction(launchWarps);
			f(out.data());
			const uint32_t warp = out[5];
			REQUIRE((warp >= 8 && warp <= 64));
			for (uint32_t i = 0; i < 64; ++i) {
				INFO(i);
				REQUIRE(out[6 * i] == (i ^ 1));
				REQUIRE(out[6 * i + 1] == i / warp * warp * 10);
				REQUIRE(out[6 * i + 2] == 1);
				REQUIRE(out[6 * i + 3] == 0);
				REQUIRE(out[6 * i + 4] == 0x1F);
				REQUIRE(out[6 * i + 5] == warp);
			}
		}
	}
	SECTION("asynchronous launches run in order") {
		Buffer<uint32_t> data(128, kind);
		std::iota(data.data(), data.data() + 128, 0u);
		auto f = engine.registerFunction(launchPipeline);
		const uint32_t first = f(data.data(), 4u, 6u);
		for (uint32_t i = 0; i < 128; ++i) {
			uint32_t x = i;
			for (uint32_t r = 0; r < 6; ++r) {
				x = (x + r) * 2;
			}
			REQUIRE(data[i] == x);
		}
		REQUIRE(first == data[0]);
	}
	SECTION("one of two kernels") {
		Buffer<uint32_t> data(32, kind);
		std::fill_n(data.data(), 32, 10u);
		auto f = engine.registerFunction(launchEither);
		f(data.data(), true);
		REQUIRE(data[31] == 15);
		f(data.data(), false);
		REQUIRE(data[0] == 30);
	}
	SECTION("an empty grid runs nothing") {
		Buffer<uint32_t> data(32, kind);
		std::fill_n(data.data(), 32, 10u);
		auto f = engine.registerFunction(launchPipeline);
		REQUIRE(f(data.data(), 0u, 3u) == 10);
	}
	SECTION("host arrays") {
		// more than the 4 KiB that the 0.3 Metal backend copied
		constexpr uint32_t n = 5000;
		std::vector<uint32_t> a(n), b(n), c(n, 0);
		for (uint32_t i = 0; i < n; ++i) {
			a[i] = i;
			b[i] = 3 * i;
		}
		auto f = engine.registerFunction(launchHostArrays);
		f(a.data(), b.data(), c.data(), n);
		for (uint32_t i = 0; i < n; ++i) {
			REQUIRE(c[i] == 4 * i);
		}
		// the arguments may be one array
		f(a.data(), a.data(), a.data(), n);
		REQUIRE(a[n - 1] == 2 * (n - 1));
	}
}

} // namespace nautilus::engine
