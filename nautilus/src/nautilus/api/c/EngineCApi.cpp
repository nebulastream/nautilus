#include "nautilus/JITCompiler.hpp"
#include "nautilus/api/c/EngineInternal.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/nir/NirRuntime.hpp"
#include "nautilus/link/ModuleRegistry.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include "nautilus/persist/Persistence.hpp"
#include <algorithm>
#include <cstddef>
#include <optional>
#include <shared_mutex>

using namespace nautilus::capi;
using nautilus::engine::details::LinkSession;

namespace {

/// Keeps the errors that native functions raise during a call to the call. It may be made by a native function that has
/// raised an error itself.
struct RaisedErrors {
	std::optional<std::string> outer = nautilus::compiler::takeRaisedError();
	RaisedErrors() = default;
	RaisedErrors(const RaisedErrors&) = delete;
	RaisedErrors& operator=(const RaisedErrors&) = delete;
	~RaisedErrors() {
		(void) nautilus::compiler::takeRaisedError();
		if (outer) {
			nautilus::compiler::raiseError(std::move(*outer));
		}
	}
};

/// What another module of @p registry can import from @p module: its exported functions and their adapters.
std::vector<nautilus::engine::details::ExportDeclaration> exportsOf(const SealedModule& module) {
	std::vector<nautilus::engine::details::ExportDeclaration> exports;
	for (const auto& [name, function] : module.functions) {
		// the signature and the guarantees are taken from the compiled module
		exports.push_back({name, {}, {}});
		exports.push_back({function.adapter, {}, {}});
	}
	return exports;
}

/// A function that may throw is called through its adapter, which a module of the C++ API does not have.
void requireAdapters(const nautilus::link::ModuleRegistry& registry, const SealedModule& module) {
	for (const auto& import : module.imports) {
		if (import.captureThunk != nullptr &&
		    registry.stageOf(import.module) == nautilus::link::ModuleStage::Compiled &&
		    !registry.findExport(import.module, import.function)) {
			const auto function =
			    import.function.substr(0, import.function.size() - std::string_view(ADAPTER_SUFFIX).size());
			if (registry.findExport(import.module, function)) {
				throw ApiError(NAUTILUS_ERROR_LINK_FAILED,
				               "the function '" + function + "' of the module '" + import.module +
				                   "' can be imported with NAUTILUS_IMPORT_NO_THROW only: the module was not built "
				                   "through the C API");
			}
		}
	}
}

} // namespace

