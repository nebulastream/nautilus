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

/// Registers the lowerings of a plugin's operations, whose types must be registered with `NirExtensionHooks` before.
void registerExtensionLowerings(const std::vector<ExtensionLowering>& lowerings);

} // namespace nautilus::compiler::mlir
