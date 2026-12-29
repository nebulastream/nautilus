#pragma once

namespace nautilus::compiler::mlir {

/// The personality routine of a persistable module, as its code names it.
constexpr const char* PAYLOAD_PERSONALITY = "nautilus_rt_personality";

/// The C++ personality routine as a native payload refers to it (`nautilus_rt_personality`, 07 §2.1): a function of the
/// library that forwards to the one the library is linked with. A payload never names the runtime's symbol itself,
/// which a process that links its C++ runtime statically does not export.
void* exceptionPersonalityAddress();

/// The same for `_Unwind_Resume`, which LLVM calls at the end of a landing pad.
void* unwindResumeAddress();

} // namespace nautilus::compiler::mlir
