#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/common/FiberState.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include <cassert>
#include <utility>

namespace nautilus::compiler {
namespace {

thread_local ExceptionFrame* tlsExceptionFrame = nullptr;
thread_local FiberState* tlsFiber = nullptr;
/// The innermost frame of the thread's own stack while a fiber runs.
thread_local ExceptionFrame* tlsThreadFrame = nullptr;
thread_local std::optional<std::string> tlsRaisedError;

void checkRaised() {
	if (auto message = takeRaisedError()) {
		throw RaisedError(std::move(*message));
	}
}

/// An intrinsic, so that a module that calls it can be saved and loaded without a namer. It is registered here and not
/// with the other intrinsics of the core, which live in a library without the exception transport.
[[maybe_unused]] const auto checkRaisedIntrinsic =
    ext::registerIntrinsicFor("core.check_raised", &checkRaised, 0, ext::Owner::Core);

} // namespace

FiberState* FiberState::current() noexcept {
	return tlsFiber;
}

void FiberState::switchTo(FiberState* next) noexcept {
	(tlsFiber != nullptr ? tlsFiber->exceptionFrame_ : tlsThreadFrame) = tlsExceptionFrame;
	tlsFiber = next;
	tlsExceptionFrame = next != nullptr ? next->exceptionFrame_ : tlsThreadFrame;
}

ExceptionFrame* currentExceptionFrame() {
	return tlsExceptionFrame;
}

void pushExceptionFrame(ExceptionFrame* frame) {
	frame->parent = tlsExceptionFrame;
	tlsExceptionFrame = frame;
}

void popExceptionFrame() {
	if (tlsExceptionFrame) {
		tlsExceptionFrame = tlsExceptionFrame->parent;
	}
}

void popExceptionFrame(ExceptionFrame* frame) {
	// Normally `frame` is the top of the stack. If it is not, an inner frame
	// leaked (its owner was skipped by an exception); those frames are dead
	// stack objects, so unwind past them rather than leaving the stack pointing
	// at destroyed memory.
	assert(tlsExceptionFrame == frame && "unbalanced ExceptionFrame push/pop");
	tlsExceptionFrame = frame->parent;
}

bool captureCurrentException() noexcept {
	auto* frame = currentExceptionFrame();
	if (frame == nullptr) {
		return false;
	}
	if (!frame->pending) {
		frame->pending = std::current_exception();
	}
	return true;
}

void raiseError(std::string message) {
	if (!tlsRaisedError) {
		tlsRaisedError = std::move(message);
	}
}

std::optional<std::string> takeRaisedError() {
	return std::exchange(tlsRaisedError, std::nullopt);
}

bool hasPendingException() {
	auto* frame = currentExceptionFrame();
	return frame != nullptr && frame->pending != nullptr;
}

} // namespace nautilus::compiler
