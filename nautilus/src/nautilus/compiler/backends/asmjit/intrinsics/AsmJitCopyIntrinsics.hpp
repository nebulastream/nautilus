#pragma once

#include "nautilus/compiler/backends/asmjit/intrinsics/AsmJitBackendIntrinsic.hpp"

namespace nautilus::compiler::asmjit {

/// Registers the handlers of `memcpy` and `memmove`, which every compile has.
void registerCopyIntrinsics(AsmJitIntrinsicManager& manager);

} // namespace nautilus::compiler::asmjit
