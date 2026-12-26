#include "nautilus/compiler/backends/asmjit/intrinsics/AsmJitBackendIntrinsic.hpp"

namespace nautilus::compiler::asmjit {

void AsmJitIntrinsicManager::addIntrinsic(IntrinsicTarget target, AsmJitIntrinsicFunction function) {
	intrinsicMap[target] = std::move(function);
}

const AsmJitIntrinsicFunction* AsmJitIntrinsicManager::getIntrinsic(IntrinsicTarget target) const {
	auto it = intrinsicMap.find(target);
	return it == intrinsicMap.end() ? nullptr : &it->second;
}

void AsmJitIntrinsicManager::merge(const AsmJitIntrinsicManager& other) {
	for (const auto& [target, function] : other.intrinsicMap) {
		intrinsicMap[target] = function;
	}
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
