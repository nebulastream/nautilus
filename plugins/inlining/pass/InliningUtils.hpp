#pragma once
#include "llvm/ADT/MapVector.h"
#include "llvm/Analysis/TargetLibraryInfo.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Module.h"
#include <memory>
#include <optional>
#include <string>
#include <tuple>

namespace nautilus::passes {

// Extracted globals/functions and their names. Names and iteration order are deterministic.
struct SymbolMap {
	llvm::MapVector<llvm::GlobalValue*, std::string> names;
	std::string moduleHash;
};

void insertBitcodeRegistryCall(std::shared_ptr<llvm::IRBuilder<>> builder, llvm::Function* bitcodeRegistrationFunction,
                               llvm::Function& targetFunction, std::string& bitcodeStr);

void insertSymbolRegistryCalls(std::shared_ptr<llvm::IRBuilder<>> builder, llvm::Function* symbolRegistrationFunction,
                               SymbolMap& symbols);

// A module with the body of `inlineFunction` and declarations of what it refers to, as bitcode. std::nullopt if the
// function cannot be inlined; `failure` then says why.
//   - A declaration has the name under which insertSymbolRegistryCalls registers its address.
//   - A small constant of plain data has its value too, with available_externally linkage.
//   - A library function has its own name in the attribute "nautilus-library-name", for the optimizer.
std::optional<std::string> serializeFunctionWithDependencySymbols(llvm::Function& inlineFunction, SymbolMap& symbols,
                                                                  const llvm::TargetLibraryInfoImpl& library,
                                                                  std::string& failure);

} // namespace nautilus::passes
