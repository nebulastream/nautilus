#include "nautilus/compiler/TieredCompiler.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Executable.hpp"
#include "nautilus/Module.hpp"
#include "nautilus/compiler/CompilationUnit.hpp"
#include "nautilus/compiler/backends/CompilationBackend.hpp"
#include "nautilus/link/LinkSession.hpp"
#include "nautilus/logging.hpp"
#include "nautilus/persist/Persistence.hpp"

#ifdef ENABLE_COMPILER

#include "nautilus/CompilableFunction.hpp"
#include "nautilus/common/CurrentException.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/ModuleCache.hpp"
#include "nautilus/compiler/PromotionService.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Semantics.hpp"
#include "nautilus/passes/FunctionSlice.hpp"
#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <mutex>
#include <optional>

namespace nautilus::compiler {

/// Appends @p statistics as one JSON line to the file named by the
/// NAUTILUS_STATISTICS_FILE environment variable, if it is set. This measures
/// an embedding application's compilations without changing how that
/// application configures nautilus.
static void appendStatisticsToFile(const CompilationStatistics& statistics) {
	const char* path = std::getenv("NAUTILUS_STATISTICS_FILE");
	if (path == nullptr || *path == '\0') {
		return;
	}
	static std::mutex fileMutex;
	const std::lock_guard<std::mutex> lock(fileMutex);
	std::ofstream out(path, std::ios::app);
	out << statistics.toJson() << '\n';
	if (!out) {
		log::warn("Could not append compilation statistics to {}", path);
	}
}

/// Reports the statistics of a compile that is done: to the log if `engine.logStatistics` is set, and to the
/// statistics file. Every path that finishes a compile ends here. Without @p unitId the report names the unit the
/// statistics record; that is looked up only for the log, because a lookup expands the statistics that are recorded
/// lazily, which a compile that reports nothing never pays for.
static void reportStatistics(const engine::Options& options, const CompilationStatistics& statistics,
                             const std::string& backend, const std::string* unitId = nullptr) {
	if (options.getOptionOrDefault("engine.logStatistics", false)) {
		std::string recorded;
		if (unitId == nullptr) {
			const auto* id = statistics.find("compilation.unitId");
			recorded = id != nullptr ? std::get<std::string>(*id) : std::string {};
			unitId = &recorded;
		}
		log::info("\n{}", statistics.formatReport(*unitId, backend));
	}
	appendStatisticsToFile(statistics);
}

namespace {

constexpr auto TIER0 = "tier0";
constexpr auto TIER1 = "tier1";

double millisecondsBetween(std::chrono::steady_clock::time_point from, std::chrono::steady_clock::time_point to) {
	return std::chrono::duration<double, std::milli>(to - from).count();
}

/// The settings of the promotion service in @p options (`engine.tiered.promotionThreads`,
/// `engine.tiered.maxQueuedPromotions`).
PromotionServiceConfig promotionServiceConfig(const engine::Options& options) {
	PromotionServiceConfig config;
	config.threads = defaultPromotionThreads();
	if (options.hasOption("engine.tiered.promotionThreads")) {
		const auto threads = options.getOptionOrDefault("engine.tiered.promotionThreads", 0);
		if (threads < 1) {
			throw RuntimeException("engine.tiered.promotionThreads must be at least 1, not " + std::to_string(threads));
		}
		config.threads = static_cast<std::size_t>(threads);
	}
	if (options.hasOption("engine.tiered.maxQueuedPromotions")) {
		const auto cap = options.getOptionOrDefault("engine.tiered.maxQueuedPromotions", 0);
		if (cap < 0) {
			throw RuntimeException("engine.tiered.maxQueuedPromotions must not be negative, not " +
			                       std::to_string(cap));
		}
		config.maxQueued = static_cast<std::size_t>(cap);
		config.bounded = true;
	}
	return config;
}

/// What the promotions of the single functions of one module compile from (20-function-tiering.md §4). The control
/// of the module holds it, for as long as the module lives: a function can get a variant long after it was promoted.
/// A module can outlive its engine, and with it `pipeline`; nothing reads this once the promotion service is gone.
struct FunctionTiering {
	const CompilationPipeline* pipeline = nullptr;
	std::string backend; ///< of tier 1
	CompilationUnitID tier0UnitId;
	std::shared_ptr<const CompilationUnit> unit;
	engine::ModuleOptions options;
	std::shared_ptr<engine::details::FunctionTable> table;
	bool specialize = false;
};

/// The part of a unit ID that names a function: its name, with what a file system may not like replaced.
std::string unitNameOf(const std::string& function) {
	std::string name = function;
	for (auto& c : name) {
		const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
		c = plain ? c : '_';
	}
	return name;
}

/// The unit that the promotion of @p function compiles: the function and what it calls, specialized for
/// @p constraints. A module of one function is its own slice.
std::shared_ptr<const CompilationUnit> sliceUnit(const FunctionTiering& source,
                                                 const engine::details::FunctionState& function,
                                                 const std::vector<passes::ParameterConstraint>& constraints,
                                                 const CompilationUnitID& unitId, CompilationStatistics& statistics) {
	const auto& module = *source.unit->module;
	if (constraints.empty() && module.functions.size() == 1) {
		return source.unit;
	}
	auto unit = std::make_shared<CompilationUnit>();
	unit->id = unitId;
	passes::SliceReport report;
	unit->module =
	    std::make_shared<const nir::Module>(passes::sliceFunction(module, function.irFunction, constraints, &report));
	unit->importLink = source.unit->importLink;
	if (!constraints.empty()) {
		statistics.set("tiering.foldedValues", static_cast<int64_t>(report.folded.values));
		statistics.set("tiering.foldedBranches", static_cast<int64_t>(report.folded.branches));
	}
	return unit;
}

/// What a variant job and its compile function share.
struct VariantPlan {
	/// What the variant requires of the arguments; the job installs the variant with them.
	std::shared_ptr<std::vector<engine::ArgumentConstraint>> constraints;
	/// The constraints come from the profile of the function: those that decide nothing are taken away first.
	bool fromProfile = false;
	size_t ordinal = 0;
};

/// Takes the constraints away that do not steer the function (20 §5.2) and makes the parameters that stay bound to a
/// constant the ones every later variant binds. False if none is left: there is nothing to specialize for.
bool keepDecisive(const FunctionTiering& source, engine::details::FunctionState& function,
                  std::vector<engine::ArgumentConstraint>& constraints) {
	std::vector<passes::ParameterConstraint> candidates;
	candidates.reserve(constraints.size());
	for (const auto& constraint : constraints) {
		candidates.push_back({constraint.parameter, constraint.low, constraint.high});
	}
	const uint32_t decisive = passes::decisiveConstraints(*source.unit->module, function.irFunction, candidates);
	std::vector<engine::ArgumentConstraint> kept;
	uint32_t shape = 0;
	for (size_t i = 0; i < constraints.size(); ++i) {
		if ((decisive >> i & 1u) != 0) {
			kept.push_back(constraints[i]);
			shape |= constraints[i].isConstant() ? 1u << constraints[i].parameter : 0u;
		}
	}
	// (no handle reads the shape before the first variant is installed)
	function.shape.store(shape, std::memory_order_relaxed);
	constraints = std::move(kept);
	return !constraints.empty();
}

/// The compile function of the job that promotes @p function or, with @p variant, compiles a variant of it.
PromotionJob::CompileFunction compileFunctionOf(std::shared_ptr<const FunctionTiering> source,
                                                engine::details::FunctionState& function,
                                                std::optional<VariantPlan> variant) {
	return [source = std::move(source), function = &function,
	        variant = std::move(variant)](const PromotionRun& run) -> std::unique_ptr<Executable> {
		const auto unitId = source->tier0UnitId + "_" + unitNameOf(function->name) +
		                    (variant ? "_variant" + std::to_string(variant->ordinal) : std::string {}) + "_tier1";
		auto statistics = std::make_shared<CompilationStatistics>();
		statistics->set("compilation.unitId", unitId);
		statistics->set("compilation.tier0UnitId", source->tier0UnitId);
		statistics->set("tier", std::string {"tier1"});
		statistics->set("tiering.function", function->name);
		statistics->set("tiering.calls", static_cast<int64_t>(function->calls.load(std::memory_order_relaxed)));
		statistics->set("promotion.queueMs", millisecondsBetween(run.submitted, run.started));
		const auto recordFailure = [&](const std::string& message) {
			statistics->set("promotion.status", std::string {"failed"});
			statistics->set("promotion.error", message);
			appendStatisticsToFile(*statistics);
		};
		std::unique_ptr<Executable> executable;
		try {
			std::vector<passes::ParameterConstraint> constraints;
			if (variant) {
				if (variant->fromProfile && !keepDecisive(*source, *function, *variant->constraints)) {
					return nullptr; // the arguments were the same on every call, and none of them matters
				}
				statistics->set("tiering.variant", engine::toString(*variant->constraints));
				for (const auto& constraint : *variant->constraints) {
					constraints.push_back({constraint.parameter, constraint.low, constraint.high});
				}
			}
			const auto unit = sliceUnit(*source, *function, constraints, unitId, *statistics);
			statistics->set("tiering.sliceFunctions", static_cast<int64_t>(unit->module->functions.size()));
			executable = source->pipeline->compileIR(unit, source->backend, source->options, statistics.get(), unitId,
			                                         &run.cancellation);
		} catch (const std::exception& e) {
			recordFailure(e.what());
			throw;
		} catch (...) {
			recordFailure(describeCurrentException());
			throw;
		}
		if (executable == nullptr) {
			return nullptr; // cancelled at a stage boundary
		}
		const auto finished = std::chrono::steady_clock::now();
		statistics->set("compilation.totalMs", millisecondsBetween(run.started, finished));
		statistics->set("promotion.compileMs", millisecondsBetween(run.started, finished));
		statistics->set("promotion.timeToTier1Ms", millisecondsBetween(run.submitted, finished));
		statistics->set("promotion.status", std::string {"done"});
		if (source->options.getOptionOrDefault("engine.logStatistics", false)) {
			log::info("\n{}", statistics->formatReport(unitId, source->backend));
		}
		appendStatisticsToFile(*statistics);
		executable->setCompilationStatistics(
		    std::static_pointer_cast<const CompilationStatistics>(std::move(statistics)));
		return executable;
	};
}

/// The signed range that an integer of @p width bits has in common with every value seen in [@p low, @p high], if
/// their sign says something: positive, not negative, or negative (20 §5.4). The class and not the range that was
/// seen, which the next call may leave.
std::optional<engine::ArgumentConstraint> signClass(uint32_t parameter, uint32_t width, int64_t low, int64_t high) {
	if (width < 8 || width > 64) {
		return std::nullopt;
	}
	const int64_t max = width == 64 ? std::numeric_limits<int64_t>::max() : (int64_t {1} << (width - 1)) - 1;
	const int64_t min = -max - 1;
	if (low < min || high > max) {
		return std::nullopt; // an unsigned value that the type does not hold as a signed one
	}
	if (low >= 1) {
		return engine::ArgumentConstraint {parameter, 1, max};
	}
	if (low >= 0) {
		return engine::ArgumentConstraint {parameter, 0, max};
	}
	if (high <= -1) {
		return engine::ArgumentConstraint {parameter, min, -1};
	}
	return std::nullopt;
}

/// The module's side of its promotions: `promote()` queues the job of the whole module, a hot function or
/// `promote(name)` that of one function, and destroying the module's state cancels them all.
class JobControl final : public engine::details::PromotionControl {
public:
	JobControl(std::shared_ptr<PromotionJob> job, std::weak_ptr<PromotionService> service, TierBackends backends,
	           std::weak_ptr<engine::details::ModuleState> module, std::shared_ptr<const FunctionTiering> functions)
	    : job_(std::move(job)), service_(std::move(service)), backends_(std::move(backends)),
	      module_(std::move(module)), functions_(std::move(functions)) {
	}
	~JobControl() override {
		job_->cancel();
		const std::lock_guard<std::mutex> lock(mutex_);
		for (const auto& entry : functionJobs_) {
			if (const auto job = entry.lock()) {
				job->cancel();
			}
		}
	}
	bool promote() override {
		const auto service = service_.lock();
		return service != nullptr && service->submit(job_);
	}
	TierBackends tierBackends() const override {
		return backends_;
	}

