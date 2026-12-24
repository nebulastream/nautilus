#include "runtime/Emulator.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/common/FiberState.hpp"
#include "runtime/Fiber.hpp"
#include "runtime/HostArrays.hpp"
#include "runtime/Statistics.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <exception>
#include <new>
#include <utility>

namespace nautilus::gpu::runtime {

namespace {

/// Enough for a kernel, the runtime functions it calls and a sanitizer's frames; only touched pages are committed.
constexpr size_t FIBER_STACK_BYTES = 256 * 1024;
constexpr uint32_t MAX_THREADS_PER_BLOCK = 1024;

enum class Wait : uint8_t { None, Barrier, Warp, Done };

/// One GPU thread that can wait for others.
struct GpuThread {
	GpuThread() : fiber(FIBER_STACK_BYTES) {
	}
	Fiber fiber;
	compiler::FiberState state;
	ThreadPosition position;
	Wait wait = Wait::None;
	WarpOp warpOp {};
	uint64_t warpValue = 0; ///< what the thread passed; after the exchange, what it gets
	uint32_t warpOperand = 0;
	uint32_t sharedCalls = 0; ///< calls of sharedMemory without an assigned offset so far
};

struct AlignedBytes {
	explicit AlignedBytes(size_t bytes)
	    : data(static_cast<std::byte*>(::operator new(std::max<size_t>(bytes, 1), std::align_val_t {64}))),
	      size(bytes) {
	}
	~AlignedBytes() {
		::operator delete(data, std::align_val_t {64});
	}
	AlignedBytes(AlignedBytes&& other) noexcept : data(std::exchange(other.data, nullptr)), size(other.size) {
	}
	AlignedBytes& operator=(AlignedBytes&& other) noexcept {
		std::swap(data, other.data);
		std::swap(size, other.size);
		return *this;
	}
	/// Shared memory starts uninitialized; a pattern shows a kernel that relies on zeros.
	void scramble() {
		std::memset(data, 0xCD, size);
	}
	std::byte* data;
	size_t size;
};

/// The block that runs on this OS thread.
struct Block {
	const std::function<void()>* body = nullptr;
	std::exception_ptr error;
	AlignedBytes* shared = nullptr;
	/// Interpreted mode has no pass that lays shared memory out: the n-th request of every thread is allocation n.
	std::vector<AlignedBytes> requested;
};

/// The fibers of an OS thread, reused by its later launches.
struct ThreadPool {
	std::vector<std::unique_ptr<GpuThread>> threads;
	bool running = false;
};

thread_local ThreadPool pool;
thread_local Block* currentBlock = nullptr;
thread_local GpuThread* currentThread = nullptr;
constexpr ThreadPosition OUTSIDE {};
/// `threadIdx` and its siblings are the hottest calls of a kernel on the host: one load of a thread-local pointer.
thread_local const ThreadPosition* currentPosition = &OUTSIDE;

/// Generated code raises an exception natively or into the innermost frame of the thread, depending on its backend.
void runBody(const std::function<void()>& body) {
	compiler::ExceptionFrameScope frame(true);
	body();
	if (frame.pending()) {
		std::rethrow_exception(frame.pending());
	}
}

void threadMain(void* context) noexcept {
	auto& thread = *static_cast<GpuThread*>(context);
	try {
		runBody(*currentBlock->body);
	} catch (...) {
		if (!currentBlock->error) {
			currentBlock->error = std::current_exception();
		}
	}
	thread.wait = Wait::Done;
}

void waitFor(GpuThread& thread, Wait reason) {
	thread.wait = reason;
	thread.fiber.suspend();
}

void resume(GpuThread& thread) {
	thread.wait = Wait::None;
	currentThread = &thread;
	currentPosition = &thread.position;
	compiler::FiberState::switchTo(&thread.state);
	thread.fiber.resume();
	compiler::FiberState::switchTo(nullptr);
	currentPosition = &OUTSIDE;
	currentThread = nullptr;
}

std::string text(const Dim3& d) {
	return "(" + std::to_string(d.x) + ", " + std::to_string(d.y) + ", " + std::to_string(d.z) + ")";
}

[[noreturn]] void divergent(const std::string& kernel, const char* what, const GpuThread& waiting,
                            const GpuThread& other) {
	throw GPUException("kernel '" + kernel + "': divergent " + what + " in block " + text(waiting.position.block) +
	                   ": thread " + text(waiting.position.thread) + " waits, but thread " +
	                   text(other.position.thread) +
	                   (other.wait == Wait::Done ? " has returned" : " waits for something else") +
	                   ". A GPU leaves this undefined or hangs");
}

/// Exchanges the values of a warp whose threads all wait for the same operation.
void exchange(const std::string& kernel, std::unique_ptr<GpuThread>* lanes, uint32_t count) {
	const auto op = lanes[0]->warpOp;
	uint64_t values[WARP_SIZE];
	uint32_t ballot = 0;
	for (uint32_t i = 0; i < count; ++i) {
		if (lanes[i]->wait != Wait::Warp || lanes[i]->warpOp != op) {
			const auto& waiting = lanes[i]->wait == Wait::Warp ? *lanes[i] : *lanes[0];
			divergent(kernel, "warp operation", waiting, &waiting == lanes[i].get() ? *lanes[0] : *lanes[i]);
		}
		values[i] = lanes[i]->warpValue;
		ballot |= static_cast<uint32_t>(values[i] & 1) << i;
	}
	const uint32_t full = count == 32 ? 0xFFFFFFFFu : (1u << count) - 1;
	for (uint32_t i = 0; i < count; ++i) {
		auto& lane = *lanes[i];
		switch (op) {
		case WarpOp::Shuffle:
		case WarpOp::ShuffleXor: {
			const auto source = (op == WarpOp::Shuffle ? lane.warpOperand : i ^ lane.warpOperand) % WARP_SIZE;
			if (source >= count) {
				throw GPUException("kernel '" + kernel + "': thread " + text(lane.position.thread) + " reads lane " +
				                   std::to_string(source) + " of a warp of " + std::to_string(count) +
				                   " threads, which a GPU leaves undefined");
			}
			lane.warpValue = values[source];
			break;
		}
		case WarpOp::Any:
			lane.warpValue = ballot != 0;
			break;
		case WarpOp::All:
			lane.warpValue = ballot == full;
			break;
		case WarpOp::Ballot:
			lane.warpValue = ballot;
			break;
		}
		lane.wait = Wait::None;
	}
}

/// Runs the fibers of a block until all of them returned.
void runBlock(const std::string& kernel, uint32_t count) {
	auto* threads = pool.threads.data();
	for (;;) {
		uint32_t atBarrier = 0, done = 0;
		bool warps = false;
		for (uint32_t i = 0; i < count; ++i) {
			auto& thread = *threads[i];
			if (thread.wait == Wait::None) {
				resume(thread);
				if (currentBlock->error) {
					std::rethrow_exception(currentBlock->error);
				}
			}
			atBarrier += thread.wait == Wait::Barrier;
			done += thread.wait == Wait::Done;
			warps |= thread.wait == Wait::Warp;
		}
		if (done == count) {
			return;
		}
		if (warps) {
			for (uint32_t first = 0; first < count; first += WARP_SIZE) {
				const auto lanes = std::min(WARP_SIZE, count - first);
				if (std::any_of(threads + first, threads + first + lanes,
				                [](const auto& t) { return t->wait == Wait::Warp; })) {
					exchange(kernel, threads + first, lanes);
				}
			}
			continue;
		}
		if (atBarrier != count) {
			const auto waiting =
			    std::find_if(threads, threads + count, [](const auto& t) { return t->wait == Wait::Barrier; });
			const auto other =
			    std::find_if(threads, threads + count, [](const auto& t) { return t->wait == Wait::Done; });
			divergent(kernel, "barrier", **waiting, **other);
		}
		for (uint32_t i = 0; i < count; ++i) {
			threads[i]->wait = Wait::None;
		}
	}
}

/// Calls `f(position)` for every thread of block `b` in order.
template <class F>
void forEachThread(const Dim3& grid, const Dim3& block, const Dim3& b, F&& f) {
	ThreadPosition p;
	p.block = b;
	p.blockDim = block;
	p.gridDim = grid;
	p.warpSize = WARP_SIZE;
	uint32_t index = 0;
	for (uint32_t z = 0; z < block.z; ++z) {
		for (uint32_t y = 0; y < block.y; ++y) {
			for (uint32_t x = 0; x < block.x; ++x) {
				p.thread = {x, y, z};
				p.lane = index % WARP_SIZE;
				f(index++, p);
			}
		}
	}
}

struct BlockScope {
	explicit BlockScope(Block& block) {
		currentBlock = &block;
		pool.running = true;
	}
	~BlockScope() {
		currentBlock = nullptr;
		currentPosition = &OUTSIDE;
		pool.running = false;
	}
};

} // namespace

void runGrid(const std::string& kernel, const Dim3& grid, const Dim3& block, uint32_t sharedBytes, bool interleave,
             const std::function<void()>& thread) {
	if (pool.running) {
		throw GPUException("kernel '" + kernel + "' was launched from a kernel; only host code can launch");
	}
	Block state;
	state.body = &thread;
	AlignedBytes shared(sharedBytes);
	state.shared = &shared;
	BlockScope scope(state);
	const auto count = static_cast<uint32_t>(block.count());
	if (interleave) {
		while (pool.threads.size() < count) {
			pool.threads.push_back(std::make_unique<GpuThread>());
		}
	}
	for (uint32_t z = 0; z < grid.z; ++z) {
		for (uint32_t y = 0; y < grid.y; ++y) {
			for (uint32_t x = 0; x < grid.x; ++x) {
				const Dim3 b {x, y, z};
				if (!interleave) {
					forEachThread(grid, block, b, [&](uint32_t, const ThreadPosition& p) {
						currentPosition = &p;
						runBody(thread);
					});
					continue;
				}
				shared.scramble();
				for (auto& r : state.requested) {
					r.scramble();
				}
				forEachThread(grid, block, b, [&](uint32_t i, const ThreadPosition& p) {
					auto& t = *pool.threads[i];
					t.position = p;
					t.wait = Wait::None;
					t.sharedCalls = 0;
					t.fiber.start(threadMain, &t);
				});
				try {
					runBlock(kernel, count);
				} catch (...) {
					// the other threads of the block are suspended in the kernel and never continue
					pool.threads.clear();
					throw;
				}
			}
		}
	}
}

const ThreadPosition& position() noexcept {
	return *currentPosition;
}

void barrier() noexcept {
	if (currentThread != nullptr) {
		waitFor(*currentThread, Wait::Barrier);
	}
}

void* sharedMemory(uint32_t bytes, uint32_t, uint32_t offset) noexcept {
	auto* block = currentBlock;
	if (block == nullptr) {
		// Outside a launch the caller is a block of one thread, but nothing says when that block ends: an allocation
		// lives until the thread has made this many later ones.
		constexpr size_t kept = 64;
		thread_local std::vector<AlignedBytes> outside;
		if (outside.size() == kept) {
			outside.erase(outside.begin());
		}
		outside.emplace_back(bytes);
		return outside.back().data;
	}
	if (offset != UINT32_MAX) {
		return block->shared->data + offset;
	}
	const auto n = currentThread != nullptr ? currentThread->sharedCalls++ : 0;
	if (n >= block->requested.size()) {
		block->requested.emplace_back(bytes);
		block->requested.back().scramble();
	}
	return block->requested[n].data;
}

uint64_t warpExchange(WarpOp op, uint64_t value, uint32_t operand) noexcept {
	auto* thread = currentThread;
	if (thread == nullptr) {
		return value; // a warp of one lane
	}
	thread->warpOp = op;
	thread->warpValue = value;
	thread->warpOperand = operand;
	waitFor(*thread, Wait::Warp);
	return thread->warpValue;
}

namespace {

/// The `cpu` and `emulator` devices: the host backend compiles the kernels, launches run on the calling thread, and
/// device memory is host memory.
class HostDevice final : public Device {
public:
	explicit HostDevice(DeviceKind kind) : kind_(kind) {
	}
	DeviceInfo info() const override {
		DeviceInfo info;
		info.kind = kind_;
		info.name = kind_ == DeviceKind::Cpu ? "host" : "host, emulating a GPU";
		info.maxThreadsPerBlock = kind_ == DeviceKind::Cpu ? UINT32_MAX : MAX_THREADS_PER_BLOCK;
		info.maxSharedBytes = 1u << 20;
		return info;
	}
	std::string toolchain() const override {
		return "host";
	}
	std::shared_ptr<DeviceModule> load(const DeviceSource& source) override {
		auto module = std::make_shared<DeviceModule>();
		for (const auto& entry : source.kernels) {
			auto kernel = std::make_unique<Kernel>(entry.kernel);
			kernel->device = this;
			kernel->kind = kind_;
			// a kernel that runs thread by thread needs no fibers, so its block can be as large as it likes
			kernel->maxThreadsPerBlock = kernel->interleaves ? MAX_THREADS_PER_BLOCK : 0;
			module->kernels.push_back(std::move(kernel));
		}
		return module;
	}
	void launch(const Launch& l) override {
		if (l.hostEntry == nullptr) {
			throw GPUException("kernel '" + l.kernel->name + "' has no host entry");
		}
		if (kind_ == DeviceKind::Emulator) {
			// A device does not see what a `copyOut` array holds. Neither may a kernel in a test.
			const auto declared = resolvePointers(l, [](const void* p) { return declaredHostArray(p).bytes() == 0; });
			for (const auto& array : declared.arrays) {
				if (!array.copyIn) {
					std::memset(reinterpret_cast<void*>(array.begin), 0xA5, array.bytes());
				}
			}
		}
		const auto start = std::chrono::steady_clock::now();
		runGrid(l.kernel->name, l.grid, l.block, l.kernel->sharedBytes, l.kernel->interleaves,
		        [&]() NAUTILUS_NO_SANITIZE_FUNCTION { l.hostEntry(l.argv); });
		if (l.kernel->timed) {
			recordKernelTime(std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
		}
	}
	void synchronize() override {
	}
	void* allocate(size_t bytes, bool) override {
		return ::operator new(bytes, std::align_val_t {64});
	}
	void release(void* pointer, bool) noexcept override {
		::operator delete(pointer, std::align_val_t {64});
	}
	void copyToDevice(void* target, const void* source, size_t bytes) override {
		std::memcpy(target, source, bytes);
	}
	void copyToHost(void* target, const void* source, size_t bytes) override {
		std::memcpy(target, source, bytes);
	}

private:
	DeviceKind kind_;
};

} // namespace

std::unique_ptr<Device> makeHostDevice(DeviceKind kind) {
	return std::make_unique<HostDevice>(kind);
}

} // namespace nautilus::gpu::runtime
