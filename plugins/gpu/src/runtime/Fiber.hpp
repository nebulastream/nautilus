#pragma once

#include <cstddef>

namespace nautilus::gpu::runtime {

/// A stack that code can be suspended on: the emulator runs each GPU thread on one and switches at barriers and warp
/// operations. A fiber belongs to the thread that made it. The switch saves the callee-saved registers and nothing
/// else, so that a barrier of a block costs one call per thread.
class Fiber {
public:
	/// `stackBytes` of stack, committed as they are touched, below a guard page.
	explicit Fiber(size_t stackBytes);
	/// A suspended fiber may be destroyed; the objects on its stack are not.
	~Fiber();
	Fiber(const Fiber&) = delete;
	Fiber& operator=(const Fiber&) = delete;

	/// Sets the function that the next `resume` calls on the fiber's stack. It must not throw. The fiber must be new or
	/// have finished the previous one.
	void start(void (*entry)(void* context) noexcept, void* context);
	/// Runs the fiber until it suspends or its function returns. Called on the thread's own stack.
	void resume();
	/// Returns to the caller of `resume`. Called on the fiber.
	void suspend();

private:
	static void run() noexcept;
	void switchOut(bool finished) noexcept;

	void* mapping_ = nullptr;
	size_t mappingBytes_ = 0;
	void* stack_ = nullptr;
	size_t stackBytes_ = 0;
	void* fiberSp_ = nullptr;
	void* callerSp_ = nullptr;
	void (*entry_)(void*) noexcept = nullptr;
	void* context_ = nullptr;
	// the sanitizers keep a shadow of the running stack and must be told about a switch
	[[maybe_unused]] void* fakeStack_ = nullptr;
	[[maybe_unused]] void* callerFakeStack_ = nullptr;
	[[maybe_unused]] const void* callerStack_ = nullptr;
	[[maybe_unused]] size_t callerStackBytes_ = 0;
	[[maybe_unused]] void* tsanFiber_ = nullptr;
	[[maybe_unused]] void* tsanCaller_ = nullptr;
};

} // namespace nautilus::gpu::runtime
