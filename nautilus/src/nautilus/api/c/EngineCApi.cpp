#include "nautilus/JITCompiler.hpp"
#include "nautilus/ModuleExplanation.hpp"
#include "nautilus/api/c/EngineInternal.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/compiler/backends/nir/NirRuntime.hpp"
#include "nautilus/link/ModuleRegistry.hpp"
#include "nautilus/persist/ImageLoading.hpp"
#include "nautilus/persist/Persistence.hpp"
#include <algorithm>
#include <chrono>
#include <cstddef>
#include <optional>
#include <shared_mutex>

using namespace nautilus::capi;
using nautilus::engine::CompiledModule;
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

/// Calls @p entry with arguments that are checked against its signature.
void call(const NautilusOpaqueCallable& entry, const NautilusScalar* args, size_t arg_count, NautilusScalar* result) {
	require(args != nullptr || arg_count == 0, "args is NULL");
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
		throw ApiError(NAUTILUS_ERROR_EXCEPTION, messageOf(e));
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
}

NautilusPromotionState stateOf(nautilus::engine::PromotionState state) {
	using nautilus::engine::PromotionState;
	switch (state) {
	case PromotionState::none:
		return NAUTILUS_PROMOTION_NONE;
	case PromotionState::queued:
		return NAUTILUS_PROMOTION_QUEUED;
	case PromotionState::running:
		return NAUTILUS_PROMOTION_RUNNING;
	case PromotionState::done:
		return NAUTILUS_PROMOTION_DONE;
	case PromotionState::failed:
		return NAUTILUS_PROMOTION_FAILED;
	case PromotionState::cancelled:
		return NAUTILUS_PROMOTION_CANCELLED;
	case PromotionState::skipped:
		return NAUTILUS_PROMOTION_SKIPPED;
	}
	return NAUTILUS_PROMOTION_NONE;
}

} // namespace

namespace nautilus::capi {

NautilusEngineRef
createEngine(NautilusOptionsRef options,
             const std::function<std::unique_ptr<NautilusOpaqueEngine>(const engine::Options& options)>& make) {
	return guarded<NautilusEngineRef>(nullptr, [&] {
		auto engine = reportAs(NAUTILUS_ERROR_INVALID_ARGUMENT, [&] { return make(optionsOf(options)); });
		require(engine->engine.isCompiled(),
		        "engine.compilation is false: a module built through the C API has no uncompiled form to run");
		// Fail now and not in every compile: an engine that is pinned to a backend this build lacks cannot compile
		// anything. The options of the engine include NAUTILUS_OPTIONS.
		const auto pinned =
		    engine->engine.createModule().getOptions().getOptionOrDefault<std::string>("engine.backend", "");
		if (!pinned.empty()) {
			const auto* registry = nautilus::compiler::CompilationBackendRegistry::getInstance();
			if (!registry->hasBackend(pinned)) {
				throw ApiError(NAUTILUS_ERROR_UNAVAILABLE,
				               "engine.backend is '" + pinned + "', which this build does not have");
			}
		}
		if (options != nullptr && options->resolver) {
			engine->engine.setSymbolResolver(options->resolver);
		}
		return engine.release();
	});
}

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
			throw ApiError(NAUTILUS_ERROR_LINK_FAILED, messageOf(e));
		}
	});
	return new NautilusOpaqueExecutable(std::move(state), module.functions);
}

} // namespace nautilus::capi

