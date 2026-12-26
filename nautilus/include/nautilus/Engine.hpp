
#pragma once

#include "nautilus/Executable.hpp"
#include "nautilus/JITCompiler.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/RuntimeBindingInfo.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/common/ExplicitExit.hpp"
#include "nautilus/common/RegionAttributes.hpp"
#include "nautilus/config.hpp"
#include "nautilus/core.hpp"
#include "nautilus/options.hpp"
#include <any>
#include <functional>
#include <memory>
#include <source_location>

#ifdef ENABLE_TRACING
#include "nautilus/CompilableFunction.hpp"
#endif

namespace nautilus::common {
class Arena;
class ArenaPool;
class ChunkPool;
class ChunkProvider;
struct ChunkPoolStats;
} // namespace nautilus::common

namespace nautilus::engine {
namespace details {

/**
 * Creates an val argument that has a correct value ref for tracing
 * @tparam Arg
 * @tparam I
 * @return val<ArgValueType>
 */
template <typename ArgValueType, size_t I>
auto createTraceableArgument() {
	auto type = tracing::TypeResolver<typename ArgValueType::raw_type>::to_type();
	auto valueRef = tracing::registerFunctionArgument(type, I);
	return val<typename ArgValueType::raw_type>(valueRef);
}

#ifdef ENABLE_TRACING

// The wrappers trace a function to its end. A `Return` (control_flow.hpp) that the NIR tracer records does not get
// here; with the 0.3 tracer it arrives as a signal and is traced as the native `return` it stands for. The bodies are
// not shared through a helper: its frame would be part of the tag of every operation.
template <size_t... Indices, typename R, typename... FunctionArguments>
std::function<void()> createFunctionWrapper(std::index_sequence<Indices...>,
                                            std::function<R(FunctionArguments...)> func) {
	return std::function([func = std::move(func)]() {
		if constexpr (std::is_void_v<R>) {
			const nautilus::details::ReturnTarget target(Type::v);
			try {
				func(details::createTraceableArgument<FunctionArguments, Indices>()...);
				tracing::traceReturnOperation(Type::v, tracing::TypedValueRef());
			} catch (const nautilus::details::ExitSignal& signal) {
				tracing::traceReturnOperation(Type::v, nautilus::details::returnedState(signal));
			}
		} else {
			constexpr auto type = tracing::TypeResolver<typename R::raw_type>::to_type();
			const nautilus::details::ReturnTarget target(type);
			try {
				auto returnValue = func(details::createTraceableArgument<FunctionArguments, Indices>()...);
				tracing::traceReturnOperation(type, returnValue.state);
			} catch (const nautilus::details::ExitSignal& signal) {
				tracing::traceReturnOperation(type, nautilus::details::returnedState(signal));
			}
		}
	});
}

template <typename R, typename... FunctionArguments>
std::function<void()> createFunctionWrapper(std::function<R(FunctionArguments...)> func) {
	return createFunctionWrapper(std::make_index_sequence<sizeof...(FunctionArguments)> {}, func);
}

// Optimized overload for raw function pointers - avoids std::function wrapper overhead
template <size_t... Indices, typename R, typename... FunctionArguments>
std::function<void()> createFunctionWrapper(std::index_sequence<Indices...>, R (*fnptr)(FunctionArguments...)) {
	[[maybe_unused]] std::size_t args = sizeof...(FunctionArguments);
	auto traceFunc = [=]() {
		if constexpr (std::is_void_v<R>) {
			const nautilus::details::ReturnTarget target(Type::v);
			try {
				fnptr(details::createTraceableArgument<FunctionArguments, Indices>()...);
				tracing::traceReturnOperation(Type::v, tracing::TypedValueRef());
			} catch (const nautilus::details::ExitSignal& signal) {
				tracing::traceReturnOperation(Type::v, nautilus::details::returnedState(signal));
			}
		} else {
			constexpr auto type = tracing::TypeResolver<typename R::raw_type>::to_type();
			const nautilus::details::ReturnTarget target(type);
			try {
				auto returnValue = fnptr(details::createTraceableArgument<FunctionArguments, Indices>()...);
				tracing::traceReturnOperation(type, returnValue.state);
			} catch (const nautilus::details::ExitSignal& signal) {
				tracing::traceReturnOperation(type, nautilus::details::returnedState(signal));
			}
		}
	};
	return traceFunc;
}

template <typename R, typename... FunctionArguments>
std::function<void()> createFunctionWrapper(R (*fnptr)(FunctionArguments...)) {
	return createFunctionWrapper(std::make_index_sequence<sizeof...(FunctionArguments)> {}, fnptr);
}

// Overload for general callables (lambdas, functors, etc.)
// This uses SFINAE to detect if F is callable but not a std::function or function pointer
template <typename F, typename = void>
struct is_std_function : std::false_type {};

template <typename R, typename... Args>
struct is_std_function<std::function<R(Args...)>> : std::true_type {};

template <typename F>
inline constexpr bool is_std_function_v = is_std_function<std::decay_t<F>>::value;

template <typename F>
inline constexpr bool is_function_pointer_v = std::is_pointer_v<F> && std::is_function_v<std::remove_pointer_t<F>>;

template <typename F>
    requires(!is_std_function_v<F> && !is_function_pointer_v<F>)
std::function<void()> createFunctionWrapper(F&& func) {
	// Convert the callable to std::function - deduction will happen at call site
	return createFunctionWrapper(std::function(std::forward<F>(func)));
}

#endif
} // namespace details

/**
 * @brief A compiled function handle returned by NautilusEngine::registerFunction().
 *
 * Wraps a CompiledModule with a single function named "execute". Callable via operator()
 * and provides access to the underlying executable for inspection (e.g. LLVM IR dumps).
 *
 * Internally uses the same module machinery as multi-function compilation, eliminating
 * the need for a separate single-function code path.
 *
 * @tparam Signature Raw function signature, e.g. int32_t(int32_t, int32_t)
 */
template <typename Signature>
class CompiledFunction;

template <typename R, typename... Args>
class CompiledFunction<R(Args...)> {
public:
	explicit CompiledFunction(CompiledModule module)
	    : module_(std::move(module)), fn_(module_.getFunction<R(Args...)>("execute")) {
	}

