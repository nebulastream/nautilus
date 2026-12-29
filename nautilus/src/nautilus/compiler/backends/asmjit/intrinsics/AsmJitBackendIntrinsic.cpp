#include "nautilus/compiler/backends/asmjit/intrinsics/AsmJitBackendIntrinsic.hpp"
#include "nautilus/compiler/backends/asmjit/intrinsics/AsmJitCopyIntrinsics.hpp"

namespace nautilus::compiler::asmjit {

void AsmJitIntrinsicManager::addIntrinsic(IntrinsicTarget target, AsmJitIntrinsicFunction function,
                                          uint32_t immediateOperands) {
	intrinsicMap[target] = {std::move(function), immediateOperands};
}

const AsmJitIntrinsicFunction* AsmJitIntrinsicManager::getIntrinsic(IntrinsicTarget target) const {
	const auto* intrinsic = find(target);
	return intrinsic == nullptr ? nullptr : &intrinsic->function;
}

uint32_t AsmJitIntrinsicManager::immediateOperands(IntrinsicTarget target) const {
	const auto* intrinsic = find(target);
	return intrinsic == nullptr ? 0 : intrinsic->immediateOperands;
}

const AsmJitIntrinsic* AsmJitIntrinsicManager::find(IntrinsicTarget target) const {
	if (auto it = intrinsicMap.find(target); it != intrinsicMap.end()) {
		return &it->second;
	}
	return builtIns_ == nullptr ? nullptr : builtIns_(target);
}

void AsmJitIntrinsicManager::merge(const AsmJitIntrinsicManager& other) {
	for (const auto& [target, entry] : other.intrinsicMap) {
		intrinsicMap[target] = entry;
	}
	if (other.builtIns_ != nullptr) {
		builtIns_ = other.builtIns_;
	}
}

AsmJitIntrinsicPluginRegistry::AsmJitIntrinsicPluginRegistry()
    : harvested_(std::make_shared<const AsmJitIntrinsicManager>(&copyIntrinsic)) {
}

void AsmJitIntrinsicPluginRegistry::addPlugin(std::shared_ptr<AsmJitIntrinsicPlugin> plugin) {
	std::lock_guard lock(mutex_);
	if (plugin) {
		auto next = std::make_shared<AsmJitIntrinsicManager>(*harvested_);
		plugin->registerIntrinsics(*next);
		harvested_ = std::move(next);
	}
	plugins_.push_back(std::move(plugin));
}

bool AsmJitIntrinsicPluginRegistry::handles(IntrinsicTarget target) const {
	std::lock_guard lock(mutex_);
	return harvested_->getIntrinsic(target) != nullptr;
}

void AsmJitIntrinsicPluginRegistry::registerAllIntrinsics(AsmJitIntrinsicManager& manager) const {
	manager.merge(*handlers());
}

std::shared_ptr<const AsmJitIntrinsicManager> AsmJitIntrinsicPluginRegistry::handlers() const {
	std::lock_guard lock(mutex_);
	return harvested_;
}

AsmJitIntrinsicPluginRegistry& AsmJitIntrinsicPluginRegistry::instance() {
	static AsmJitIntrinsicPluginRegistry registry;
	return registry;
}

} // namespace nautilus::compiler::asmjit