	bool promoteFunction(uint32_t index) override {
		const auto& source = functions_;
		const auto service = service_.lock();
		if (source == nullptr || service == nullptr || index >= source->table->functions.size()) {
			return false;
		}
		auto& function = source->table->functions[index];
		function.hot.store(true, std::memory_order_relaxed); // nothing is left to count for
		if (function.submitted.exchange(true, std::memory_order_acq_rel)) {
			return false;
		}
		if (source->table->functions.size() == 1) {
			// The only function that can be called is the module: its own job promotes it, with what belongs to
			// that (the statistics and the executable of the module, tier 0 with the optional passes, the cache).
			return service->submit(job_);
		}
		return submit(*service, std::make_shared<PromotionJob>(
		                            module_, compileFunctionOf(source, function, std::nullopt),
		                            PromotionJob::FunctionTarget {source->table, &function, nullptr, false}));
	}

	void functionHot(uint32_t index) noexcept override {
		try {
			(void) promoteFunction(index);
			const auto& source = functions_;
			if (source == nullptr || !source->specialize || index >= source->table->functions.size()) {
				return;
			}
			// The first variant is for what the counted calls had in common: an argument that had one value on every
			// call is a constant and, where a fold knows ranges, one whose values had a sign in common has that sign.
			// The job keeps of them what steers the function.
			auto& function = source->table->functions[index];
			const bool ranges = passes::rangeFolder() != nullptr;
			std::vector<engine::ArgumentConstraint> constraints;
			for (uint32_t i = 0; i < engine::details::FunctionState::MAX_PROFILED; ++i) {
				const auto& parameter = function.parameters[i];
				const auto seen = parameter.seen.load(std::memory_order_relaxed);
				if ((function.specializable >> i & 1u) == 0 || seen == 0) {
					continue;
				}
				if (seen == 1) {
					const auto value = static_cast<int64_t>(parameter.first.load(std::memory_order_relaxed));
					constraints.push_back({i, value, value});
				} else if (ranges) {
					if (const auto constraint =
					        signClass(i, function.widths[i], parameter.low.load(std::memory_order_relaxed),
					                  parameter.high.load(std::memory_order_relaxed))) {
						constraints.push_back(*constraint);
					}
				}
			}
			if (constraints.empty()) {
				return;
			}
			function.candidateRequested.store(true, std::memory_order_release);
			submitVariant(source, function, std::move(constraints), true);
		} catch (...) {
			// (a call must not fail because its function could not be queued)
		}
	}

