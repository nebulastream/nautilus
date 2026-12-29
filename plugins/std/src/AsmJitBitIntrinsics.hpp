#pragma once

namespace nautilus::compiler::asmjit {

/// Registers the handlers of the bit operations (`std.popcount_*`, `std.rotl_*`, ...) with the asmjit backend.
void RegisterAsmJitBitIntrinsicPlugin();

} // namespace nautilus::compiler::asmjit
