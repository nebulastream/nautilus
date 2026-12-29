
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
	/// The value of each argument that is a constant and that the handler takes as an immediate (`addIntrinsic`). No
	/// register was loaded for it: its entry in `args` is not to be used.
	std::span<const std::optional<int64_t>> immediates = {};
	/// Whether anything reads the result. If not, a handler need not set it.
	bool resultIsUsed = true;

	[[nodiscard]] std::optional<int64_t> immediate(size_t index) const {
		return index < immediates.size() ? immediates[index] : std::nullopt;
	}
};

/// An intrinsic handler. Returns `true` if it fully handled the call and the
/// caller should skip the default Call lowering. Returning `false` lets
/// the caller fall back to the regular scalar function-call path (e.g. for a
/// width/op combo the handler decides not to specialise).
using AsmJitIntrinsicFunction = std::function<bool(IntrinsicCallContext&)>;

struct AsmJitIntrinsic {
	AsmJitIntrinsicFunction function;
	/// The operands that the handler takes as immediates, a bit each.
	uint32_t immediateOperands = 0;
};

class AsmJitIntrinsicManager {
public:
	/// The handlers of the backend itself: a function, not entries, so that the first compile of a process does not
	/// pay for filling a table.
	using BuiltIns = const AsmJitIntrinsic* (*) (IntrinsicTarget);

	AsmJitIntrinsicManager() = default;
	/// A manager that falls back to @p builtIns for a target that nobody registered a handler for.
	explicit AsmJitIntrinsicManager(BuiltIns builtIns) : builtIns_(builtIns) {
	}

	/// Registers @p function as the expansion of the intrinsic implemented by @p target. Bit `i` of
	/// @p immediateOperands says that the handler has a shorter form for a constant integer argument `i`.
	void addIntrinsic(IntrinsicTarget target, AsmJitIntrinsicFunction function, uint32_t immediateOperands = 0);

	/// The handler for @p target, or null when this backend does not expand it
	/// — in which case the caller emits the ordinary call.
	[[nodiscard]] const AsmJitIntrinsicFunction* getIntrinsic(IntrinsicTarget target) const;

	/// The operands that the handler for @p target takes as immediates, a bit each.
	[[nodiscard]] uint32_t immediateOperands(IntrinsicTarget target) const;

	[[nodiscard]] bool empty() const {
		return intrinsicMap.empty() && builtIns_ == nullptr;
	}

	/// Copies every handler in @p other into this manager, overwriting on
	/// collision — the last plugin to claim an intrinsic wins.
	void merge(const AsmJitIntrinsicManager& other);

private:
	[[nodiscard]] const AsmJitIntrinsic* find(IntrinsicTarget target) const;

	std::unordered_map<IntrinsicTarget, AsmJitIntrinsic> intrinsicMap;
	BuiltIns builtIns_ = nullptr;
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
	/// Starts with the handlers of the backend itself, which a plugin may replace.
	AsmJitIntrinsicPluginRegistry();
	mutable std::mutex mutex_;
	std::vector<std::shared_ptr<AsmJitIntrinsicPlugin>> plugins_;
	/// Harvested as each plugin is added, so that a compile does not run every plugin's registration.
	std::shared_ptr<const AsmJitIntrinsicManager> harvested_;
};

} // namespace nautilus::compiler::asmjit