	void variantHot(uint32_t index, const uint64_t* words) noexcept override {
		try {
			const auto& source = functions_;
			if (source == nullptr || index >= source->table->functions.size()) {
				return;
			}
			auto& function = source->table->functions[index];
			std::vector<engine::ArgumentConstraint> constraints;
			for (uint32_t i = 0; i < engine::details::FunctionState::MAX_PROFILED; ++i) {
				if ((function.shape.load(std::memory_order_relaxed) >> i & 1u) != 0) {
					const auto value = static_cast<int64_t>(words[i]);
					constraints.push_back({i, value, value});
				}
			}
			if (!constraints.empty()) {
				submitVariant(source, function, std::move(constraints), false);
			}
		} catch (...) {
		}
	}

private:
	void submitVariant(const std::shared_ptr<const FunctionTiering>& source, engine::details::FunctionState& function,
	                   std::vector<engine::ArgumentConstraint> constraints, bool fromProfile) {
		const auto service = service_.lock();
		const auto module = module_.lock();
		if (service == nullptr || module == nullptr) {
			return;
		}
		VariantPlan plan;
		plan.constraints = std::make_shared<std::vector<engine::ArgumentConstraint>>(std::move(constraints));
		plan.fromProfile = fromProfile;
		plan.ordinal = variants_.fetch_add(1, std::memory_order_relaxed);
		const auto shared = plan.constraints;
		auto compile = compileFunctionOf(source, function, std::move(plan));
		// counted until the job ends, whichever way: `PromotionService::publish` takes it back
		module->countPendingVariant(function, 1);
		(void) submit(*service, std::make_shared<PromotionJob>(
		                            module_, std::move(compile),
		                            PromotionJob::FunctionTarget {source->table, &function, shared, true}));
	}

	bool submit(PromotionService& service, const std::shared_ptr<PromotionJob>& job) {
		{
			const std::lock_guard<std::mutex> lock(mutex_);
			std::erase_if(functionJobs_, [](const std::weak_ptr<PromotionJob>& entry) { return entry.expired(); });
			functionJobs_.push_back(job);
		}
		return service.submit(job);
	}