extern "C" {

NautilusEngineRef nautilus_engine_create(NautilusOptionsRef options) {
	return createEngine(options, [](const nautilus::engine::Options& engineOptions) {
		return std::make_unique<NautilusOpaqueEngine>(engineOptions);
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
		call(executable->entry(name), args, arg_count, result);
	});
}

NautilusCallableRef nautilus_executable_find(NautilusExecutableRef executable, NautilusStringRef name) {
	return guarded<NautilusCallableRef>(nullptr, [&] {
		require(executable != nullptr, "executable is NULL");
		return &executable->entry(name);
	});
}

size_t nautilus_executable_function_count(NautilusExecutableRef executable) {
	return executable != nullptr ? executable->ordered.size() : 0;
}

NautilusCallableRef nautilus_executable_function(NautilusExecutableRef executable, size_t index) {
	return executable != nullptr && index < executable->ordered.size() ? executable->ordered[index] : nullptr;
}

NautilusStringRef nautilus_callable_name(NautilusCallableRef callable) {
	return callable != nullptr ? borrow(callable->name) : NautilusStringRef {"", 0};
}

NautilusType nautilus_callable_result(NautilusCallableRef callable) {
	return callable != nullptr ? callable->function.result : NautilusType {NAUTILUS_TYPE_VOID};
}

size_t nautilus_callable_param_count(NautilusCallableRef callable) {
	return callable != nullptr ? callable->function.parameters.size() : 0;
}

NautilusType nautilus_callable_param(NautilusCallableRef callable, size_t index) {
	return index < nautilus_callable_param_count(callable) ? callable->function.parameters[index]
	                                                       : NautilusType {NAUTILUS_TYPE_VOID};
}

bool nautilus_callable_any_sign(NautilusCallableRef callable) {
	return callable != nullptr && callable->function.anySign;
}

NautilusStatus nautilus_callable_call(NautilusCallableRef callable, const NautilusScalar* args, size_t arg_count,
                                      NautilusScalar* result) {
	return status([&] {
		require(callable != nullptr, "callable is NULL");
		call(*callable, args, arg_count, result);
	});
}

int32_t nautilus_executable_tier(NautilusExecutableRef executable) {
	using nautilus::engine::Tier;
	if (executable == nullptr) {
		return 1;
	}
	const CompiledModule module(executable->state);
	if (module.tier() != Tier::tier0) {
		return 1;
	}
	// Functions are promoted one by one, when they are hot (20-function-tiering.md). What this API calls are the
	// adapters; the functions behind them are promoted with them and have no calls of their own to become hot by.
	return guarded<int32_t>(0, [&] {
		for (const auto* entry : executable->ordered) {
			if (module.functionStatus(entry->function.adapter).tier == Tier::tier0) {
				return 0;
			}
		}
		return executable->ordered.empty() ? 0 : 1;
	});
}

NautilusStatus nautilus_executable_promotion(NautilusExecutableRef executable, NautilusPromotionState* state,
                                             NautilusString* error) {
	return status([&] {
		require(executable != nullptr, "executable is NULL");
		require(state != nullptr, "state is NULL");
		const auto promotion = CompiledModule(executable->state).promotionStatus();
		if (error != nullptr) {
			*error = own(promotion.error);
		}
		*state = stateOf(promotion.state);
	});
}

bool nautilus_executable_promote(NautilusExecutableRef executable) {
	return guarded(false, [&] {
		require(executable != nullptr, "executable is NULL");
		return CompiledModule(executable->state).promote();
	});
}

bool nautilus_executable_wait_for_promotion(NautilusExecutableRef executable, int64_t timeout_ms) {
	return guarded(false, [&] {
		require(executable != nullptr, "executable is NULL");
		// a deadline that is too far away for the clock would lie in the past
		constexpr int64_t LONGEST_MS = int64_t {1000} * 60 * 60 * 24 * 365;
		const CompiledModule module(executable->state);
		return timeout_ms < 0 || timeout_ms > LONGEST_MS
		           ? module.waitForPromotion()
		           : module.waitForPromotion(std::chrono::milliseconds(timeout_ms));
	});
}

NautilusStatus nautilus_executable_explain(NautilusExecutableRef executable, NautilusString* out) {
	return status([&] {
		require(executable != nullptr, "executable is NULL");
		require(out != nullptr, "out is NULL");
		*out = own(CompiledModule(executable->state).explain().toString());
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
