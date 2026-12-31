#pragma once

#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Module.hpp"
#include <llvm/IR/Module.h>
#include <string>
#include <vector>

/// From an object for the loader of Nautilus to one for a linker (docs/plans/nautilus-0.4/21-aot.md §4.3). The lowering
/// names what lies outside a module by table entry (SymbolPolicy.hpp), once per signature and use, and the loader binds
/// the names. A linker has one definition for a symbol, so the names it knows are put in after the optimizer: until
/// then the code is that of a native payload.
namespace nautilus::compiler::mlir {

/// The personality routine of C++, which a linked object names as every other object does.
constexpr const char* PERSONALITY = "__gxx_personality_v0";

/// Before the optimizer: makes the data objects that `llvmModule` refers to definitions with their bytes.
void defineDataObjects(llvm::Module& llvmModule, const nir::Module& module,
                       const std::vector<nir::PayloadImport>& imports);

/// The intrinsics that `llvmModule` still refers to, as `name@version`, sorted.
std::vector<std::string> referredIntrinsics(const llvm::Module& llvmModule, const nir::Module& module,
                                            const std::vector<nir::PayloadImport>& imports);

/// After the optimizer: gives the exported functions, the `pointers` entries, the bindings and the personality routine
/// their link names, and adds the reference to the runtime. No two of the names that `request` leads to may be equal,
/// except those of `pointers` entries, which then become one symbol.
void giveLinkNames(llvm::Module& llvmModule, const nir::Module& module, const std::vector<nir::PayloadImport>& imports,
                   const nirbackend::LinkableRequest& request);

} // namespace nautilus::compiler::mlir