	std::shared_ptr<PromotionJob> job_;
	std::weak_ptr<PromotionService> service_;
	TierBackends backends_;
	std::weak_ptr<engine::details::ModuleState> module_;
	std::shared_ptr<const FunctionTiering> functions_; // null for a module that is promoted only as a whole
	std::mutex mutex_;
	std::vector<std::weak_ptr<PromotionJob>> functionJobs_; // guarded by mutex_; cancelled with the module
	std::atomic<size_t> variants_ {0};
};

} // namespace

// --- TieredJITCompiler ---

TieredJITCompiler::TieredJITCompiler(engine::Options options, common::ArenaPool& traceArenaPool)
    : pipeline_(options, traceArenaPool) {
	// checked whether or not this engine promotes, so a wrong value is not found only after a configuration change
	const auto serviceConfig = promotionServiceConfig(options);
	// An explicitly selected backend pins single-tier compilation: the engine
	// compiles synchronously with exactly this backend and never promotes.
	// It takes precedence over the tier options.
	auto explicitBackend = options.getOptionOrDefault<std::string>("engine.backend", "");
	if (!explicitBackend.empty()) {
		config_.tier1.backend = explicitBackend;
		config_.backgroundPromotion = false;
		return;
	}

	// Each tier option can be set alone; the other keeps its default (11 §4.7). A backend that is not available fails
	// here, not at the first compile.
	auto* registry = CompilationBackendRegistry::getInstance();
	const auto tier0 = options.getOptionOrDefault<std::string>("engine.tier0.backend", "");
	const auto tier1 = options.getOptionOrDefault<std::string>("engine.tier1.backend", "");
	if (!tier1.empty() && !registry->hasBackend(tier1)) {
		throw RuntimeException("engine.tier1.backend: the backend '" + tier1 + "' is not available in this build");
	}
	if (!tier0.empty() && tier0 != engine::INTERPRETER_BACKEND && !registry->hasBackend(tier0)) {
		throw RuntimeException("engine.tier0.backend: the backend '" + tier0 + "' is not available in this build");
	}

	// The defaults pick from what this build actually registered, so default options keep working in reduced builds.
	config_.tier1.backend = tier1;
	if (tier1.empty()) {
		config_.tier1.backend = registry->hasBackend("mlir") ? "mlir" : registry->getDefaultBackendName();
		if (config_.tier1.backend.empty()) {
			config_.tier1.backend = "mlir";
		}
	}
	// Tier-0 preference order: asmjit, wasm (in a WebAssembly program), tbc, interpreter. The interpreter tier is
	// always available -- the module runs uncompiled until the background tier-1 promotion swaps in its executable.
	config_.tier0.backend = tier0;
	if (tier0.empty()) {
		if (registry->hasBackend("asmjit")) {
			config_.tier0.backend = "asmjit";
		} else if (registry->hasBackend("wasm")) {
			config_.tier0.backend = "wasm";
		} else if (registry->hasBackend("tbc")) {
			config_.tier0.backend = "tbc";
		} else {
			config_.tier0.backend = engine::INTERPRETER_BACKEND;
		}
	}
	// Promoting to the tier-0 backend is a no-op unless tier 0 leaves out optional passes: decided per module.
	config_.promoteOnlyForPasses = config_.tier0.backend == config_.tier1.backend;
	config_.optimizeTier0 = options.getOptionOrDefault("engine.tiered.optimizeTier0", true);
	const auto delay = options.getOptionOrDefault("engine.tiered.promotionDelayMs", 0);
	if (delay < 0) {
		throw RuntimeException("engine.tiered.promotionDelayMs must not be negative, not " + std::to_string(delay));
	}
	config_.promotionDelay = std::chrono::milliseconds(delay);

	const auto threshold = options.getOptionOrDefault(
	    "engine.tiered.hotThreshold", static_cast<int>(engine::TieredCompilationConfig::DEFAULT_HOT_THRESHOLD));
	if (threshold < 1) {
		throw RuntimeException("engine.tiered.hotThreshold must be at least 1, not " + std::to_string(threshold));
	}
	config_.hotThreshold = static_cast<uint64_t>(threshold);
	config_.specialize = options.getOptionOrDefault("engine.tiered.specialize", true);
	const auto variants =
	    options.getOptionOrDefault("engine.tiered.maxVariants", static_cast<int>(config_.maxVariants));
	if (variants < 0) {
		throw RuntimeException("engine.tiered.maxVariants must not be negative, not " + std::to_string(variants));
	}
	config_.maxVariants = static_cast<uint32_t>(variants);

	const auto promotion = options.getOptionOrDefault<std::string>("engine.tiered.promotion", "");
	if (promotion == "manual") {
		config_.policy = engine::PromotionPolicy::manual;
	} else if (promotion == "eager") {
		config_.policy = engine::PromotionPolicy::eager;
	} else if (promotion == "none") {
		// `none` is the internal target of the deprecated alias only (11 §4.4)
		throw RuntimeException("engine.tiered.promotion=none is not a policy; use engine.backend=<x> to compile "
		                       "single-tier with one backend");
	} else if (!promotion.empty() && promotion != "hot") {
		throw RuntimeException("engine.tiered.promotion does not accept '" + promotion + "'; use hot, eager or manual");
	}
	// The deprecated alias wins over its target (11 §4.7)
	if (options.hasOption("engine.tiered.backgroundPromotion")) {
		log::warn("The option 'engine.tiered.backgroundPromotion' is deprecated; use 'engine.tiered.promotion', or "
		          "'engine.backend' to compile single-tier.");
		if (!options.getOptionOrDefault("engine.tiered.backgroundPromotion", true)) {
			config_.backgroundPromotion = false;
			if (!promotion.empty()) {
				log::warn("Both 'engine.tiered.backgroundPromotion' and 'engine.tiered.promotion' are set; the "
				          "deprecated alias wins.");
			}
		}
	}
#if defined(__EMSCRIPTEN__) && !defined(__EMSCRIPTEN_PTHREADS__)
	// Nothing runs in the background without threads: the one compile there is has to do everything.
	config_.backgroundPromotion = false;
#endif
	if (config_.backgroundPromotion) {
		service_ = std::make_shared<PromotionService>(serviceConfig);
	}
}

TieredJITCompiler::TieredJITCompiler(engine::Options options, engine::TieredCompilationConfig config,
                                     common::ArenaPool& traceArenaPool)
    : pipeline_(options, traceArenaPool), config_(std::move(config)) {
	const auto serviceConfig = promotionServiceConfig(options);
	if (config_.backgroundPromotion) {
		service_ = std::make_shared<PromotionService>(serviceConfig);
	}
}

TieredJITCompiler::~TieredJITCompiler() {
	// Cancels the queued promotions and waits for the running ones, at most one compile per worker.
	if (service_) {
		service_->shutdown();
	}
}

std::unique_ptr<Executable> TieredJITCompiler::compile(wrapper_function function,
                                                       const engine::ModuleOptions& moduleOptions) const {
	static constexpr auto ROOT_FUNCTION_NAME = "execute";
	auto rootFunction = CompilableFunction(ROOT_FUNCTION_NAME, function);
	std::list<CompilableFunction> functionsToTrace;
	functionsToTrace.push_back(rootFunction);
	return compile(functionsToTrace, moduleOptions);
}

std::unique_ptr<Executable> TieredJITCompiler::compileTier(std::list<CompilableFunction>& functions,
                                                           const engine::ModuleOptions& moduleOptions,
                                                           TierPlan plan) const {
	const Frontend frontend = [&](CompilationStatistics* statistics) {
		return pipeline_.compileToIR(functions, moduleOptions, statistics);
	};
	return compileTier(frontend, moduleOptions, std::move(plan));
}

std::unique_ptr<Executable> TieredJITCompiler::compileTier(const Frontend& frontend,
                                                           const engine::ModuleOptions& moduleOptions, TierPlan plan,
                                                           const UnitReady& unitReady, CacheRequest* request) const {
	// One shared statistics object covers the entire tier compile so the
	// user's CompiledModule::getStatistics() reflects tracing + IR passes +
	// backend work in a single report.
	auto statistics = std::make_shared<CompilationStatistics>();
	const auto compilationStart = std::chrono::steady_clock::now();

	const auto unit = frontend(statistics.get());
	if (unitReady) {
		unitReady(unit, plan);
	}
	std::unique_ptr<Executable> executable;
	if (request != nullptr && plan.label == TIER1) {
		executable = request->compilePersistable(moduleOptions, *statistics, nullptr);
	}
	if (executable == nullptr) {
		executable =
		    pipeline_.compileIR(unit, plan.backend, moduleOptions, statistics.get(), {}, nullptr, plan.latencyCritical);
	}

	statistics->recordTimingMs("compilation.totalMs", compilationStart);
	if (request != nullptr) {
		request->describe(*statistics);
	}
	statistics->set("tier", plan.label);

	reportStatistics(moduleOptions, *statistics, plan.backend);

	executable->setCompilationStatistics(std::static_pointer_cast<const CompilationStatistics>(std::move(statistics)));
	return executable;
}

std::unique_ptr<Executable> TieredJITCompiler::compile(std::list<CompilableFunction>& functions,
                                                       const engine::ModuleOptions& moduleOptions) const {
	if (!config_.backgroundPromotion || config_.promoteOnlyForPasses ||
	    config_.tier0.backend == engine::INTERPRETER_BACKEND) {
		// Single-tier: compile directly with the high-performance backend.
		// The interpreter tier-0 also lands here: without a module state
		// there is nothing to run interpreted, so compile tier-1 up front.
		return compileTier(functions, moduleOptions, {config_.tier1.backend, TIER1});
	}
	// Two-tier: return the fast tier-0 executable (no module state to promote
	// into, so tier 0 is the unit's only consumer).
	return compileTier(functions, moduleOptions, {config_.tier0.backend, TIER0});
}

std::shared_ptr<PromotionJob> TieredJITCompiler::createPromotion(
    const std::shared_ptr<engine::details::ModuleState>& state, std::shared_ptr<const CompilationUnit> unit,
    const engine::ModuleOptions& moduleOptions, std::shared_ptr<CacheRequest> request) const {
	// The unit ID of the tier-1 compile is the tier-0 one plus `_tier1`: the dumps of one module sit side by side
	// and the report links its tier-0 report (11 §4.8).
	auto tier0UnitId = unit->id;
	auto options = moduleOptions;
	// Workers own no thread pool: a promotion lowers one module, and a context with a pool of its own would cost
	// `promotionThreads x hardware_concurrency` threads (11 §4.1).
	options.setOption("mlir.enableMultithreading", false);
	// The promotion runs on a worker, so its machine code has to be generated there as well. MLIR otherwise defers
	// LLVM code generation to the first lookup, which happens on the caller's thread when its ModuleFunction handle
	// re-resolves after the swap: the most expensive part of the tier-1 compile would be back on the hot path. An
	// explicit setting is kept.
	if (!options.hasOption("mlir.eager_compilation")) {
		options.setOption("mlir.eager_compilation", true);
	}
	// Tier 0 once more with the passes the caller's compile leaves out, which takes the tier-0 backend a fraction of
	// what tier 1 costs: the module does not wait for tier 1 to run a vectorized loop. This may run while the caller
	// still compiles: every compile only reads the unit.
	PromotionJob::CompileFunction optimizeTier0;
	if (config_.optimizeTier0 && !config_.promoteOnlyForPasses &&
	    config_.tier0.backend != engine::INTERPRETER_BACKEND &&
	    CompilationPipeline::leavesOutPasses(*unit, moduleOptions)) {
		optimizeTier0 = [pipeline = &pipeline_, backend = config_.tier0.backend, tier0UnitId, unit,
		                 options](const PromotionRun& run) -> std::unique_ptr<Executable> {
			auto statistics = std::make_shared<CompilationStatistics>();
			const auto unitId = tier0UnitId + "_tier0_optimized";
			statistics->set("compilation.unitId", unitId);
			statistics->set("compilation.tier0UnitId", tier0UnitId);
			statistics->set("tier", std::string {"tier0-optimized"});
			statistics->set("promotion.queueMs", millisecondsBetween(run.submitted, run.started));
			auto executable =
			    pipeline->compileOptimized(unit, backend, options, statistics.get(), unitId, &run.cancellation);
			if (executable == nullptr) {
				return nullptr; // nothing to gain, or cancelled
			}
			const auto finished = std::chrono::steady_clock::now();
			statistics->set("compilation.totalMs", millisecondsBetween(run.started, finished));
			reportStatistics(options, *statistics, backend, &unitId);
			executable->setCompilationStatistics(
			    std::static_pointer_cast<const CompilationStatistics>(std::move(statistics)));
			return executable;
		};
	}
	// Unless the module is promoted at once and as a whole, its functions are units of their own: counted by their
	// handles and promoted one by one (20-function-tiering.md §3). The job of the module keeps what they compile from.
	std::shared_ptr<FunctionTiering> functions;
	if (config_.policy != engine::PromotionPolicy::eager) {
		functions = std::make_shared<FunctionTiering>();
		functions->pipeline = &pipeline_;
		functions->backend = config_.tier1.backend;
		functions->tier0UnitId = tier0UnitId;
		functions->unit = unit;
		functions->options = options;
		functions->specialize = config_.specialize && config_.maxVariants != 0;
		functions->table = makeFunctionTable(*state, *unit->module);
		state->functions = functions->table;
	}
	const bool repeatable = request != nullptr;
	PromotionJob::CompileFunction compile =
	    [pipeline = &pipeline_, backend = config_.tier1.backend, tier0UnitId = std::move(tier0UnitId),
	     unit = std::move(unit), options = std::move(options),
	     request = std::move(request)](const PromotionRun& run) -> std::unique_ptr<Executable> {
		const auto unitId = tier0UnitId + "_tier1";
		auto statistics = std::make_shared<CompilationStatistics>();
		statistics->set("compilation.unitId", unitId);
		statistics->set("compilation.tier0UnitId", tier0UnitId);
		statistics->set("tier", std::string {"tier1"});
		statistics->set("promotion.queueMs", millisecondsBetween(run.submitted, run.started));

		const auto recordFailure = [&](const std::string& message) {
			statistics->set("promotion.status", std::string {"failed"});
			statistics->set("promotion.error", message);
			appendStatisticsToFile(*statistics);
		};
		std::unique_ptr<Executable> executable;
		try {
			if (request != nullptr) {
				executable = request->compilePersistable(options, *statistics, &run.cancellation);
			}
			if (executable == nullptr) {
				executable = pipeline->compileIR(unit, backend, options, statistics.get(), unitId, &run.cancellation);
			}
		} catch (const std::exception& e) {
			recordFailure(e.what());
			throw;
		} catch (...) {
			recordFailure(describeCurrentException());
			throw;
		}
		if (executable == nullptr) {
			return nullptr; // cancelled at a stage boundary
		}
		if (request != nullptr) {
			request->describe(*statistics);
		}
		const auto finished = std::chrono::steady_clock::now();
		statistics->set("compilation.totalMs", millisecondsBetween(run.started, finished));
		statistics->set("promotion.compileMs", millisecondsBetween(run.started, finished));
		statistics->set("promotion.timeToTier1Ms", millisecondsBetween(run.submitted, finished));
		statistics->set("promotion.status", std::string {"done"});
		reportStatistics(options, *statistics, backend, &unitId);
		executable->setCompilationStatistics(
		    std::static_pointer_cast<const CompilationStatistics>(std::move(statistics)));
		return executable;
	};
	auto job = std::make_shared<PromotionJob>(state, std::move(compile), std::move(optimizeTier0), repeatable);
	state->promotionControl = std::make_unique<JobControl>(
	    job, service_, engine::details::PromotionControl::TierBackends {config_.tier0.backend, config_.tier1.backend},
	    state, functions);
	if (config_.policy != engine::PromotionPolicy::eager) {
		service_->park(job);
	}
	return job;
}

std::shared_ptr<engine::details::FunctionTable>
TieredJITCompiler::makeFunctionTable(engine::details::ModuleState& owner, const nir::Module& module) const {
	using engine::details::FunctionState;
	auto table = std::make_shared<engine::details::FunctionTable>();
	table->owner = &owner;
	const bool specialize = config_.specialize && config_.maxVariants != 0;
	table->maxVariants = specialize ? config_.maxVariants : 0;
	const bool counted = config_.policy == engine::PromotionPolicy::hot;
	for (uint32_t f = 0; f < module.functions.size(); ++f) {
		const auto& record = module.functions[f];
		if (record.visibility != static_cast<uint8_t>(nir::Visibility::Exported)) {
			continue; // not callable through a handle: it is promoted with the functions that call it
		}
		auto& function = table->functions.emplace_back();
		function.name = std::string(module.name(record.nameId));
		function.index = static_cast<uint32_t>(table->functions.size() - 1);
		function.irFunction = f;
		if (specialize) {
			const auto& signature = module.signatures[record.signature];
			for (uint32_t i = 0; i < signature.paramCount && i < FunctionState::MAX_PROFILED; ++i) {
				const auto type = nir::typeOf(module.paramType(signature, i));
				if (type == nir::TypeId::Bool || nir::isInteger(type)) {
					function.specializable |= 1u << i;
					function.widths[i] =
					    static_cast<uint8_t>(type == nir::TypeId::Bool ? 1 : nir::semantics::widthOf(type));
				}
			}
		}
		if (counted) {
			function.hotAt.store(std::max<uint64_t>(1, config_.hotThreshold), std::memory_order_relaxed);
			function.variantAt.store(std::max<uint64_t>(1, config_.hotThreshold), std::memory_order_relaxed);
		}
	}
	return table;
}

void TieredJITCompiler::compileModule(std::list<CompilableFunction>& functions,
                                      const engine::ModuleOptions& moduleOptions,
                                      std::shared_ptr<engine::details::ModuleState> state) const {
	if (cache_ != nullptr) {
		compileCached(functions, moduleOptions, state);
		return;
	}
	const Frontend frontend = [&](CompilationStatistics* statistics) {
		return pipeline_.compileToIR(functions, moduleOptions, statistics);
	};
	compileModuleFrom(frontend, moduleOptions, std::move(state));
}

void TieredJITCompiler::compileCached(std::list<CompilableFunction>& functions,
                                      const engine::ModuleOptions& moduleOptions,
                                      const std::shared_ptr<engine::details::ModuleState>& state) const {
	const auto request = beginRequest(functions, moduleOptions);
	// what the front end records goes into the report of the first tier
	CompilationStatistics front;
	std::shared_ptr<const CompilationUnit> unit;
	auto module = request->findBeforeTracing();
	if (module == nullptr) {
		unit = pipeline_.compileToIR(functions, moduleOptions, &front);
		module = unit->persistence;
	}
	compileConverted(request, module, unit, front, moduleOptions, state);
}

std::shared_ptr<CacheRequest> TieredJITCompiler::beginRequest(const std::list<CompilableFunction>& functions,
                                                              const engine::ModuleOptions& moduleOptions) const {
	const bool twoBackends = config_.backgroundPromotion && !config_.promoteOnlyForPasses;
	return cache_->begin(functions, moduleOptions, twoBackends ? config_.tier0.backend : std::string {},
	                     config_.tier1.backend);
}

void TieredJITCompiler::compileConverted(const std::shared_ptr<CacheRequest>& request,
                                         const std::shared_ptr<const persist::Persistence>& module,
                                         const std::shared_ptr<const CompilationUnit>& unit,
                                         const CompilationStatistics& front, const engine::ModuleOptions& moduleOptions,
                                         const std::shared_ptr<engine::details::ModuleState>& state) const {
	// The registry gets a module that was neither traced nor compiled as from a compile; its imports are bundled, so it
	// links to nothing. The front end and `unitFromNir` do this for the modules that pass through them.
	const auto linkStored = [&] {
		auto* session = engine::details::LinkSession::current();
		if (unit != nullptr || session == nullptr) {
			return;
		}
		auto linked = std::make_shared<nir::Module>(*module->module);
		(void) link::prepareModule(*session, *linked);
		link::noteCompiledModule(*session, std::move(linked));
	};
	if (request->findInProcess(module, state)) {
		promoteAgain(*state);
		linkStored();
		return;
	}
	const auto owner = request->ownerState(state);
	const auto found = request->findStructural(module);
	std::string rejected;
	if (installPayload(found->module, found, moduleOptions, *owner, rejected, request.get())) {
		request->payloadInstalled();
		linkStored();
		owner->compileOptions = std::make_shared<const engine::ModuleOptions>(moduleOptions);
		request->publish(owner);
		return;
	}
	request->payloadTried(module, rejected);
	const Frontend frontend = [&](CompilationStatistics* statistics) {
		if (unit == nullptr) {
			return pipeline_.unitFromNir(module->module, module, statistics);
		}
		if (statistics != nullptr) {
			for (const auto& [key, value] : front) {
				statistics->set(key, value);
			}
		}
		return unit;
	};
	compileModuleFrom(frontend, moduleOptions, owner, request);
	request->publish(owner);
}

bool TieredJITCompiler::installPayload(const std::shared_ptr<const void>& module,
                                       const std::shared_ptr<const void>& persistence,
                                       const engine::ModuleOptions& moduleOptions, engine::details::ModuleState& state,
                                       std::string& reason, const CacheRequest* request) const {
	const auto info = std::static_pointer_cast<const persist::Persistence>(persistence);
	if (info->artifact == nullptr) {
		reason = info->payloadRejected;
		return false;
	}
	if (info->module != module) {
		reason = "module"; // functions were added to the module of the image (the adapters of the C API)
		return false;
	}
	auto statistics = std::make_shared<CompilationStatistics>();
	const auto start = std::chrono::steady_clock::now();
	auto loaded = CompilationPipeline::loadPayload(info->module, *info->artifact, config_.tier1.backend, moduleOptions,
	                                               statistics.get());
	if (loaded.executable == nullptr) {
		reason = std::move(loaded.reason);
		return false;
	}
	statistics->set("artifact.loaded", int64_t {1});
	statistics->set("artifact.payload", int64_t {1});
	statistics->set("tier", std::string {"tier1"});
	statistics->recordTimingMs("compilation.totalMs", start);
	if (request != nullptr) {
		request->describe(*statistics);
	}
	const std::string unitId = "payload";
	reportStatistics(moduleOptions, *statistics, config_.tier1.backend, &unitId);
	loaded.executable->setCompilationStatistics(
	    std::static_pointer_cast<const CompilationStatistics>(std::move(statistics)));
	state.persistence = info;
	state.setInitialExecutable(std::move(loaded.executable), engine::Tier::tier1);
	return true;
}

void TieredJITCompiler::compileLoaded(std::shared_ptr<const void> module, std::shared_ptr<const void> persistence,
                                      const engine::ModuleOptions& moduleOptions,
                                      std::shared_ptr<engine::details::ModuleState> state) const {
	// a payload is tier-1 code: with one there is no tier 0 and nothing to promote (08-caching.md §5)
	std::string rejected;
	if (installPayload(module, persistence, moduleOptions, *state, rejected)) {
		state->compileOptions = std::make_shared<const engine::ModuleOptions>(moduleOptions);
		return;
	}
	const Frontend frontend = [&](CompilationStatistics* statistics) {
		auto unit =
		    pipeline_.unitFromNir(std::static_pointer_cast<const nir::Module>(module),
		                          std::static_pointer_cast<const persist::Persistence>(persistence), statistics);
		if (statistics != nullptr && !rejected.empty()) {
			statistics->set("cache.payloadRejected", rejected);
		}
		return unit;
	};
	compileModuleFrom(frontend, moduleOptions, std::move(state));
}

void TieredJITCompiler::compileRecorded(std::shared_ptr<const void> module, const engine::ModuleOptions& moduleOptions,
                                        std::shared_ptr<engine::details::ModuleState> state) const {
	if (cache_ != nullptr) {
		// it was recorded already, so a caller's key has nothing to save
		static const std::list<CompilableFunction> untraced;
		const auto request = beginRequest(untraced, moduleOptions);
		CompilationStatistics front;
		const auto unit = pipeline_.unitFromRecording(module, moduleOptions, &front);
		compileConverted(request, unit->persistence, unit, front, moduleOptions, state);
		return;
	}
	const Frontend frontend = [&](CompilationStatistics* statistics) {
		return pipeline_.unitFromRecording(module, moduleOptions, statistics);
	};
	compileModuleFrom(frontend, moduleOptions, std::move(state));
}

void TieredJITCompiler::compileModuleFrom(const Frontend& frontend, const engine::ModuleOptions& moduleOptions,
                                          std::shared_ptr<engine::details::ModuleState> state,
                                          const std::shared_ptr<CacheRequest>& request) const {
	state->compileOptions = std::make_shared<const engine::ModuleOptions>(moduleOptions);
	if (!config_.backgroundPromotion) {
		// Single-tier: compile directly with the high-performance backend, no promotion.
		state->setInitialExecutable(compileTier(
		                                frontend, moduleOptions, {config_.tier1.backend, TIER1},
		                                [&](const std::shared_ptr<const CompilationUnit>& unit, TierPlan&) {
			                                state->persistence = unit->persistence;
		                                },
		                                request.get()),
		                            engine::Tier::tier1);
		return;
	}
	const bool eager = config_.policy == engine::PromotionPolicy::eager;
	if (config_.tier0.backend == engine::INTERPRETER_BACKEND) {
		// Interpreter tier-0: leave the executable null so ModuleFunction
		// invokes the original callables directly, and only trace for
		// the background tier-1 promotion. When the promotion completes, the
		// executable swap and version bump re-resolve all function handles.
		auto unit = frontend(nullptr);
		state->persistence = unit->persistence;
		auto job = createPromotion(state, std::move(unit), moduleOptions, request);
		if (eager) {
			submitEager(job);
		}
		return;
	}
	// Two-tier: fast tier-0 now, then promote to tier-1 in the background from the same unit. With the policy `eager`
	// the promotion is queued as soon as the unit exists, before the tier-0 code generation: both compiles only read
	// it.
	std::shared_ptr<PromotionJob> job;
	auto tier0 = compileTier(
	    frontend, moduleOptions, {config_.tier0.backend, TIER0, /*latencyCritical=*/true},
	    [&](const std::shared_ptr<const CompilationUnit>& unit, TierPlan& plan) {
		    // the tiers share the module, so the state keeps one more reference to what the front end recorded (07 §2)
		    state->persistence = unit->persistence;
		    if (config_.promoteOnlyForPasses && !CompilationPipeline::leavesOutPasses(*unit, moduleOptions)) {
			    plan = {config_.tier1.backend, TIER1};
			    return;
		    }
		    job = createPromotion(state, unit, moduleOptions, request);
		    if (eager) {
			    submitEager(job);
		    }
	    },
	    request.get());
	{
		// Install tier 0 only while no tier 1 is: the promotion may have finished first, and then tier 0 is
		// dropped. Installing it does not bump the version -- no handle exists before compileModule returns, and
		// new handles start unresolved (§4.5).
		const std::unique_lock<std::shared_mutex> lock(state->mutex);
		if (state->version.load(std::memory_order_acquire) == 0) {
			state->setInitialExecutable(std::move(tier0), job == nullptr ? engine::Tier::tier1 : engine::Tier::tier0);
		}
	}
	tier0.reset(); // a tier-0 executable that lost against tier 1 is freed here, outside the lock
}

void TieredJITCompiler::promoteAgain(engine::details::ModuleState& state) const {
	if (config_.policy != engine::PromotionPolicy::eager) {
		return;
	}
	auto& owner = state.promotionState();
	{
		const std::lock_guard<std::mutex> lock(owner.promotionMutex);
		if (owner.promotion.state != engine::PromotionState::skipped &&
		    owner.promotion.state != engine::PromotionState::failed) {
			return;
		}
	}
	if (owner.promotionControl != nullptr) {
		(void) owner.promotionControl->promote(); // does nothing for a job that has failed too often
	}
}

void TieredJITCompiler::submitEager(const std::shared_ptr<PromotionJob>& job) const {
	(void) service_->submit(job, config_.promotionDelay);
}

bool TieredJITCompiler::waitForPromotions(std::chrono::milliseconds timeout) const {
	return service_ == nullptr || service_->waitIdle(timeout);
}

bool TieredJITCompiler::allPromotionsComplete() const {
	return service_ == nullptr || service_->idle();
}

size_t TieredJITCompiler::promotionWorkerCount() const {
	return service_ == nullptr ? 0 : service_->workerCount();
}

std::string TieredJITCompiler::getName() const {
	if (!config_.backgroundPromotion || config_.promoteOnlyForPasses) {
		// Single-tier mode reports the bare backend name so callers of
		// NautilusEngine::getNameOfBackend() can gate on it directly.
		return config_.tier1.backend;
	}
	return "tiered(" + config_.tier0.backend + "," + config_.tier1.backend + ")";
}

const engine::Options& TieredJITCompiler::getOptions() const {
	return pipeline_.getOptions();
}

} // namespace nautilus::compiler

