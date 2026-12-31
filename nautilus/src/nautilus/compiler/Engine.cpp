#include "nautilus/Engine.hpp"
#include "nautilus/JITCompiler.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/common/OptionRegistry.hpp"
#include "nautilus/compiler/EnvironmentOptions.hpp"
#include "nautilus/compiler/RemovedOptions.hpp"
#include "nautilus/compiler/TieredCompiler.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/link/ModuleRegistry.hpp"
#include "nautilus/logging.hpp"
#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <limits>
#include <stdexcept>
#include <string>
#include <string_view>

namespace nautilus::engine {

NautilusModule NautilusEngine::createModule(std::string name, ModuleOptions overrides) const {
	auto moduleOptions = options.deriveModuleOptions();
	moduleOptions.applyOverrides(overrides);
	// the engine's symbols belong to every module it creates, whatever the overrides carried
	moduleOptions.setSymbolEnvironment(symbols_);
	return NautilusModule(*jit_, isCompiled(), std::move(moduleOptions), std::move(name), registry_);
}

void NautilusModule::addInterpreted(const std::string& name, std::any function, SignatureWords signature) {
	// A function is found by its name, and a backend names the code after it: the `mlir` backend ran into nothing
	// that it could call for a function without one.
	if (name.empty()) {
		throw std::invalid_argument("a function of a module needs a name");
	}
	interpretedFunctions_[name] = std::move(function);
	if (!name_.empty()) {
		exports_.push_back({name, signature(), {}});
	}
}

#ifdef ENABLE_TRACING
void NautilusModule::addTraced(const std::string& name, std::function<void()> wrapper, SignatureWords signature,
                               std::source_location location) {
	functions_.emplace_back(name, std::move(wrapper), std::unordered_map<std::string, std::string> {}, nullptr,
	                        SourceLocation::from(location));
	functions_.back().setSignature(signature);
}
#endif

CompiledModule NautilusModule::compile() {
	// from the first compile on, the namer and the resolver of the engine are fixed (07 §3)
	if (const auto& symbols = moduleOptions_.symbolEnvironment(); symbols) {
		symbols->freeze();
	}
	// A named module, or one with imports, takes part in the module registry of its engine (13 §4.4): the session
	// reserves the name now, the compilation pipeline links the imports, and the commit registers the exports.
	const bool linked = registry_ && (!name_.empty() || !imports_.empty());
	const bool shortCircuit = moduleOptions_.getOptionOrDefault("tracing.shortCircuit", false);
#ifdef ENABLE_TRACING
	if (compiled_) {
		// Compile into a freshly created module state. Each compile() carries
		// its own IR to its own (optional, tiered) background promotion, so
		// concurrent compiles on a shared engine share no compiler-level
		// state. A tiered compiler swaps in the tier-1 executable and bumps
		// the version on this state when promotion completes.
		auto state = std::make_shared<details::ModuleState>();
		state->interpretedFunctions = std::move(interpretedFunctions_);
		state->shortCircuitInterpreted = shortCircuit;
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
	module.getState()->shortCircuitInterpreted = shortCircuit;
	if (linked) {
		// interpreted: the functions are the code importers call
		details::LinkSession session(registry_, name_, std::move(exports_), std::move(imports_));
		session.commit(module.getState());
	}
	return module;
}

namespace {

std::string_view trimmed(std::string_view text) {
	const auto first = text.find_first_not_of(" \t");
	if (first == std::string_view::npos) {
		return {};
	}
	return text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

/// A value of an option that the registry knows is read as the option's type, so that `+7`, `0x10`, `TRUE` or a
/// number too large for the option are errors and not a value of another type, which the option would then ignore.
void setRegisteredOption(Options& result, const OptionSpec& spec, const std::string& key, std::string_view value) {
	nautilus::OptionValue parsed;
	try {
		parsed = parseOptionValue(spec, value);
	} catch (const std::invalid_argument& e) {
		throw RuntimeException("NAUTILUS_OPTIONS: " + std::string(e.what()));
	}
	if (const auto* integer = std::get_if<int64_t>(&parsed)) {
		if (*integer < std::numeric_limits<int>::min() || *integer > std::numeric_limits<int>::max()) {
			throw RuntimeException("NAUTILUS_OPTIONS: option " + key + " does not accept '" + std::string(value) +
			                       "': an integer option holds 32 bits");
		}
		result.setOption(key, static_cast<int>(*integer));
	} else if (const auto* flag = std::get_if<bool>(&parsed)) {
		result.setOption(key, *flag);
	} else if (const auto* decimal = std::get_if<double>(&parsed)) {
		result.setOption(key, *decimal);
	} else {
		result.setOption(key, std::get<std::string>(parsed));
	}
}

} // namespace

Options applyEnvironmentOptions(const Options& options) {
	const char* overrides = std::getenv("NAUTILUS_OPTIONS");
	if (overrides == nullptr || *overrides == '\0') {
		return options;
	}
	Options result = options;
	std::string_view rest(overrides);
	while (!rest.empty()) {
		const auto end = rest.find(';');
		const auto entry = trimmed(rest.substr(0, end));
		rest = end == std::string_view::npos ? std::string_view {} : rest.substr(end + 1);
		if (entry.empty()) {
			continue;
		}
		const auto separator = entry.find('=');
		const auto key = std::string(trimmed(entry.substr(0, separator)));
		if (separator == std::string_view::npos || key.empty()) {
			throw RuntimeException("NAUTILUS_OPTIONS entry '" + std::string(entry) + "' is not key=value");
		}
		const auto value = std::string(trimmed(entry.substr(separator + 1)));
		const auto& registry = optionRegistry();
		const auto spec = std::find_if(registry.begin(), registry.end(), [&](const auto& s) { return s.name == key; });
		if (spec != registry.end()) {
			setRegisteredOption(result, *spec, key, value);
			continue;
		}
		// An option of the application or of a plugin outside the registry: its type is the one the text looks like.
		int integer = 0;
		const auto [integerEnd, integerError] = std::from_chars(value.data(), value.data() + value.size(), integer);
		char* decimalEnd = nullptr;
		const double decimal = std::strtod(value.c_str(), &decimalEnd);
		if (value == "true" || value == "false") {
			result.setOption(key, value == "true");
		} else if (!value.empty() && integerError == std::errc() && integerEnd == value.data() + value.size()) {
			result.setOption(key, integer);
		} else if (!value.empty() && decimalEnd == value.c_str() + value.size()) {
			result.setOption(key, decimal);
		} else {
			result.setOption(key, value);
		}
	}
	return result;
}

/**
 * @brief Creates the JITCompiler for the engine.
 *
 * The TieredJITCompiler is the only compilation strategy. Single-tier
 * compilation is configured through it: `engine.backend=<x>` pins a single
 * backend (synchronous, no promotion) and `engine.tiered.backgroundPromotion=false`
 * compiles single-tier with the tier-1 backend.
 *
 * The engine-owned @p traceArenaPool is injected into the compiler so every
 * compile() acquires a fresh, recycled trace arena.  The pool is internally
 * synchronized, so a single compiler may serve concurrent compile() calls from
 * multiple threads.
 */
inline std::unique_ptr<compiler::JITCompiler> createJITCompiler(const Options& options,
                                                                common::ArenaPool& traceArenaPool) {
	compiler::warnRemovedOptions(options);
	return std::make_unique<compiler::TieredJITCompiler>(options, traceArenaPool);
}

static std::unique_ptr<common::ChunkPool> createChunkPool(const Options& options,
                                                          std::shared_ptr<common::ChunkProvider> provider) {
	common::ChunkPoolOptions poolOptions;
	auto retained =
	    options.getOptionOrDefault<int>("engine.arena.retainedBytes", static_cast<int>(poolOptions.retainedBytes));
	poolOptions.retainedBytes = retained < 0 ? 0 : static_cast<std::size_t>(retained);
	poolOptions.provider = std::move(provider);
	return std::make_unique<common::ChunkPool>(std::move(poolOptions));
}

NautilusEngine::NautilusEngine(const Options& options) : NautilusEngine(options, nullptr) {
}

NautilusEngine::NautilusEngine(const Options& options, std::shared_ptr<common::ChunkProvider> provider)
    : registry_(std::make_shared<link::ModuleRegistry>()),
      chunkPool_(createChunkPool(applyEnvironmentOptions(options), std::move(provider))),
      traceArenaPool_(std::make_unique<common::ArenaPool>(*chunkPool_)),
      jit_(createJITCompiler(applyEnvironmentOptions(options), *traceArenaPool_)),
      options(applyEnvironmentOptions(options)) {
	// from here on no extension, intrinsic or pass can be registered (04 §3.7)
	ext::ExtensionRegistry::instance().freeze();
}

NautilusEngine::NautilusEngine(std::unique_ptr<compiler::JITCompiler> jit, const Options& options)
    : registry_(std::make_shared<link::ModuleRegistry>()),
      chunkPool_(createChunkPool(applyEnvironmentOptions(options), nullptr)),
      traceArenaPool_(std::make_unique<common::ArenaPool>(*chunkPool_)), jit_(std::move(jit)),
      options(applyEnvironmentOptions(options)) {
	ext::ExtensionRegistry::instance().freeze();
}

void NautilusEngine::trimMemory() {
	chunkPool_->trim();
}

common::ChunkPoolStats NautilusEngine::arenaStatistics() const {
	return chunkPool_->stats();
}

NautilusEngine::~NautilusEngine() = default;
NautilusEngine::NautilusEngine(NautilusEngine&&) noexcept = default;

} // namespace nautilus::engine
