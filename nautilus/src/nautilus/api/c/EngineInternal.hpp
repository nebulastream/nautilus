#pragma once

// The engine and the executable of the C API (docs/c-api.md). Not installed.

#include "nautilus/Engine.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/api/c/CApiInternal.hpp"
#include <algorithm>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

struct NautilusOpaqueEngine {
	explicit NautilusOpaqueEngine(const nautilus::engine::Options& options)
	    : engine(options), backendName(engine.getNameOfBackend()) {
	}
	NautilusOpaqueEngine(std::unique_ptr<nautilus::compiler::JITCompiler> compiler,
	                     const nautilus::engine::Options& options)
	    : engine(std::move(compiler), options), backendName(engine.getNameOfBackend()) {
	}
	nautilus::engine::NautilusEngine engine;
	std::string backendName;
};

/// An exported function of an executable.
struct NautilusOpaqueCallable {
	std::string name;
	nautilus::capi::ExportedFunction function;
	nautilus::engine::ModuleFunction<void(const void*, void*)> call;
};

struct NautilusOpaqueExecutable {
	using Entry = NautilusOpaqueCallable;

	NautilusOpaqueExecutable(std::shared_ptr<nautilus::engine::details::ModuleState> state,
	                         const nautilus::capi::ByName<nautilus::capi::ExportedFunction>& functions)
	    : state(std::move(state)) {
		for (const auto& [name, function] : functions) {
			ordered.push_back(
			    &entries.emplace(name, Entry {name, function, {this->state, function.adapter}}).first->second);
		}
		std::sort(ordered.begin(), ordered.end(), [](const auto* a, const auto* b) { return a->name < b->name; });
	}

	/// The exported function @p name; it does not change after construction, so calls need no lock.
	const Entry& entry(NautilusStringRef name) const {
		const auto it = entries.find(nautilus::capi::view(name));
		if (it == entries.end()) {
			throw nautilus::capi::ApiError(NAUTILUS_ERROR_NOT_FOUND,
			                               "no exported function '" + std::string(nautilus::capi::view(name)) + "'");
		}
		return it->second;
	}

	std::shared_ptr<nautilus::engine::details::ModuleState> state;
	nautilus::capi::ByName<Entry> entries;
	/// The entries by their name.
	std::vector<const Entry*> ordered;
	/// The tiers whose code a raw function pointer was handed out for: a promotion must not free it.
	std::mutex pinnedMutex;
	std::vector<std::shared_ptr<nautilus::compiler::Executable>> pinned;
};

namespace nautilus::capi {

/// The engine that @p make creates from the options, after the checks that every engine of the C API passes. @p options
/// may be NULL.
NautilusEngineRef
createEngine(NautilusOptionsRef options,
             const std::function<std::unique_ptr<NautilusOpaqueEngine>(const engine::Options& options)>& make);

/// The options of a compile or load on @p engine with @p overrides, which may be NULL.
engine::ModuleOptions compileOptions(NautilusEngineRef engine, NautilusOptionsRef overrides);

/// @p nir with the names that the engine gives its addresses, after checking that @p options have all it refers to.
std::shared_ptr<const nir::Module> prepareModule(std::shared_ptr<const nir::Module> nir,
                                                 const engine::ModuleOptions& options);

/// Runs @p compile, which compiles the code of @p module into the state it is given, and links the module with others.
NautilusExecutableRef
compileLinked(NautilusEngineRef engine, const SealedModule& module,
              const std::function<void(const std::shared_ptr<engine::details::ModuleState>&)>& compile);

/// An interpreter tier runs the original callable until tier 1 is there. A module of the C API has none, so its first
/// call has to wait for it.
void waitForCompiledTier(const std::shared_ptr<engine::details::ModuleState>& state);

} // namespace nautilus::capi