#else

#include "nautilus/exceptions/RuntimeException.hpp"

namespace nautilus::compiler {

TieredJITCompiler::TieredJITCompiler(engine::Options, common::ArenaPool& traceArenaPool)
    : pipeline_(engine::Options(), traceArenaPool) {
}
TieredJITCompiler::TieredJITCompiler(engine::Options, engine::TieredCompilationConfig,
                                     common::ArenaPool& traceArenaPool)
    : pipeline_(engine::Options(), traceArenaPool) {
}
TieredJITCompiler::~TieredJITCompiler() = default;
std::unique_ptr<Executable> TieredJITCompiler::compile(wrapper_function, const engine::ModuleOptions&) const {
	throw RuntimeException("Jit not initialised");
}
std::unique_ptr<Executable> TieredJITCompiler::compile(std::list<CompilableFunction>&,
                                                       const engine::ModuleOptions&) const {
	throw RuntimeException("Jit not initialised");
}
void TieredJITCompiler::compileModule(std::list<CompilableFunction>&, const engine::ModuleOptions&,
                                      std::shared_ptr<engine::details::ModuleState>) const {
	throw RuntimeException("Jit not initialised");
}
void TieredJITCompiler::compileLoaded(std::shared_ptr<const void>, std::shared_ptr<const void>,
                                      const engine::ModuleOptions&,
                                      std::shared_ptr<engine::details::ModuleState>) const {
	throw RuntimeException("Jit not initialised");
}
void TieredJITCompiler::compileRecorded(std::shared_ptr<const void>, const engine::ModuleOptions&,
                                        std::shared_ptr<engine::details::ModuleState>) const {
	throw RuntimeException("Jit not initialised");
}
bool TieredJITCompiler::waitForPromotions(std::chrono::milliseconds) const {
	return true;
}
bool TieredJITCompiler::allPromotionsComplete() const {
	return true;
}
size_t TieredJITCompiler::promotionWorkerCount() const {
	return 0;
}
std::string TieredJITCompiler::getName() const {
	return "";
}
const engine::Options& TieredJITCompiler::getOptions() const {
	return pipeline_.getOptions();
}

} // namespace nautilus::compiler

#endif