namespace nautilus::capi {

engine::ModuleOptions compileOptions(NautilusEngineRef engine, NautilusOptionsRef overrides) {
	auto options = engine->engine.createModule(optionsOf(overrides)).getOptions();
	// from the first compile on, the namer and the resolver of the engine are fixed
	options.symbolEnvironment()->freeze();
	if (overrides != nullptr && overrides->resolver) {
		options.setSymbolEnvironment(persist::withResolver(options.symbolEnvironment(), overrides->resolver));
	}
	return options;
}

void waitForCompiledTier(const std::shared_ptr<engine::details::ModuleState>& state) {
	engine::CompiledModule compiled(state);
	if (compiled.tier() == engine::Tier::interpreted) {
		compiled.promote();
		compiled.waitForPromotion();
		if (compiled.tier() == engine::Tier::interpreted) {
			throw ApiError(NAUTILUS_ERROR_COMPILATION_FAILED, compiled.promotionStatus().error);
		}
	}
}

std::shared_ptr<const nir::Module> prepareModule(std::shared_ptr<const nir::Module> nir,
                                                 const engine::ModuleOptions& options) {
	const auto& namer = options.symbolEnvironment()->namer();
	if (namer || options.getOptionOrDefault("engine.pointers.buildId", false)) {
		auto named = std::make_shared<nir::Module>(*nir);
		persist::namePointers(*named, namer, true);
		nir = std::move(named);
	}
	reportAs(NAUTILUS_ERROR_LINK_FAILED, [&] { persist::checkEnvironment(*nir, options, /*pointers=*/true); });
	return nir;
}

NautilusExecutableRef
compileLinked(NautilusEngineRef engine, const SealedModule& module,
              const std::function<void(const std::shared_ptr<engine::details::ModuleState>&)>& compile) {
	auto state = std::make_shared<engine::details::ModuleState>();
	reportAs(NAUTILUS_ERROR_COMPILATION_FAILED, [&] {
		std::optional<LinkSession> session;
		try {
			if (!module.name.empty() || !module.imports.empty()) {
				const auto& registry = engine->engine.moduleRegistry();
				requireAdapters(*registry, module);
				session.emplace(registry, module.name, exportsOf(module), module.imports);
			}
			compile(state);
			waitForCompiledTier(state);
			if (session) {
				session->commit(state);
			}
		} catch (const link::LinkError& e) {
			throw ApiError(NAUTILUS_ERROR_LINK_FAILED, e.what());
		}
	});
	return new NautilusOpaqueExecutable(std::move(state), module.functions);
}

} // namespace nautilus::capi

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
		if (options != nullptr && options->resolver) {
			engine->engine.setSymbolResolver(options->resolver);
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

NautilusStatus nautilus_engine_set_namer(NautilusEngineRef engine, NautilusSymbolNamer namer, void* user) {
	return status([&] {
		require(engine != nullptr, "engine is NULL");
		reportAs(NAUTILUS_ERROR_INVALID_STATE, [&] { engine->engine.setSymbolNamer(namerOf(namer, user)); });
	});
}

NautilusStatus nautilus_engine_set_resolver(NautilusEngineRef engine, NautilusSymbolResolver resolver, void* user) {
	return status([&] {
		require(engine != nullptr, "engine is NULL");
		reportAs(NAUTILUS_ERROR_INVALID_STATE, [&] { engine->engine.setSymbolResolver(resolverOf(resolver, user)); });
	});
}

NautilusExecutableRef nautilus_engine_compile(NautilusEngineRef engine, NautilusModuleRef module,
                                              NautilusOptionsRef overrides) {
	return guarded<NautilusExecutableRef>(nullptr, [&] {
		require(engine != nullptr, "engine is NULL");
		require(module != nullptr, "module is NULL");
		const auto sealed = seal(module);
		const auto options = compileOptions(engine, overrides);
		const auto nir = prepareModule(sealed->nir, options);
		return compileLinked(engine, *sealed, [&](const auto& state) {
			engine->engine.getCompiler().compileRecorded(nir, options, state);
		});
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
			const auto type =
			    entry.function.anySign && args[i].type == NAUTILUS_TYPE_U64 ? NAUTILUS_TYPE_I64 : args[i].type;
			if (type != parameters[i]) {
				throw ApiError(NAUTILUS_ERROR_TYPE_MISMATCH, "argument " + std::to_string(i) + " is a " +
				                                                 nameOf(args[i].type) + ", the parameter a " +
				                                                 nameOf(parameters[i]));
			}
		}
		NautilusScalar value {};
		value.type = entry.function.result;
		RaisedErrors raised;
		try {
			entry.call(args, &value.as);
		} catch (const std::exception& e) {
			throw ApiError(NAUTILUS_ERROR_EXCEPTION, e.what());
		} catch (...) {
			throw ApiError(NAUTILUS_ERROR_EXCEPTION, "the compiled function threw");
		}
		// nothing in the compiled code looked at the error of a native function
		if (auto message = nautilus::compiler::takeRaisedError()) {
			throw ApiError(NAUTILUS_ERROR_EXCEPTION, std::move(*message));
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

void nautilus_raise(NautilusStringRef message) {
	(void) status([&] { nautilus::compiler::raiseError(std::string(view(message))); });
}

} // extern "C"
