
#pragma once

#include <functional>
#include <memory>
#include <mlir/IR/Builders.h>
#include <mlir/IR/Location.h>
#include <mlir/IR/Types.h>
#include <mlir/IR/Value.h>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace nautilus::compiler::mlir {

/// A plugin names an intrinsic by the address of its native implementation: that address is the intrinsic's identity
/// *and* the fallback that every backend without a handler calls. The `ExtensionRegistry` records it for an intrinsic
/// callee of a NIR module.
using IntrinsicTarget = void*;

/// One call of an intrinsic as the lowering presents it to a handler (M4.5): the builder positioned at the call, the
/// operands already lowered, and the MLIR type of the result (null for `void`). A handler that expands the call sets
/// `result` (when there is one) and returns true; returning false leaves the call to the native fallback.
struct NirIntrinsicCall {
	std::unique_ptr<::mlir::OpBuilder>& builder;
	::mlir::Location loc;
	llvm::ArrayRef<::mlir::Value> args;
	::mlir::Type resultType;
	::mlir::Value result;
};
using NirIntrinsicFunction = std::function<bool(NirIntrinsicCall&)>;

/// The intrinsic handlers of the MLIR backend, by the address of the function they expand.
class MLIRIntrinsicManager {
public:
	/// Registers @p function as the expansion of the intrinsic implemented by @p target.
	void addIntrinsic(IntrinsicTarget target, NirIntrinsicFunction function);

	/// The handler of the intrinsic whose fallback is at @p target, or null when this backend does not expand it, in
	/// which case the caller emits the ordinary call.
	[[nodiscard]] const NirIntrinsicFunction* getIntrinsic(IntrinsicTarget target) const;

	/// Copies every handler in @p other into this manager. The last plugin to claim an intrinsic wins.
	void merge(const MLIRIntrinsicManager& other);

private:
	std::unordered_map<IntrinsicTarget, NirIntrinsicFunction> intrinsicMap;
};

class MLIRIntrinsicPlugin {
public:
	virtual void registerIntrinsics(MLIRIntrinsicManager& manager) = 0;
	virtual ~MLIRIntrinsicPlugin() = default;
};

class MLIRIntrinsicPluginRegistry {
public:
	// register a plugin instance (takes ownership)
	void addPlugin(std::shared_ptr<MLIRIntrinsicPlugin> plugin);

	// register all plugins into a manager
	void registerAllIntrinsics(MLIRIntrinsicManager& manager) const;

	/// Whether a plugin registered a handler for the native function at @p target. Thread-safe.
	bool handles(IntrinsicTarget target) const;

	// global accessor (thread-safe init)
	static MLIRIntrinsicPluginRegistry& instance();

private:
	MLIRIntrinsicPluginRegistry() = default;
	mutable std::mutex mutex_;
	std::vector<std::shared_ptr<MLIRIntrinsicPlugin>> plugins_;
	/// Harvested as each plugin is added, so that a compile does not run every plugin's registration.
	MLIRIntrinsicManager harvested_;
};

} // namespace nautilus::compiler::mlir
