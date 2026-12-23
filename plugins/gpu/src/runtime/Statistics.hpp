#pragma once

#include "nautilus/gpu/runtime.hpp"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>

namespace nautilus::gpu::runtime {

/// Counters of the process (`gpu::statistics()`).
struct Counters {
	std::atomic<uint64_t> launches {0};
	std::atomic<uint64_t> launchNanoseconds {0};
	std::atomic<uint64_t> kernelNanoseconds {0};
	std::atomic<uint64_t> timedLaunches {0};
	std::atomic<uint64_t> deviceCompiles {0};
	std::atomic<uint64_t> deviceCompileHits {0};
};
Counters& counters();

/// Counts the time a device spent in a kernel of `Kernel::timed`, once it is known.
inline void recordKernelTime(double seconds) {
	counters().timedLaunches.fetch_add(1, std::memory_order_relaxed);
	counters().kernelNanoseconds.fetch_add(static_cast<uint64_t>(std::max(seconds, 0.0) * 1e9),
	                                       std::memory_order_relaxed);
}

/// Counts a launch and the time the launching thread spent in it.
class LaunchTimer {
public:
	LaunchTimer() : start_(std::chrono::steady_clock::now()) {
	}
	~LaunchTimer() {
		const auto elapsed = std::chrono::steady_clock::now() - start_;
		counters().launches.fetch_add(1, std::memory_order_relaxed);
		counters().launchNanoseconds.fetch_add(
		    static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(elapsed).count()),
		    std::memory_order_relaxed);
	}
	LaunchTimer(const LaunchTimer&) = delete;
	LaunchTimer& operator=(const LaunchTimer&) = delete;

private:
	std::chrono::steady_clock::time_point start_;
};

} // namespace nautilus::gpu::runtime