	CompiledFunction(const CompiledFunction&) = delete;
	CompiledFunction(CompiledFunction&&) noexcept = default;
	CompiledFunction& operator=(const CompiledFunction&) = delete;
	CompiledFunction& operator=(CompiledFunction&&) noexcept = default;

	R operator()(Args... args) const {
		return fn_(std::forward<Args>(args)...);
	}

	const compiler::Executable* getExecutable() const {
		return module_.getExecutable();
	}

	/// Statistics recorded during the compilation that produced this
	/// function, or a null shared_ptr in interpreted mode.
	std::shared_ptr<const compiler::CompilationStatistics> getStatistics() const {
		return module_.getStatistics();
	}

	/// The tier that runs the function and the state of its promotion; see CompiledModule.
	[[nodiscard]] Tier tier() const {
		return module_.tier();
	}
	[[nodiscard]] PromotionStatus promotionStatus() const {
		return module_.promotionStatus();
	}
	bool waitForPromotion(std::chrono::milliseconds timeout = std::chrono::milliseconds::max()) const {
		return module_.waitForPromotion(timeout);
	}
	bool promote() {
		return module_.promote();
	}

private:
	CompiledModule module_;
	ModuleFunction<R(Args...)> fn_;
};

/**
 * The Nautilus Engine maintains the execution context of one or multiple nautilus functions,
 * which are registered using registerFunction.
 * Depending on the provided options, these functions may be compiled using a compilation backend or are executed
 * directly.
 */
class NautilusEngine {
public:
	NautilusEngine(const Options& options = Options());

