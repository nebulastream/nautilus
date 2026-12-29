

#include "nautilus/compiler/backends/mlir/MLIRExecutable.hpp"
#include "nautilus/compiler/backends/mlir/MLIRPassManager.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <llvm/Support/Error.h>
#include <mlir/IR/MLIRContext.h>

namespace nautilus::compiler::mlir {
static std::mutex llvm_jit_mutex {};

MLIRExecutable::MLIRExecutable(std::unique_ptr<MLIRJit> jit) : jit(std::move(jit)) {
}
MLIRExecutable::MLIRExecutable(std::unique_ptr<MLIRJit> jit, std::shared_ptr<const void> owner)
    : owner(std::move(owner)), jit(std::move(jit)) {
}
MLIRExecutable::~MLIRExecutable() {
	if (jit) {
		std::scoped_lock lock(llvm_jit_mutex);
		jit.reset();
	}
}
MLIRExecutable::MLIRExecutable(MLIRExecutable&& other) noexcept
    : owner(std::move(other.owner)), jit(std::move(other.jit)) {
}
MLIRExecutable& MLIRExecutable::operator=(MLIRExecutable&& other) noexcept {
	if (this == &other)
		return *this;
	owner = std::move(other.owner);
	jit = std::move(other.jit);
	return *this;
}
void* MLIRExecutable::getInvocableFunctionPtr(const std::string& member) {
	std::scoped_lock lock(llvm_jit_mutex);
	// The lookup fails for a name the module does not have, and for code that could not be made executable: reading
	// the value of a failed Expected is undefined, and was a call of an address that is none.
	auto address = jit->lookup(member);
	if (!address) {
		throw RuntimeException("mlir: no code for function \"" + member + "\": " + llvm::toString(address.takeError()));
	}
	return *address;
}
bool MLIRExecutable::hasInvocableFunctionPtr() {
	return true;
}
} // namespace nautilus::compiler::mlir
