#pragma once

#include <cstdint>
#include <llvm/ADT/ArrayRef.h>
#include <mlir/IR/Builders.h>
#include <vector>

namespace nautilus::compiler::mlir {

/// How a plugin lowers one of its extension operations in this backend: from the operands as MLIR values (those of an
/// extension type in the type its `NirExtensionHooks::registerType` maps it to) to the result, null for an operation
/// without one.
using ExtensionValueLowering = ::mlir::Value (*)(::mlir::OpBuilder&, ::mlir::Location, llvm::ArrayRef<::mlir::Value>);

struct ExtensionLowering {
	uint16_t opcode;
	ExtensionValueLowering lowering;
};

/// Registers the lowerings of a plugin's operations, whose types must be registered with `NirExtensionHooks` before:
/// for the instructions of the operations, and for the calls of their native fallbacks that a module of the 0.3 tracer
/// has, where every value of an extension type is the address of a stack slot (04 §3.3) and the lowering is wrapped in
/// loads and a store.
void registerExtensionLowerings(const std::vector<ExtensionLowering>& lowerings);

} // namespace nautilus::compiler::mlir
