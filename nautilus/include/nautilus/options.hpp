#pragma once

#include "nautilus/RuntimeBindingInfo.hpp"
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <variant>

namespace nautilus::engine {

namespace details {
class SymbolEnvironment;
}

using OptionValue = std::variant<int, double, std::string, bool>;

class ModuleOptions;

/**
 * @brief Engine-wide options.
 *
 * Every Nautilus option can be defined here: it provides the engine-wide
 * defaults for the whole compilation pipeline. A subset of these options
 * (the per-compile "module" options such as `dump.*`, `ir.*`,
 * `optimizationLevel`, ...) can be overridden for an individual compiled
 * module via @ref ModuleOptions, which a module inherits from the engine and
 * may override. The remaining options (`engine.backend`,
 * `engine.tier0/tier1.backend`, `engine.tiered.backgroundPromotion`,
 * `engine.compilation`) configure the engine-owned, built-once compiler and
 * are therefore not overridable per module.
 */
class EngineOptions {

public:
	// Set option value
	template <typename T>
	void setOption(const std::string& name, const T& value) {
		options[name] = value;
		hasDumpOptions_ = hasDumpOptions_ || name.starts_with("dump.");
		hasIrOptions_ = hasIrOptions_ || name.starts_with("ir.");
	}

	/// True iff a value for @p name has been set, whatever its type. Lets a
	/// consumer tell "left at the default" from "explicitly set to the
	/// default value" when the default itself is derived from context.
	[[nodiscard]] bool hasOption(std::string_view name) const {
		return options.find(name) != options.end();
	}

	/// The value of @p name if it is set and holds a @p T, else @p defaultValue. A name is looked up as a
	/// `string_view` without building a `std::string` (the lookups of a compile are many and its names mostly longer
	/// than a short string holds), and in one probe.
	template <typename T>
	T getOptionOrDefault(std::string_view name, T defaultValue) const {
		if (const auto it = options.find(name); it != options.end()) {
			if (const T* value = std::get_if<T>(&it->second)) {
				return *value;
			}
		}
		return defaultValue;
	}

	/// The options that have been set, by name.
	[[nodiscard]] std::map<std::string, OptionValue> setOptions() const {
		return {options.begin(), options.end()};
	}

	/// True iff an option whose name starts with `dump.` has been set. When none has, no dump can be enabled, which
	/// lets the dump machinery of a compile skip all of its lookups.
	[[nodiscard]] bool hasDumpOptions() const {
		return hasDumpOptions_;
	}

	/// True iff an option whose name starts with `ir.` has been set. When none has, no optional pass is enabled and the
	/// compile skips the lookups that decide it.
	[[nodiscard]] bool hasIrOptions() const {
		return hasIrOptions_;
	}

	/**
	 * @brief Apply every option value set in @p other on top of this one;
	 * values present in @p other win.
	 *
	 * Used to layer per-module overrides on top of the engine-wide defaults.
	 */
	void applyOverrides(const EngineOptions& other) {
		for (const auto& entry : other.options) {
			options[entry.first] = entry.second;
		}
		hasDumpOptions_ = hasDumpOptions_ || other.hasDumpOptions_;
		hasIrOptions_ = hasIrOptions_ || other.hasIrOptions_;
		// a registry that was set (even an empty one) replaces the inherited one; one that was not set inherits
		if (other.hasRuntimeBindings_) {
			runtimeBindings_ = other.runtimeBindings_;
			hasRuntimeBindings_ = true;
		}
		if (other.symbols_) {
			symbols_ = other.symbols_;
		}
	}

	/**
	 * @brief The runtime bindings (docs/plans/nautilus-0.4/07-serialization.md §4) that modules compiled with these
	 * options use: a snapshot of @p bindings, which later changes to the registry do not reach. A module checks that
	 * every handle its traced code uses belongs to it and takes the addresses of the bound objects from it.
	 */
	void setRuntimeBindings(RuntimeBindings bindings) {
		runtimeBindings_ = std::move(bindings);
		hasRuntimeBindings_ = true;
	}
	[[nodiscard]] const RuntimeBindings& getRuntimeBindings() const {
		return runtimeBindings_;
	}
	/// True iff `setRuntimeBindings` was called, with an empty registry as well.
	[[nodiscard]] bool hasRuntimeBindings() const {
		return hasRuntimeBindings_;
	}

	/// The symbol namer and resolver of the engine these options belong to (`NautilusEngine::setSymbolNamer`); set by
	/// the engine for the modules it creates, null for options that belong to no engine.
	void setSymbolEnvironment(std::shared_ptr<details::SymbolEnvironment> symbols) {
		symbols_ = std::move(symbols);
	}
	[[nodiscard]] const std::shared_ptr<details::SymbolEnvironment>& symbolEnvironment() const {
		return symbols_;
	}

	/**
	 * @brief Derive a ModuleOptions seeded with all of this engine's option
	 * values.
	 *
	 * A module starts from these inherited values and may override the
	 * per-compile subset before compiling. Overriding an engine-only option
	 * (e.g. `engine.backend`) has no effect because the compiler is already
	 * built by the time the module is compiled.
	 */
	[[nodiscard]] ModuleOptions deriveModuleOptions() const;

private:
	/// Hashes a name without needing a `std::string`, so that `find` takes a `string_view`.
	struct NameHash {
		using is_transparent = void;
		std::size_t operator()(std::string_view name) const noexcept {
			return std::hash<std::string_view> {}(name);
		}
	};

	std::unordered_map<std::string, OptionValue, NameHash, std::equal_to<>> options;
	bool hasDumpOptions_ = false;
	bool hasIrOptions_ = false;
	RuntimeBindings runtimeBindings_;
	bool hasRuntimeBindings_ = false;
	std::shared_ptr<details::SymbolEnvironment> symbols_;
};

/**
 * @brief Per-compiled-module options.
 *
 * Carries the values a single compiled module is compiled with. It inherits
 * its values from the engine (see @ref EngineOptions::deriveModuleOptions) and
 * the caller may override the per-compile subset via setOption() or by passing
 * an instance to NautilusEngine::createModule(). It derives from EngineOptions
 * purely so it reuses the same value storage and so every existing
 * consumer that accepts a `const Options&` transparently accepts module
 * options.
 */
class ModuleOptions : public EngineOptions {
public:
	ModuleOptions() = default;
	explicit ModuleOptions(const EngineOptions& base) : EngineOptions(base) {
	}
};

inline ModuleOptions EngineOptions::deriveModuleOptions() const {
	return ModuleOptions(*this);
}

// Backward-compatible alias: existing code constructs `Options` and passes it
// to the engine. The engine-wide options type is `EngineOptions`.
using Options = EngineOptions;

} // namespace nautilus::engine
