#include "nautilus/Engine.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/JITCompiler.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/api/c/CApiInternal.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/nir/NirRuntime.hpp"
#include "nautilus/persist/Persistence.hpp"
#include <algorithm>
#include <cstddef>
#include <mutex>
#include <shared_mutex>

using namespace nautilus::capi;
using nautilus::engine::ModuleFunction;

struct NautilusOpaqueEngine {
	explicit NautilusOpaqueEngine(const nautilus::engine::Options& options)
	    : engine(options), backendName(engine.getNameOfBackend()) {
	}
	nautilus::engine::NautilusEngine engine;
	std::string backendName;
};

struct NautilusOpaqueExecutable {
	struct Entry {
		const ExportedFunction& function;
		ModuleFunction<void(const void*, void*)> call;
	};

	NautilusOpaqueExecutable(std::shared_ptr<nautilus::engine::details::ModuleState> state,
	                         std::shared_ptr<const SealedModule> sealed)
	    : state(std::move(state)), sealed(std::move(sealed)) {
		for (const auto& [name, function] : this->sealed->functions) {
			entries.emplace(name, Entry {function, {this->state, function.adapter}});
		}
	}

	/// The exported function @p name; it does not change after construction, so calls need no lock.
	const Entry& entry(NautilusStringRef name) const {
		const auto it = entries.find(view(name));
		if (it == entries.end()) {
			throw ApiError(NAUTILUS_ERROR_NOT_FOUND, "no exported function '" + std::string(view(name)) + "'");
		}
		return it->second;
	}

	std::shared_ptr<nautilus::engine::details::ModuleState> state;
	std::shared_ptr<const SealedModule> sealed;
	ByName<Entry> entries;
	/// The tiers whose code a raw function pointer was handed out for: a promotion must not free it.
	std::mutex pinnedMutex;
	std::vector<std::shared_ptr<nautilus::compiler::Executable>> pinned;
};

extern "C" {

NautilusEngineRef nautilus_engine_create(NautilusOptionsRef options) {
	return guarded<NautilusEngineRef>(nullptr, [&] {
		auto engine = reportAs(NAUTILUS_ERROR_INVALID_ARGUMENT,
		                       [&] { return std::make_unique<NautilusOpaqueEngine>(optionsOf(options)); });
		require(engine->engine.isCompiled(),
		        "engine.Compilation is false: a module built through the C API has no uncompiled form to run");
		// Fail now and not in every compile: an engine that is pinned to a backend this build lacks, or to one that
		// needs the tracer of 0.3, cannot compile anything. The options of the engine include NAUTILUS_OPTIONS.
		const auto pinned =
		    engine->engine.createModule().getOptions().getOptionOrDefault<std::string>("engine.backend", "");
		if (!pinned.empty()) {
			const auto* registry = nautilus::compiler::CompilationBackendRegistry::getInstance();
			check(registry->hasBackend(pinned), NAUTILUS_ERROR_UNAVAILABLE,
			      "engine.backend names a backend that is not available in this build");
			check(!registry->getBackend(pinned)->needs03Frontend(), NAUTILUS_ERROR_UNAVAILABLE,
			      "the backend of engine.backend cannot compile modules built through the C API");
		}
		return engine.release();
	});
}

void nautilus_engine_dispose(NautilusEngineRef engine) {
	delete engine;
}

NautilusStringRef nautilus_engine_backend_name(NautilusEngineRef engine) {
	return engine != nullptr ? borrow(engine->backendName) : NautilusStringRef {"", 0};
}

NautilusExecutableRef nautilus_engine_compile(NautilusEngineRef engine, NautilusModuleRef module,
                                              NautilusOptionsRef overrides) {
	return guarded<NautilusExecutableRef>(nullptr, [&] {
		require(engine != nullptr, "engine is NULL");
		require(module != nullptr, "module is NULL");
		auto sealed = seal(module);
		auto state = std::make_shared<nautilus::engine::details::ModuleState>();
		reportAs(NAUTILUS_ERROR_COMPILATION_FAILED, [&] {
			const auto options = engine->engine.createModule(optionsOf(overrides)).getOptions();
			engine->engine.getCompiler().compileRecorded(sealed->nir, options, state);
			// An interpreter tier runs the original callable until tier 1 is there. A recorded module has none.
			nautilus::engine::CompiledModule compiled(state);
			if (compiled.tier() == nautilus::engine::Tier::interpreted) {
				compiled.promote();
				compiled.waitForPromotion();
				if (compiled.tier() == nautilus::engine::Tier::interpreted) {
					throw ApiError(NAUTILUS_ERROR_COMPILATION_FAILED, compiled.promotionStatus().error);
				}
			}
		});
		return new NautilusOpaqueExecutable(std::move(state), std::move(sealed));
	});
}

void nautilus_executable_dispose(NautilusExecutableRef executable) {
	delete executable;
}

NautilusStatus nautilus_executable_call(NautilusExecutableRef executable, NautilusStringRef name,
                                        const NautilusScalar* args, size_t arg_count, NautilusScalar* result) {
	return status([&] {
		require(executable != nullptr, "executable is NULL");
		require(args != nullptr || arg_count == 0, "args is NULL");
		const auto& entry = executable->entry(name);
		const auto& parameters = entry.function.parameters;
		require(arg_count == parameters.size(), "the call has the wrong number of arguments");
		for (size_t i = 0; i < arg_count; ++i) {
			if (args[i].type != parameters[i]) {
				throw ApiError(NAUTILUS_ERROR_TYPE_MISMATCH, "argument " + std::to_string(i) + " is a " +
				                                                 nameOf(args[i].type) + ", the parameter a " +
				                                                 nameOf(parameters[i]));
			}
		}
		NautilusScalar value {};
		value.type = entry.function.result;
		try {
			entry.call(args, &value.as);
		} catch (const std::exception& e) {
			throw ApiError(NAUTILUS_ERROR_EXCEPTION, e.what());
		} catch (...) {
			throw ApiError(NAUTILUS_ERROR_EXCEPTION, "the compiled function threw");
		}
		if (result != nullptr) {
			*result = value;
		}
	});
}

NautilusStatus nautilus_executable_function_pointer(NautilusExecutableRef executable, NautilusStringRef name,
                                                    NautilusFunctionPointer* out) {
	return status([&] {
		require(executable != nullptr, "executable is NULL");
		require(out != nullptr, "out is NULL");
		(void) executable->entry(name);
		const auto function = std::string(view(name));
		// a function with a call or division that may throw expects the exception frame that a call through the
		// executable sets up, whether or not it does throw
		const auto throwing =
		    nautilus::compiler::nirbackend::functionsNeedingCapture(*executable->state->persistence->module);
		check(!throwing.contains(function), NAUTILUS_ERROR_MAY_THROW,
		      "the function may throw: call it with nautilus_executable_call()");
		std::shared_ptr<nautilus::compiler::Executable> tier;
		{
			const std::shared_lock<std::shared_mutex> lock(executable->state->mutex);
			tier = executable->state->executable;
		}
		auto* pointer = tier->getInvocableFunctionPtr(function);
		check(pointer != nullptr, NAUTILUS_ERROR_UNAVAILABLE, "the backend has no entry point for this function");
		const std::lock_guard<std::mutex> lock(executable->pinnedMutex);
		if (std::find(executable->pinned.begin(), executable->pinned.end(), tier) == executable->pinned.end()) {
			executable->pinned.push_back(std::move(tier));
		}
		*out = reinterpret_cast<NautilusFunctionPointer>(pointer);
	});
}

} // extern "C"
