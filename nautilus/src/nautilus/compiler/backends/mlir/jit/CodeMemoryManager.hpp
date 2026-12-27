#pragma once

#include <llvm/ExecutionEngine/JITLink/JITLinkMemoryManager.h>
#include <memory>
#include <vector>

namespace nautilus::compiler::mlir {

/// The memory manager of the linked modules on Linux; null elsewhere, which stands for LLVM's default. It differs from
/// the default in where the modules are:
///
/// - On x86-64 below the main executable, in reach of a 32-bit offset from its functions, if most of @p callees are
///   there and there is room. The default takes whatever address `mmap` picks, which is next to the shared libraries
///   and terabytes away from a position-independent executable. Every call of a runtime function then goes through a
///   stub that jumps to the address in a GOT entry. Within reach JITLink replaces that by a direct call, the cheapest
///   form on every CPU: the stub costs more than an indirect call on some and less on others.
/// - Never across a multiple of 4 GiB. libgcc ignores the unwind table entry of a function that starts at one, so an
///   exception could not pass it.
std::unique_ptr<llvm::jitlink::JITLinkMemoryManager> createCodeMemoryManager(const std::vector<void*>& callees);

} // namespace nautilus::compiler::mlir
