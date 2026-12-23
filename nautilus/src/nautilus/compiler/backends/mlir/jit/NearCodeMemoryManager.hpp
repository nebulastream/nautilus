#pragma once

#include <llvm/ExecutionEngine/JITLink/JITLinkMemoryManager.h>
#include <memory>
#include <vector>

namespace nautilus::compiler::mlir {

/// A memory manager that places the linked modules below the main executable, in reach of a 32-bit offset from its
/// functions, or null if LLVM's default is the better choice.
///
/// The default takes whatever address `mmap` picks, which is next to the shared libraries and terabytes away from a
/// position-independent executable. Every call of a runtime function then goes through a stub that jumps to the address
/// in a GOT entry. Within reach JITLink replaces that by a direct call, the cheapest form on every CPU: the stub costs
/// more than an indirect call on some and less on others.
///
/// Returns null if most of @p callees are not in the main executable (the default is in reach of the shared libraries
/// more often than this would be), if there is no room below it, and on every target but x86-64 Linux.
std::unique_ptr<llvm::jitlink::JITLinkMemoryManager> createNearCodeMemoryManager(const std::vector<void*>& callees);

} // namespace nautilus::compiler::mlir
