#include "nautilus/Module.hpp"

// What the function handles of a module do whatever the signature is. The typed rest is in Module.hpp.

namespace nautilus::engine::details {

ModuleFunctionBase::ModuleFunctionBase(std::shared_ptr<ModuleState> state, std::string name)
    : state_(std::move(state)), name_(std::move(name)), cache_(std::make_shared<ImplementationCache>()) {
}

ModuleFunctionBase::ModuleFunctionBase(const ModuleFunctionBase& other)
    : state_(other.state_), name_(other.name_), cache_(std::make_shared<ImplementationCache>()) {
}

ModuleFunctionBase::ModuleFunctionBase(ModuleFunctionBase&&) noexcept = default;

ModuleFunctionBase& ModuleFunctionBase::operator=(const ModuleFunctionBase& other) {
	if (this != &other) {
		state_ = other.state_;
		name_ = other.name_;
		cache_ = std::make_shared<ImplementationCache>();
	}
	return *this;
}

ModuleFunctionBase& ModuleFunctionBase::operator=(ModuleFunctionBase&&) noexcept = default;

ModuleFunctionBase::~ModuleFunctionBase() = default;

void ModuleFunctionBase::resolve(const SignatureOperations& operations) const {
	std::unique_lock<std::mutex> resolveLock(cache_->mutex);
	// Double-check after acquiring the local lock.
	if (cache_->version.load(std::memory_order_relaxed) == state_->version.load(std::memory_order_relaxed)) {
		return;
	}
	std::shared_lock<std::shared_mutex> lock(state_->mutex);
	// A function that is promoted on its own (20-function-tiering.md) runs the code of its snapshot, which then is
	// the key; every other one runs the executable of its module.
	const std::shared_ptr<FunctionTable> table = state_->functions;
	FunctionState* function = table ? table->find(name_) : nullptr;
	const std::shared_ptr<const FunctionCode> code = function != nullptr ? table->codeOf(*function) : nullptr;
	const void* key = code ? static_cast<const void*>(code.get()) : state_->executable.get();
	const Implementation* reused = nullptr;
	for (const auto& entry : cache_->entries) {
		if (entry.key == key) {
			reused = entry.implementation.get();
			break;
		}
	}
	if (reused != nullptr) {
		cache_->current.store(reused, std::memory_order_release);
	} else {
		cache_->entries.push_back({key, makeImplementation(table, function, code, operations)});
		cache_->current.store(cache_->entries.back().implementation.get(), std::memory_order_release);
	}
	cache_->version.store(state_->version.load(std::memory_order_relaxed), std::memory_order_release);
}

/// The way to call this function in @p executable, or the interpreted function for null. Caller holds a shared
/// lock on state_->mutex.
Callee ModuleFunctionBase::calleeOf(std::shared_ptr<compiler::Executable> executable,
                                    const SignatureOperations& operations) const {
	Callee callee;
	if (executable) {
		// The callee takes its own reference to the executable so it outlives a concurrent
		// swap: the implementation published below holds it, keeping the executable (and its
		// JIT'd code) alive for as long as this cached implementation is reachable, even
		// after ModuleState::executable itself has moved on to a newer tier.
		// The version check in operator() is unlocked and happens *before* the
		// call, so ownership has to be held across the call itself, not just
		// checked ahead of it (see issue #449).
		callee.executable = std::move(executable);
		// A NativeUnwind backend (MLIR), or a captured-host-rethrow function
		// with no exceptional call sites of its own, can be called through
		// the raw function pointer: neither ever touches the ExceptionFrame
		// machinery. Everything else must go through the Invocable wrapper
		// so the frame is pushed/rethrown around the call.
		if (callee.executable->hasInvocableFunctionPtr() &&
		    callee.executable->getExceptionPropagationMode(name_) == compiler::ExceptionPropagationMode::NativeUnwind) {
			callee.pointer = callee.executable->getInvocableFunctionPtr(name_);
		} else {
			operations.bindCompiled(callee, name_);
		}
		return callee;
	}
	try {
		operations.bindInterpreted(callee, state_->interpretedFunctions.at(name_), state_->shortCircuitInterpreted);
	} catch (const std::bad_any_cast&) {
		throw std::runtime_error("ModuleFunction type mismatch for '" + name_ + "'");
	}
	return callee;
}

/// Builds the implementation for the current code of the function: that of @p code if the function was promoted
/// on its own, else the module's current executable (or its interpreted function). Caller holds cache_->mutex and
/// a shared lock on state_->mutex.
std::unique_ptr<const Implementation>
ModuleFunctionBase::makeImplementation(const std::shared_ptr<FunctionTable>& table, FunctionState* function,
                                       const std::shared_ptr<const FunctionCode>& code,
                                       const SignatureOperations& operations) const {
	auto implementation = std::make_unique<Implementation>();
	implementation->generic = calleeOf(code && code->generic ? code->generic : state_->executable, operations);
	if (code && !code->variants.empty()) {
		// A guard reads the arguments that this handle can turn into words. (A handle of another signature
		// than the function's is an error of the caller; it must not read past its arguments.)
		implementation->variants.reserve(code->variants.size());
		for (const auto& variant : code->variants) {
			bool guarded = true;
			for (const auto& constraint : variant.constraints) {
				guarded =
				    guarded && constraint.parameter < 32 && (operations.readable >> constraint.parameter & 1u) != 0;
			}
			if (guarded) {
				implementation->variants.push_back({&variant, calleeOf(variant.executable, operations)});
			}
		}
		implementation->table = table;
		implementation->function = function;
		implementation->code = code; // the snapshot is the key of this implementation
		implementation->call = operations.callVariants;
	} else if (function != nullptr && function->counts()) {
		implementation->table = table;
		implementation->function = function;
		implementation->profiled =
		    function->specializable & operations.readable & ((1u << FunctionState::MAX_PROFILED) - 1);
		implementation->call = operations.callCounted;
	} else {
		implementation->call =
		    implementation->generic.pointer != nullptr ? operations.callPointer : operations.callTarget;
	}
	return implementation;
}

} // namespace nautilus::engine::details