	/**
	 * @brief Create an engine whose compiler memory (arena chunks) comes from @p provider, so that an embedder can
	 * charge it to its own budget and limit it. The provider must outlive nothing: the engine keeps it alive.
	 */
	NautilusEngine(const Options& options, std::shared_ptr<common::ChunkProvider> provider);

	/**
	 * @brief Create an engine with a specific JIT compiler implementation.
	 * @param jit The JIT compiler to use (takes ownership)
	 * @param options Engine options
	 */
	NautilusEngine(std::unique_ptr<compiler::JITCompiler> jit, const Options& options = Options());

	~NautilusEngine();

	// The const Options member makes assignment impossible; allow move
	// construction so the engine can still be transferred.
	NautilusEngine(const NautilusEngine&) = delete;
	NautilusEngine& operator=(const NautilusEngine&) = delete;
	NautilusEngine(NautilusEngine&&) noexcept;
	NautilusEngine& operator=(NautilusEngine&&) noexcept = delete;

	/// Register and compile a single function pointer. Defined after NautilusModule.
	/// @param location Where this call was written; captured for free and shown on the
	/// compiled function's IR signature line and in diagnostics raised while tracing it
	/// (docs/engine.md). Note this is the registration call site, not @p fnptr's own
	/// definition -- they usually coincide but need not.
	template <typename R, is_val... FunctionArguments>
	auto registerFunction(R (*fnptr)(val<FunctionArguments>...),
	                      std::source_location location = std::source_location::current()) const;

	/// Register and compile a single std::function. Defined after NautilusModule.
	/// @param location See the function-pointer overload above.
	template <typename R, typename... FunctionArguments>
	auto registerFunction(std::function<R(val<FunctionArguments>...)> func,
	                      std::source_location location = std::source_location::current()) const;

	/**
	 * @brief Creates a new module for registering multiple functions to be compiled together.
	 *
	 * The module inherits the engine-wide option values; override the
	 * per-module subset via NautilusModule::setOption() or the overload below.
	 * @return NautilusModule builder
	 */
	NautilusModule createModule() const;

	/**
	 * @brief Creates a new module, layering @p overrides on top of the
	 * engine-wide option values.
	 * @param overrides Per-module option overrides.
	 * @return NautilusModule builder
	 */
	NautilusModule createModule(ModuleOptions overrides) const;

	/**
	 * @brief Creates a module with a name (docs/plans/nautilus-0.4/13-nir-spec.md §4.4).
	 *
	 * A named module is registered with the engine when it is compiled, so that modules compiled after it can import
	 * its functions with NautilusModule::importFunction. A name refers to one module of the engine: compiling a second
	 * module under a name that is registered fails. The name is released with the compiled module.
	 */
	NautilusModule createModule(std::string name) const;
	NautilusModule createModule(std::string name, ModuleOptions overrides) const;

	/**
	 * @brief Installs the namer that names the native addresses of a traced module (07 §3).
	 *
	 * The tracer calls it as it creates each `pointers` entry (a callee, a destructor, a thunk, a traced host address);
	 * an entry the namer names is `Portable`: it is saved by name and the module is valid in other processes. Without
	 * a namer an entry stays process-local unless `engine.pointers.buildId` finds it in a loaded ELF object.
	 * Must be called before the engine compiles its first module (`std::logic_error` otherwise), so that every module
	 * of the engine is named by one namer.
	 */
	void setSymbolNamer(SymbolNamer namer) {
		symbols_->setNamer(std::move(namer));
	}

	/// Installs the resolver that `loadModule` uses for the named entries of an image, and that modules traced here
	/// use to resolve their own named entries. Same rule as `setSymbolNamer`.
	void setSymbolResolver(SymbolResolver resolver) {
		symbols_->setResolver(std::move(resolver));
	}

	/// The compiler of the engine, for `loadModule` (docs/plans/nautilus-0.4/07-serialization.md §2).
	[[nodiscard]] const compiler::JITCompiler& getCompiler() const {
		return *jit_;
	}

