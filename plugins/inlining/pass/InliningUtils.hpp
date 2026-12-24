#pragma once
#include "llvm/ADT/MapVector.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Module.h"
#include "llvm/Passes/PassBuilder.h"
#include <memory>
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

std::optional<std::string> serializeFunctionWithDependencySymbols(llvm::Function& inlineFunction, SymbolMap& symbols);

} // namespace nautilus::passes
