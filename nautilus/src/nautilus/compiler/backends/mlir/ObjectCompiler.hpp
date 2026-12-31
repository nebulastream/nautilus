#pragma once

#include "nautilus/compiler/backends/mlir/MLIRNirLowering.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include <cstdint>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/CodeGen.h>
#include <llvm/Target/TargetMachine.h>
#include <memory>
#include <set>
#include <string>
#include <vector>

/// The steps from a self-contained module to a relocatable object that has no address of this process in it. A native
/// payload (07-serialization.md §2.1) and an object for a linker (21-aot.md §4.3) share them, so that a function is
/// compiled to the same code for both.
namespace nautilus::compiler::mlir {

constexpr auto OBJECT_CODEGEN_LEVEL = llvm::CodeGenOptLevel::Aggressive;

/// Whether the backend makes payloads here: ELF on x86-64 and AArch64.
constexpr bool platformHasPayloads() {
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
	return true;
#else
	return false;
#endif
}

/// Whether it makes objects for a linker here: those, and Mach-O on Apple silicon.
constexpr bool platformHasLinkableObjects() {
#if defined(__APPLE__) && defined(__aarch64__)
	return true;
#else
	return platformHasPayloads();
#endif
}

/// Lowers `module` with the names of the loader policy for everything outside it (SymbolPolicy.hpp).
MLIRNirModule lowerForObject(const nir::Module& module, const nirbackend::HostEnvironment& host,
                             const engine::Options& options);

/// The LLVM module of `lowered`, for `machine`, before the optimizer. Null if the lowering of an extension or an
/// intrinsic put an address of this process into it.
std::unique_ptr<llvm::Module> translateForObject(MLIRNirModule& lowered, const engine::Options& options,
                                                 llvm::TargetMachine& machine, llvm::LLVMContext& context);

/// The code generation: the bytes of the object.
std::vector<uint8_t> generateObject(llvm::Module& module, llvm::TargetMachine& machine);

/// Whether the options and the plugins of this process make `preOptModuleTransform` change the module.
bool transformsModule(const engine::Options& options);

/// The instruction-set features `machine` compiles for.
std::set<std::string> enabledFeatures(const llvm::TargetMachine& machine);

/// The same as text, sorted: `+avx2,+fma,...`.
std::string featuresOf(const llvm::TargetMachine& machine);

} // namespace nautilus::compiler::mlir
