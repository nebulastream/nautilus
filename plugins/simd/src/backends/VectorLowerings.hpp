#pragma once

namespace nautilus::compiler::mlir {
/// Registers the lowerings of the vector types and operations with the mlir backend.
void registerVectorLowerings();
} // namespace nautilus::compiler::mlir

namespace nautilus::compiler::asmjit {
/// The same for the asmjit backend.
void registerVectorLowerings();
} // namespace nautilus::compiler::asmjit
