#pragma once

namespace nautilus::compiler::asmjit {

/// Registers the AsmJit overflow intrinsic plugin: expands the overflow tests of `builtin::add_overflow`,
/// `sub_overflow` and `mul_overflow` on 32- and 64-bit integers into the flags of one operation instead of a call
/// (`mul_overflows_i64`) or a computation from the signs.
void RegisterAsmJitOverflowIntrinsicPlugin();

} // namespace nautilus::compiler::asmjit
