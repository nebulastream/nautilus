#pragma once

// The engine and the executable of the C API (docs/c-api.md). Not installed.

#include "nautilus/Engine.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/api/c/CApiInternal.hpp"
#include <memory>
#include <mutex>
#include <vector>

struct NautilusOpaqueEngine {
	explicit NautilusOpaqueEngine(const nautilus::engine::Options& options)
	    : engine(options), backendName(engine.getNameOfBackend()) {
	}
	nautilus::engine::NautilusEngine engine;
	std::string backendName;
};

struct NautilusOpaqueExecutable {
	struct Entry {
		nautilus::capi::ExportedFunction function;
		nautilus::engine::ModuleFunction<void(const void*, void*)> call;
	};

	NautilusOpaqueExecutable(std::shared_ptr<nautilus::engine::details::ModuleState> state,
	                         const nautilus::capi::ByName<nautilus::capi::ExportedFunction>& functions)
	    : state(std::move(state)) {
		for (const auto& [name, function] : functions) {
			entries.emplace(name, Entry {function, {this->state, function.adapter}});
		}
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
	/// The tiers whose code a raw function pointer was handed out for: a promotion must not free it.
	std::mutex pinnedMutex;
	std::vector<std::shared_ptr<nautilus::compiler::Executable>> pinned;
};

namespace nautilus::capi {

/// The options of a compile or load on @p engine with @p overrides, which may be NULL.
engine::ModuleOptions compileOptions(NautilusEngineRef engine, NautilusOptionsRef overrides);

/// An interpreter tier runs the original callable until tier 1 is there. A module of the C API has none, so its first
/// call has to wait for it.
void waitForCompiledTier(const std::shared_ptr<engine::details::ModuleState>& state);

} // namespace nautilus::capi
