#pragma once

#include <llvm/ADT/StringRef.h>
#include <llvm/IR/Module.h>
#include <llvm/Transforms/Utils/Cloning.h>
#include <optional>
#include <string>

namespace nautilus::compiler::mlir {

// convert a hex string to a pointer
void* hexToPtr(const llvm::StringRef& hexString);

// convert a pointer to a hex string
std::string ptrToHex(const void* ptr);

// find inlinable functions in the module and replace them with defined function from the bitcode registry
void inlineFunctions(llvm::Module& moduleToOptimize);

// What `inlineFunctions` splices into a module that calls `fnPtr`: a hash of the bitcode of the function and of every
// registered function that it reaches, without debug information and file names. Equal in two processes exactly if
// they inline the same code; it does not depend on addresses. std::nullopt if `fnPtr` has no bitcode.
std::optional<std::string> inlineIdentity(void* fnPtr);

} // namespace nautilus::compiler::mlir