	/// The compiled modules of this engine that have a name, and the links between them.
	[[nodiscard]] const std::shared_ptr<link::ModuleRegistry>& moduleRegistry() const {
		return registry_;
	}

	/// Gives the memory that compilations no longer use back to the OS (the reaction to memory pressure). Chunks in
	/// use by running compilations are unaffected; the pool refills as compilations continue.
	void trimMemory();

	/// The counters of the engine's arena chunk pool: bytes held, in use, peak, chunks trimmed.
	common::ChunkPoolStats arenaStatistics() const;

	/**
	 * @brief Blocks until no promotion of this engine's modules is queued or running (11-tiered-compilation.md §4.3).
	 *
	 * For tests, benchmarks and embedders that want every module on tier 1 before they measure or shut down. Waits on
	 * the engine's promotion service only, with no lock held that a `compile()` on another thread needs. A module of
	 * policy `manual` that was not promoted has no pending promotion. Returns false if @p timeout passed first.
	 */
	bool waitForPromotions(std::chrono::milliseconds timeout = std::chrono::milliseconds::max()) const {
		return jit_->waitForPromotions(timeout);
	}

	std::string getNameOfBackend() const {
		return jit_->getName();
	}

	bool isCompiled() const {
		// the former spelling wins if both are set, like every deprecated alias
		return options.getOptionOrDefault("engine.Compilation", options.getOptionOrDefault("engine.compilation", true));
	}

private:
	/// Declared first: modules hold it, and it outlives everything that unregisters from it.
	std::shared_ptr<link::ModuleRegistry> registry_;
	/// The namer and the resolver of the engine, shared with the options of every module it creates.
	std::shared_ptr<details::SymbolEnvironment> symbols_ = std::make_shared<details::SymbolEnvironment>();
	/**
	 * @brief The chunk pool both arena pools draw from (`engine.arena.retainedBytes` bounds what it keeps idle).
	 * Declared first: it outlives the arena pools and the compiler.
	 */
	std::unique_ptr<common::ChunkPool> chunkPool_;
	/**
	 * @brief Pool of trace arenas owned by the engine.
	 *
	 * Each compile() acquires a fresh trace arena from this pool for the
	 * duration of its tracing/IR-generation, then returns it (softReset and
	 * recycled) when done.  Because the pool is internally synchronized and
	 * hands every concurrent compile() a distinct arena, multiple threads may
	 * compile on a single shared engine without racing on a common bump
	 * allocator.  Declared before @ref jit_ so the compiler's reference
	 * remains valid throughout its lifetime.
	 */
	std::unique_ptr<common::ArenaPool> traceArenaPool_;
	/**
	 * @brief Pool of IR-graph arenas owned by the engine.
	 *
	 * Each IRGraph created during compilation acquires its arena from
	 * here and returns it on destruction (including async tier-1
	 * promotion paths in TieredJITCompiler).  Recycling chunk memory
	 * across IR graphs amortises the per-IRGraph heap allocation that
	 * would otherwise dominate compile times for tiny IRs.  Declared
	 * before @ref jit_ so the compiler's reference outlives every IR.
	 */
	std::unique_ptr<common::ArenaPool> irArenaPool_;
	std::unique_ptr<compiler::JITCompiler> jit_;
	const Options options;
};

/**
 * @brief A module that accumulates multiple named function registrations and compiles them
 * together into a single compilation unit. All registered functions share one IR graph and
 * are compiled by the same backend in one pass.
 *
 * Usage:
 * @code
 * auto module = engine.createModule();
 * module.registerFunction<val<int32_t>(val<int32_t>)>("inc", [](val<int32_t> x) { return x + 1; });
 * module.registerFunction<val<int64_t>(val<int64_t>, val<int64_t>)>("sum",
 *     [](val<int64_t> a, val<int64_t> b) { return a + b; });
 * auto compiled = module.compile();
 * auto inc = compiled.getFunction<int32_t(int32_t)>("inc");
 * auto sum = compiled.getFunction<int64_t(int64_t, int64_t)>("sum");
 * @endcode
 */
class NautilusModule {
public:
#ifdef ENABLE_TRACING
	NautilusModule(const compiler::JITCompiler& jit, bool compiled, ModuleOptions moduleOptions, std::string name = {},
	               std::shared_ptr<link::ModuleRegistry> registry = {})
	    : moduleOptions_(std::move(moduleOptions)), name_(std::move(name)), registry_(std::move(registry)), jit_(jit),
	      compiled_(compiled) {
	}
#else
	NautilusModule(const compiler::JITCompiler& /*jit*/, bool /*compiled*/, ModuleOptions moduleOptions,
	               std::string name = {}, std::shared_ptr<link::ModuleRegistry> registry = {})
	    : moduleOptions_(std::move(moduleOptions)), name_(std::move(name)), registry_(std::move(registry)) {
	}
#endif

