#pragma once

#include <functional>
#include <optional>
#include <string>

namespace llvm {
class Module;
} // namespace llvm

namespace nautilus::compiler::mlir {

// Generic extension points that the MLIR backend consults during LLVM IR
// generation and JIT compilation. A plugin may install any subset of the
// hooks from a file-scope static registrar; hooks that are not set are simply
// skipped by the core call sites.
struct LLVMBackendHooks {
	// Runs on the generated llvm::Module once, immediately before the LLVM
	// optimizer pipeline is applied.
	std::function<void(llvm::Module&)> preOptModuleTransform;

	// Runs once after the LLVM optimizer pipeline, on what the code generator
	// gets: the place to rewrite what the code generator compiles wrong.
	std::function<void(llvm::Module&)> postOptModuleTransform;

	// The address of a symbol that `preOptModuleTransform` made the module refer
	// to, or null if `name` is not one of those. Called for every symbol that the
	// optimized module declares and the lowering did not.
	std::function<void*(const std::string& name)> jitSymbolAddress;

	// Called during MLIR lowering for external proxy calls. Returns an
	// alternative function name to emit given the runtime address, or
	// std::nullopt to use the default name.
	std::function<std::optional<std::string>(void* functionPtr)> callNameOverride;

	// The three hooks below let code that `preOptModuleTransform` changed be stored and loaded by another process
	// (07-serialization.md §2.1). A plugin that sets the hooks above and not these keeps its modules out of the caches.
	// A plugin that sets them promises that its transform refers to addresses of the process by name only, never by
	// an integer constant: the code is not searched for addresses after the transform.

	// What `preOptModuleTransform` takes from the native function at `functionPtr` besides its address, as text that
	// is equal exactly if the generated code is: for the inlining plugin a hash of the bitcode that it splices in.
	// std::nullopt if it takes nothing.
	std::function<std::optional<std::string>(void* functionPtr)> codeIdentity;

	// The name by which `symbolAddress` finds `address` in every process, for an address that the transform put
	// into the module under a name that `jitSymbolAddress` knows. std::nullopt if it has none.
	std::function<std::optional<std::string>(void* address)> symbolName;

	// The address that `name`, a result of `symbolName`, has in this process, or null.
	std::function<void*(const std::string& name)> symbolAddress;
};

// Meyers singleton - avoids static initialization-order issues between the
// core library and any plugin that writes to the hooks from its own
// file-scope registrar.
LLVMBackendHooks& getLLVMBackendHooks();

} // namespace nautilus::compiler::mlir
