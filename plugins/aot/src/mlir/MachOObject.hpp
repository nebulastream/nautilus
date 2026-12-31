#pragma once

#include "nautilus/compiler/backends/mlir/PayloadObject.hpp"

namespace nautilus::aot {

/// What `inspectPayloadObject` says about an ELF object, about a Mach-O object that a linker places. It comes from this
/// process, so it is read as LLVM does. The names are those of C, without the underscore of the platform.
compiler::mlir::PayloadObjectInfo inspectMachOObject(std::span<const uint8_t> object);

} // namespace nautilus::aot