	/// The name this module is registered under when it is compiled, or empty for an anonymous module.
	[[nodiscard]] const std::string& name() const {
		return name_;
	}

	/**
	 * @brief Declares a call to the exported function @p functionName of the compiled module @p moduleName.
	 *
	 * The returned callable is used inside the functions registered on this module, where it is traced as a call to an
	 * imported callee: it goes through an import slot that holds the exporter's current entry point, so promoting the
	 * exporter to another tier is seen by this module without recompiling it. The exporter has to be compiled before
	 * this module is; compile() links the imports and fails with a link::LinkError that names the import if the module
	 * or the function is missing, the signature is not exactly @p Signature, the export does not give the guarantees
	 * this import assumes, or the import graph would have a cycle.
	 *
	 * If the exporter is already compiled the signature is checked here, and unless @p assumed states otherwise the
	 * import assumes the guarantees the export gives. Otherwise it assumes none.
	 *
	 * @tparam Signature Raw function signature, e.g. uint64_t(uint64_t)
	 * @param assumed What the callee is assumed to guarantee (a guarantee the export does not give fails the link).
	 */
	template <typename Signature>
	ImportedFunction<Signature> importFunction(const std::string& moduleName, const std::string& functionName,
	                                           std::optional<FunctionAttributes> assumed = std::nullopt) {
		auto declaration = details::ImportBuilder<Signature>::declaration(moduleName, functionName,
		                                                                  assumed.value_or(FunctionAttributes {}));
		if (registry_) {
			if (const auto exported = details::checkImport(registry_, declaration); exported && !assumed) {
				declaration.attributes = *exported;
			}
		}
		for (const auto& existing : imports_) {
			if (existing.module == moduleName && existing.function == functionName) {
				if (existing.signature != declaration.signature) {
					throw std::runtime_error("'" + moduleName + "'.'" + functionName +
					                         "' is imported twice with different signatures");
				}
				return ImportedFunction<Signature>(registry_, moduleName, functionName, existing.attributes);
			}
		}
		imports_.push_back(declaration);
		return ImportedFunction<Signature>(registry_, moduleName, functionName, declaration.attributes);
	}

	/**
	 * @brief Declares what the exported function @p functionName guarantees to the modules that import it.
	 *
	 * Importers may assume these attributes of the function (the link fails for an import that assumes more); they are
	 * trusted, as for `invoke(attributes, function)`. A function that declares nothing guarantees nothing.
	 */
	void setFunctionAttributes(const std::string& functionName, FunctionAttributes attributes) {
		for (auto& declaration : exports_) {
			if (declaration.name == functionName) {
				declaration.attributes = attributes;
				return;
			}
		}
		throw std::runtime_error("module '" + name_ + "' has no exported function '" + functionName +
		                         "' to declare attributes of (only a named module exports)");
	}

	/**
	 * @brief Override a per-module option before compiling.
	 *
	 * The module starts from the engine-wide option values; this overrides a
	 * single value for this module only. Engine-only options (e.g.
	 * `engine.backend`) cannot be changed here because the compiler is already
	 * built.
	 */
	template <typename T>
	void setOption(const std::string& name, const T& value) {
		moduleOptions_.setOption(name, value);
	}

