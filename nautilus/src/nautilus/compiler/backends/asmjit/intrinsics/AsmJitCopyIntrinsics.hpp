#pragma once

#include "nautilus/compiler/backends/asmjit/intrinsics/AsmJitBackendIntrinsic.hpp"

namespace nautilus::compiler::asmjit {

/// The handler of `memcpy` and `memmove`, which every compile has; null for another target.
const AsmJitIntrinsic* copyIntrinsic(IntrinsicTarget target);

} // namespace nautilus::compiler::asmjit
