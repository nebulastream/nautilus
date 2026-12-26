
#pragma once

#include "nautilus/compiler/backends/asmjit/AsmJitRegister.hpp"
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

namespace nautilus::compiler::asmjit {

/// A plugin names an intrinsic by the raw `void*` address of its native
/// implementation — same convention as the MLIR intrinsic plugin. That address
/// is both the intrinsic's identity and the fallback a backend without a
/// handler emits.
using IntrinsicTarget = void*;

/// Context handed to intrinsic handlers. A handler is independent of the IR the backend lowers: it reads its operand
/// registers from `args` (in call order, a narrow integer already extended to the full register), emits instructions
/// through `cc`, and publishes the call's result by setting `result`.
struct IntrinsicCallContext {
	AsmJitCompiler& cc;
	std::span<const AsmReg> args;
	std::optional<AsmReg> result;
};

/// An intrinsic handler. Returns `true` if it fully handled the call and the
/// caller should skip the default Call lowering. Returning `false` lets
/// the caller fall back to the regular scalar function-call path (e.g. for a
/// width/op combo the handler decides not to specialise).
using AsmJitIntrinsicFunction = std::function<bool(IntrinsicCallContext&)>;

class AsmJitIntrinsicManager {
public:
	/// Registers @p function as the expansion of the intrinsic implemented by @p target.
	void addIntrinsic(IntrinsicTarget target, AsmJitIntrinsicFunction function);

	/// The handler for @p target, or null when this backend does not expand it
	/// — in which case the caller emits the ordinary call.
	[[nodiscard]] const AsmJitIntrinsicFunction* getIntrinsic(IntrinsicTarget target) const;

	[[nodiscard]] bool empty() const {
		return intrinsicMap.empty();
	}

	/// Copies every handler in @p other into this manager, overwriting on
	/// collision — the last plugin to claim an intrinsic wins.
	void merge(const AsmJitIntrinsicManager& other);

private:
	std::unordered_map<IntrinsicTarget, AsmJitIntrinsicFunction> intrinsicMap;
};

class AsmJitIntrinsicPlugin {
public:
	virtual void registerIntrinsics(AsmJitIntrinsicManager& manager) = 0;
	virtual ~AsmJitIntrinsicPlugin() = default;
};

class AsmJitIntrinsicPluginRegistry {
public:
	/// Register a plugin instance. Thread-safe.
	void addPlugin(std::shared_ptr<AsmJitIntrinsicPlugin> plugin);

	/// The handlers of every plugin registered so far. A compile holds them without copying: a plugin that is added
	/// later makes a new table.
	std::shared_ptr<const AsmJitIntrinsicManager> handlers() const;

	/// Populate `manager` with the union of intrinsics from every registered plugin.
	void registerAllIntrinsics(AsmJitIntrinsicManager& manager) const;

	/// Whether a plugin registered a handler for the native function at @p target. Thread-safe.
	bool handles(IntrinsicTarget target) const;

	static AsmJitIntrinsicPluginRegistry& instance();

private:
	AsmJitIntrinsicPluginRegistry() = default;
	mutable std::mutex mutex_;
	std::vector<std::shared_ptr<AsmJitIntrinsicPlugin>> plugins_;
	/// Harvested as each plugin is added, so that a compile does not run every plugin's registration.
	std::shared_ptr<const AsmJitIntrinsicManager> harvested_ = std::make_shared<const AsmJitIntrinsicManager>();
};

} // namespace nautilus::compiler::asmjit