	/**
	 * @brief The runtime bindings this module is compiled with (docs/plans/nautilus-0.4/07-serialization.md §4).
	 *
	 * A snapshot of @p bindings: registrations added to it later are not seen. The traced functions may use only
	 * handles of this snapshot (`compile()` throws `std::invalid_argument` otherwise), and the module's code reaches
	 * each bound object at the address the snapshot holds. Replaces the registry the engine's options carried, an empty
	 * one as well.
	 */
	void setRuntimeBindings(RuntimeBindings bindings) {
		moduleOptions_.setRuntimeBindings(std::move(bindings));
	}

	/// Access this module's effective options (engine defaults + overrides).
	[[nodiscard]] const ModuleOptions& getOptions() const {
		return moduleOptions_;
	}

	/**
	 * @brief Register a function with an explicit signature (needed for lambdas).
	 * @tparam Signature The val-typed function signature, e.g. val<int32_t>(val<int32_t>)
	 * @tparam F Callable type (lambda, functor)
	 * @param name Unique name for this function in the module
	 * @param func The callable to register
	 * @param location Where this call was written (docs/engine.md).
	 */
	template <typename Signature, typename F>
	void registerFunction(const std::string& name, F&& func,
	                      std::source_location location = std::source_location::current()) {
		using function_type = std::function<Signature>;
		function_type stdFunc(std::forward<F>(func));
		registerFunction(name, std::move(stdFunc), location);
	}

	/**
	 * @brief Register a function from a std::function.
	 * @param name Unique name for this function in the module
	 * @param func The std::function to register
	 * @param location Where this call was written (docs/engine.md).
	 */
	template <typename R, typename... FunctionArguments>
	void registerFunction(const std::string& name, std::function<R(val<FunctionArguments>...)> func,
	                      [[maybe_unused]] std::source_location location = std::source_location::current()) {
		interpretedFunctions_[name] = details::interpretedFunction(func);
		declareExport<R, FunctionArguments...>(name);
#ifdef ENABLE_TRACING
		if (compiled_) {
			auto wrapper = details::createFunctionWrapper(std::move(func));
			functions_.emplace_back(name, std::move(wrapper), std::unordered_map<std::string, std::string> {}, nullptr,
			                        SourceLocation::from(location));
			functions_.back().setSignature(&details::exportSignature<R, FunctionArguments...>);
		}
#endif
	}

	/**
	 * @brief Register a function from a function pointer.
	 * @param name Unique name for this function in the module
	 * @param fnptr The function pointer to register
	 * @param location Where this call was written (docs/engine.md).
	 */
	template <typename R, is_val... FunctionArguments>
	void registerFunction(const std::string& name, R (*fnptr)(val<FunctionArguments>...),
	                      [[maybe_unused]] std::source_location location = std::source_location::current()) {
		std::function<R(val<FunctionArguments>...)> func = fnptr;
		interpretedFunctions_[name] = details::interpretedFunction(func);
		declareExport<R, FunctionArguments...>(name);
#ifdef ENABLE_TRACING
		if (compiled_) {
			auto wrapper = details::createFunctionWrapper(fnptr);
			functions_.emplace_back(name, std::move(wrapper), std::unordered_map<std::string, std::string> {}, nullptr,
			                        SourceLocation::from(location));
			functions_.back().setSignature(&details::exportSignature<R, FunctionArguments...>);
		}
#endif
	}

