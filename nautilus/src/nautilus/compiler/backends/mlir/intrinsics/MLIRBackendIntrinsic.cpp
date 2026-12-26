#include "nautilus/compiler/backends/mlir/intrinsics/MLIRBackendIntrinsic.hpp"

namespace nautilus::compiler::mlir {

void MLIRIntrinsicManager::addIntrinsic(IntrinsicTarget target, NirIntrinsicFunction function) {
	intrinsicMap[target] = std::move(function);
}

const NirIntrinsicFunction* MLIRIntrinsicManager::getIntrinsic(IntrinsicTarget target) const {
	auto it = intrinsicMap.find(target);
	return it == intrinsicMap.end() ? nullptr : &it->second;
}

void MLIRIntrinsicManager::merge(const MLIRIntrinsicManager& other) {
	for (const auto& [target, function] : other.intrinsicMap) {
		intrinsicMap[target] = function;
	}
}

void MLIRIntrinsicPluginRegistry::addPlugin(std::shared_ptr<MLIRIntrinsicPlugin> plugin) {
	std::lock_guard lock(mutex_);
	if (plugin) {
		plugin->registerIntrinsics(harvested_);
	}
	plugins_.push_back(std::move(plugin));
}

bool MLIRIntrinsicPluginRegistry::handles(IntrinsicTarget target) const {
	std::lock_guard lock(mutex_);
	return harvested_.getIntrinsic(target) != nullptr;
}

void MLIRIntrinsicPluginRegistry::registerAllIntrinsics(MLIRIntrinsicManager& manager) const {
	std::lock_guard lock(mutex_);
	manager.merge(harvested_);
}

MLIRIntrinsicPluginRegistry& MLIRIntrinsicPluginRegistry::instance() {
	static MLIRIntrinsicPluginRegistry registry;
	return registry;
}

} // namespace nautilus::compiler::mlir
