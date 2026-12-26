#pragma once

#include <cassert>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <utility>

namespace nautilus::compiler {

struct ExceptionFrame {
	std::exception_ptr pending;
	ExceptionFrame* parent = nullptr;
};

ExceptionFrame* currentExceptionFrame();
void pushExceptionFrame(ExceptionFrame* frame);
void popExceptionFrame();
/// Pops back to @p frame's parent. Unlike the argument-less overload this
/// cannot leave the thread-local stack pointing into a destroyed frame when
/// pushes and pops got out of balance.
void popExceptionFrame(ExceptionFrame* frame);
bool hasPendingException();

/// Stores the in-flight exception (i.e. the one currently being handled) in
/// the innermost frame, if there is one and it is still empty.
///
/// Returns false when there is no frame to store it in. Callers running in a
/// frame that can unwind must then rethrow rather than drop the exception;
/// callers that cannot unwind (the capture thunk below, invoked from
/// generated code without unwind tables) have no such option.
[[nodiscard]] bool captureCurrentException() noexcept;

/// The error of native code that cannot throw, such as C or Rust. It is recorded for the thread and thrown by the
/// intrinsic `core.check_raised`, which compiled code calls after the native function. The first of several is kept.
class RaisedError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};
void raiseError(std::string message);
/// Takes the recorded error, if there is one.
std::optional<std::string> takeRaisedError();

/// RAII owner of an ExceptionFrame: pushes on construction and pops on
/// destruction, so an exception escaping the guarded call cannot leave the
/// thread-local stack pointing at a destroyed frame.
class ExceptionFrameScope {
public:
	explicit ExceptionFrameScope(bool enabled) : enabled_(enabled) {
		if (enabled_) {
			pushExceptionFrame(&frame_);
		}
	}

	~ExceptionFrameScope() {
		if (enabled_) {
			popExceptionFrame(&frame_);
		}
	}

	ExceptionFrameScope(const ExceptionFrameScope&) = delete;
	ExceptionFrameScope& operator=(const ExceptionFrameScope&) = delete;

	/// The exception captured during the guarded call, or null.
	[[nodiscard]] const std::exception_ptr& pending() const {
		return frame_.pending;
	}

private:
	ExceptionFrame frame_;
	bool enabled_;
};

namespace details {
template <typename T>
struct GeneratedCodeArgument {
	using type = T;
};
template <typename T>
    requires std::is_enum_v<T>
struct GeneratedCodeArgument<T> {
	using type = std::underlying_type_t<T>;
};
} // namespace details

/// The type as which an argument of type T is passed to generated code: an enum as its underlying type. Generated code
/// relies on its caller to extend a narrow integer where the ABI has the caller do so, and GCC does not extend one of a
/// scoped enum type: `enum class E : int8_t { A = -1 }` arrived as 255.
template <typename T>
using generated_code_argument_t = typename details::GeneratedCodeArgument<T>::type;

/// The counterpart of `captureThrowingCall` for a caller that unwinds natively (MLIR code) and calls a function of
/// another module (13-nir-spec.md §4.4.2). The callee may be code that throws natively or code that captures its
/// exceptions into the frame of the thread, and the caller cannot know which, because the callee's module can be
/// promoted to the other kind. This is a real C++ frame: it pushes an exception frame for a capturing callee to write
/// to, and rethrows what ends up in it, so the caller only ever sees a native exception.
template <typename R, typename... Args>
R callInExceptionFrame(R (*target)(Args...), Args... args) {
	auto* generated = reinterpret_cast<R (*)(generated_code_argument_t<Args>...)>(target);
	ExceptionFrameScope scope(true);
	if constexpr (std::is_void_v<R>) {
		generated(static_cast<generated_code_argument_t<Args>>(args)...);
		if (scope.pending()) {
			std::rethrow_exception(scope.pending());
		}
	} else {
		R result = generated(static_cast<generated_code_argument_t<Args>>(args)...);
		if (scope.pending()) {
			std::rethrow_exception(scope.pending());
		}
		return result;
	}
}

template <typename R, typename... Args>
R captureThrowingCall(R (*target)(Args...), Args... args) noexcept {
	// This thunk is invoked from generated/JIT-compiled frames that have no
	// unwind tables, so it must not let an exception escape -- hence noexcept
	// and the unconditional catch. Reaching it without a frame to capture into
	// means the lowering emitted a capture site without pushing a frame, which
	// is a bug on our side: assert loudly, and in release drop the exception
	// rather than unwind through a frame that cannot be unwound.
	if constexpr (std::is_void_v<R>) {
		try {
			target(std::forward<Args>(args)...);
		} catch (...) {
			[[maybe_unused]] const bool captured = captureCurrentException();
			assert(captured && "captureThrowingCall invoked without an active ExceptionFrame");
		}
	} else {
		try {
			return target(std::forward<Args>(args)...);
		} catch (...) {
			[[maybe_unused]] const bool captured = captureCurrentException();
			assert(captured && "captureThrowingCall invoked without an active ExceptionFrame");
			return R {};
		}
	}
}

} // namespace nautilus::compiler
