#pragma once

#include "nautilus/common/ExceptionTransport.hpp"

namespace nautilus::compiler {

/// The innermost exception frame of the running stack of calls (ExceptionTransport.cpp owns it). It is declared here so
/// that an interpreter can check for a pending exception after a call with two loads. `constinit` matters: without it
/// every access from another translation unit goes through an initialization wrapper.
extern constinit thread_local ExceptionFrame* tlsExceptionFrame;

/// The same as `hasPendingException`, inline.
inline bool exceptionPending() noexcept {
	const auto* frame = tlsExceptionFrame;
	return frame != nullptr && frame->pending != nullptr;
}

} // namespace nautilus::compiler