	/**
	 * @brief Compile all registered functions together into one compilation unit.
	 * When compilation is disabled, returns a module that interprets functions directly.
	 * @return CompiledModule with all functions accessible by name
	 */
	CompiledModule compile() {
		// from the first compile on, the namer and the resolver of the engine are fixed (07 §3)
		if (const auto& symbols = moduleOptions_.symbolEnvironment(); symbols) {
			symbols->freeze();
		}
		// A named module, or one with imports, takes part in the module registry of its engine (13 §4.4): the session
		// reserves the name now, the compilation pipeline links the imports, and the commit registers the exports.
		const bool linked = registry_ && (!name_.empty() || !imports_.empty());
#ifdef ENABLE_TRACING
		if (compiled_) {
			// Compile into a freshly created module state. Each compile() carries
			// its own IR to its own (optional, tiered) background promotion, so
			// concurrent compiles on a shared engine share no compiler-level
			// state. A tiered compiler swaps in the tier-1 executable and bumps
			// the version on this state when promotion completes.
			auto state = std::make_shared<details::ModuleState>();
			state->interpretedFunctions = std::move(interpretedFunctions_);
			if (linked) {
				details::LinkSession session(registry_, name_, std::move(exports_), std::move(imports_));
				jit_.compileModule(functions_, moduleOptions_, state);
				session.commit(state);
			} else {
				jit_.compileModule(functions_, moduleOptions_, state);
			}
			return CompiledModule(std::move(state));
		}
#endif
		CompiledModule module(std::move(interpretedFunctions_));
		if (linked) {
			// interpreted: the functions are the code importers call
			details::LinkSession session(registry_, name_, std::move(exports_), std::move(imports_));
			session.commit(module.getState());
		}
		return module;
	}

private:
	template <typename R, typename... FunctionArguments>
	void declareExport(const std::string& name) {
		if (!name_.empty()) {
			exports_.push_back(details::makeExportDeclaration<R, FunctionArguments...>(name));
		}
	}

	std::unordered_map<std::string, std::any> interpretedFunctions_;
	ModuleOptions moduleOptions_;
	std::string name_;
	std::shared_ptr<link::ModuleRegistry> registry_;
	std::vector<details::ExportDeclaration> exports_;
	std::vector<details::ImportDeclaration> imports_;
#ifdef ENABLE_TRACING
	const compiler::JITCompiler& jit_;
	bool compiled_;
	std::list<compiler::CompilableFunction> functions_;
#endif
};

inline NautilusModule NautilusEngine::createModule() const {
	return createModule(std::string {}, ModuleOptions {});
}

inline NautilusModule NautilusEngine::createModule(ModuleOptions overrides) const {
	return createModule(std::string {}, std::move(overrides));
}

inline NautilusModule NautilusEngine::createModule(std::string name) const {
	return createModule(std::move(name), ModuleOptions {});
}

inline NautilusModule NautilusEngine::createModule(std::string name, ModuleOptions overrides) const {
	auto moduleOptions = options.deriveModuleOptions();
	moduleOptions.applyOverrides(overrides);
	// the engine's symbols belong to every module it creates, whatever the overrides carried
	moduleOptions.setSymbolEnvironment(symbols_);
	return NautilusModule(*jit_, isCompiled(), std::move(moduleOptions), std::move(name), registry_);
}

namespace details {

template <typename T, typename = void>
struct raw_return_type {
	using type = void;
};

template <typename T>
struct raw_return_type<T, std::void_t<typename T::raw_type>> {
	using type = typename T::raw_type;
};

template <typename T>
using raw_return_type_t = typename raw_return_type<T>::type;

} // namespace details

template <typename R, is_val... FunctionArguments>
auto NautilusEngine::registerFunction(R (*fnptr)(val<FunctionArguments>...), std::source_location location) const {
	using RawR = details::raw_return_type_t<R>;
	auto module = createModule();
	module.registerFunction("execute", fnptr, location);
	return CompiledFunction<RawR(FunctionArguments...)>(module.compile());
}

template <typename R, typename... FunctionArguments>
auto NautilusEngine::registerFunction(std::function<R(val<FunctionArguments>...)> func,
                                      std::source_location location) const {
	using RawR = details::raw_return_type_t<R>;
	auto module = createModule();
	module.registerFunction("execute", std::move(func), location);
	return CompiledFunction<RawR(FunctionArguments...)>(module.compile());
}

} // namespace nautilus::engine
