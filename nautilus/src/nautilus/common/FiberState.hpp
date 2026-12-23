#pragma once

#include <memory>

namespace nautilus::compiler {

struct ExceptionFrame;

/// The thread-local state that generated code keeps per stack of calls: the innermost exception frame and the context
/// of the tbc interpreter. A runtime that runs generated code on stacks of its own and switches between them on one
/// thread (the fibers of the GPU plugin's emulator) gives each of them a `FiberState`, because frames of interleaved
/// stacks must not share one bump stack.
class FiberState {
public:
	FiberState() = default;
	FiberState(const FiberState&) = delete;
	FiberState& operator=(const FiberState&) = delete;

	/// The state of the fiber that runs on this thread; null on the thread's own stack.
	static FiberState* current() noexcept {
		return current_;
	}

	/// Makes `next` the state of this thread (null: the thread's own stack). The caller switches the machine stack
	/// right after.
	static void switchTo(FiberState* next) noexcept;

	/// The context of the tbc interpreter for this fiber, made by the backend on first use. It is kept when the fiber
	/// is used again.
	std::shared_ptr<void> interpreterContext;

private:
	/// Defined here, so that the check on every entry into interpreted code is one load.
	static inline thread_local constinit FiberState* current_ = nullptr;
	ExceptionFrame* exceptionFrame_ = nullptr;
};

} // namespace nautilus::compiler
