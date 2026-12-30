#include "nautilus/common/OptionRegistry.hpp"
#include "nautilus/common/FloatText.hpp"
#include <algorithm>
#include <charconv>
#include <cstring>
#include <stdexcept>

namespace nautilus {

const std::vector<OptionSpec>& optionRegistry() {
	// Generated from the table of docs/options.md; the doc-check test keeps the two in step.
	static const std::vector<OptionSpec> registry = {
	    {"engine.compilation", OptionType::Bool, "true", false, {}},
	    {"engine.backend", OptionType::String, "", false, {"mlir", "cpp", "tbc", "asmjit", "cuda", "metal"}},
	    {"engine.tier0.backend", OptionType::String, "", false, {}},
	    {"engine.tier1.backend", OptionType::String, "", false, {}},
	    {"engine.tiered.promotion", OptionType::String, "hot", false, {"hot", "eager", "manual", "none"}},
	    {"engine.tiered.hotThreshold", OptionType::Int, "32", false, {}},
	    {"engine.tiered.specialize", OptionType::Bool, "true", false, {}},
	    {"engine.tiered.maxVariants", OptionType::Int, "2", false, {}},
	    {"engine.tiered.promotionThreads", OptionType::Int, "", false, {}},
	    {"engine.tiered.maxQueuedPromotions", OptionType::Int, "", false, {}},
	    {"engine.tiered.optimizeTier0", OptionType::Bool, "true", false, {}},
	    {"engine.tiered.promotionDelayMs", OptionType::Int, "0", false, {}},
	    {"engine.cache.directory", OptionType::String, "", false, {}},
	    {"engine.cache.key", OptionType::String, "", false, {}},
	    {"engine.cache.maxBytes", OptionType::Int, "1073741824", false, {}},
	    {"engine.cache.memoryEntries", OptionType::Int, "1024", false, {}},
	    {"engine.cache.memoryBytes", OptionType::Int, "268435456", false, {}},
	    {"engine.cache.waitMs", OptionType::Int, "10000", false, {}},
	    {"engine.cache.acrossBuilds", OptionType::Bool, "false", false, {}},
	    {"engine.cache.relink", OptionType::Bool, "false", false, {}},
	    {"engine.mlir.targetCpu", OptionType::String, "host", true, {}},
	    {"engine.normalizeFunctionNames", OptionType::Bool, "false", false, {}},
	    {"engine.foldStaticConstants", OptionType::Bool, "true", true, {}},
	    {"engine.demangleFunctionNames", OptionType::Bool, "true", false, {}},
	    {"engine.resolveFunctionNames", OptionType::Bool, "", false, {}},
	    {"engine.pointers.buildId", OptionType::Bool, "false", false, {}},
	    {"engine.logStatistics", OptionType::Bool, "false", false, {}},
	    {"ir.exceptionStatistics", OptionType::Bool, "false", false, {}},
	    {"ir.expandExtensions", OptionType::Bool, "true", true, {}},
	    {"ir.extensionTraits", OptionType::Bool, "true", true, {}},
	    {"engine.checkDeclarations", OptionType::Bool, "false", false, {}},
	    {"engine.arena.retainedBytes", OptionType::Int, "8388608", false, {}},
	    {"dump.all", OptionType::Bool, "false", false, {}},
	    {"dump.copySites", OptionType::Bool, "false", false, {}},
	    {"dump.after_nir_tracing", OptionType::Bool, "false", false, {}},
	    {"dump.after_nir_conversion", OptionType::Bool, "false", false, {}},
	    {"dump.after_nir_passes", OptionType::Bool, "false", false, {}},
	    {"dump.after_each_nir_pass", OptionType::Bool, "false", false, {}},
	    {"dump.after_nir_legalization", OptionType::Bool, "false", false, {}},
	    {"tracing.verifyNir", OptionType::Bool, "false", false, {}},
	    {"tracing.nirAttributesFile", OptionType::String, "", false, {}},
	    {"tracing.continueAfterMerge", OptionType::Bool, "true", false, {}},
	    {"tracing.checkOperands", OptionType::Bool, "true", false, {}},
	    {"tracing.checkDivergence", OptionType::Bool, "true", false, {}},
	    {"tracing.exploreSeed", OptionType::Int, "0", false, {}},
	    {"tracing.followAfterMerge", OptionType::String, "purpose", false, {"purpose", "always"}},
	    {"tracing.followSteering", OptionType::String, "none", false, {"none", "cycles", "operations"}},
	    {"tracing.shortCircuit", OptionType::Bool, "false", false, {}},
	    {"tracing.unwindPausedPasses", OptionType::Bool, "false", false, {}},
	    {"tracing.forceConstructRestarts", OptionType::Bool, "false", false, {}},
	    {"tracing.sourceLocations", OptionType::Bool, "false", false, {}},
	    {"tracing.diagnostics.maxPasses", OptionType::Int, "256", false, {}},
	    {"tracing.diagnostics.replayedOperations", OptionType::Int, "100000", false, {}},
	    {"engine.diagnostics", OptionType::String, "off", false, {"off", "text", "json"}},
	    {"dump.after_mlir_generation", OptionType::Bool, "false", false, {}},
	    {"dump.after_mlir_lowering", OptionType::Bool, "false", false, {}},
	    {"dump.after_llvm_generation", OptionType::Bool, "false", false, {}},
	    {"dump.after_cpp_generation", OptionType::Bool, "false", false, {}},
	    {"dump.after_tbc_generation", OptionType::Bool, "false", false, {}},
	    {"dump.after_asmjit_generation", OptionType::Bool, "false", false, {}},
	    {"dump.after_asmjit_assembly", OptionType::Bool, "false", false, {}},
	    {"dump.console", OptionType::Bool, "false", false, {}},
	    {"dump.file", OptionType::Bool, "true", false, {}},
	    {"dump.graph", OptionType::Bool, "false", false, {}},
	    {"dump.graph.type", OptionType::String, "graphviz", false, {"mermaid", "graphviz"}},
	    {"dump.graph.full", OptionType::Bool, "false", false, {}},
	    {"ir.runPasses", OptionType::Bool, "true", true, {}},
	    {"ir.runOptimizationPasses", OptionType::Bool, "", true, {}},
	    {"ir.enableLICM", OptionType::Bool, "false", true, {}},
	    {"ir.enableStrengthReduction", OptionType::Bool, "false", true, {}},
	    {"ir.inline", OptionType::Bool, "false", true, {}},
	    {"ir.inline.maxInsts", OptionType::Int, "64", true, {}},
	    {"ir.inline.crossModule", OptionType::Bool, "true", true, {}},
	    {"simd.vectorize", OptionType::Bool, "false", true, {}},
	    {"simd.vectorize.noOverlap", OptionType::Bool, "false", true, {}},
	    {"simd.vectorize.groupUpdates", OptionType::Bool, "false", true, {}},
	    {"simd.isa", OptionType::String, "auto", true, {"auto", "avx2", "neon", "scalar", "calls"}},
	    {"ir.maxPipelineIterations", OptionType::Int, "4", true, {}},
	    {"optimizationLevel", OptionType::Int, "", true, {}},
	    {"debug", OptionType::Bool, "false", true, {}},
	    {"perf", OptionType::Bool, "false", false, {}},
	    {"perf.sample", OptionType::Bool, "false", false, {}},
	    {"mlir.enableMultithreading", OptionType::Bool, "false", false, {}},
	    {"mlir.enableIntrinsics", OptionType::Bool, "true", true, {}},
	    {"mlir.inline_invoke_calls", OptionType::Bool, "false", true, {}},
	    {"mlir.eager_compilation", OptionType::Bool, "false", false, {}},
	    {"mlir.passPipeline", OptionType::String, "", true, {}},
	    {"llvm.passPipeline", OptionType::String, "", true, {}},
	    {"tbc.mode", OptionType::String, "auto", true, {"interp", "jit", "auto"}},
	    {"tbc.dispatch", OptionType::String, "auto", false, {"auto", "tailcall", "goto", "switch"}},
	    {"tbc.stackSizeKb", OptionType::Int, "1024", false, {}},
	    {"asmjit.enableIntrinsics", OptionType::Bool, "true", true, {}},
	    {"asmjit.enablePostRAPeephole", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableBranchFusion", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableConstFolding", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableSelectCmov", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableLazyNarrowing", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableAddressFusion", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableInlining", OptionType::Bool, "true", true, {}},
	    {"asmjit.inliningMaxOperations", OptionType::Int, "24", true, {}},
	    {"asmjit.enableLoopRotation", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableInvariantHoisting", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableLoadFolding", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableCounterWidening", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableConstantDivision", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableIfConversion", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableTailDuplication", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableBranchThreading", OptionType::Bool, "true", true, {}},
	    {"asmjit.enableBmi2", OptionType::Bool, "true", true, {}},
	    {"specialization.foldAssumptions", OptionType::Bool, "true", true, {}},
	    {"specialization.enabled", OptionType::Bool, "true", false, {}},
	    {"specialization.background", OptionType::Bool, "true", false, {}},
	    {"specialization.warmupCalls", OptionType::Int, "1000", false, {}},
	    {"specialization.deoptimizationThreshold", OptionType::Int, "16", false, {}},
	    {"specialization.maxSpecializations", OptionType::Int, "8", false, {}},
	    {"dump.after_gpu_partition", OptionType::Bool, "false", false, {}},
	    {"dump.after_gpu_generation", OptionType::Bool, "false", false, {}},
	    {"gpu.device", OptionType::String, "auto", true, {"auto", "cuda", "metal", "cpu", "emulator"}},
	    {"gpu.fastMath", OptionType::Bool, "false", true, {}},
	    {"gpu.codegenOnly", OptionType::Bool, "false", true, {}},
	    {"gpu.kernelTiming", OptionType::Bool, "false", true, {}},
	    {"gpu.metal.bufferSize", OptionType::Int, "0", true, {}},
	};
	return registry;
}

namespace {

std::optional<OptionValue> mapUnchanged(const OptionValue& v) {
	return v;
}

std::optional<OptionValue> mapBackgroundPromotion(const OptionValue& v) {
	if (auto* b = std::get_if<bool>(&v)) {
		if (!*b) {
			return OptionValue(std::string("none"));
		}
		return std::nullopt;
	}
	throw std::invalid_argument("engine.tiered.backgroundPromotion is a boolean");
}

const OptionSpec* find(const std::vector<OptionSpec>& registry, std::string_view name) {
	for (auto& s : registry) {
		if (s.name == name) {
			return &s;
		}
	}
	return nullptr;
}

OptionValue coerce(const OptionSpec& spec, const OptionValue& v) {
	auto bad = [&]() -> OptionValue {
		throw std::invalid_argument("option " + std::string(spec.name) + " has the wrong type");
	};
	switch (spec.type) {
	case OptionType::Bool:
		return std::holds_alternative<bool>(v) ? v : bad();
	case OptionType::Int:
		if (auto* i = std::get_if<int64_t>(&v)) {
			return *i;
		}
		return bad();
	case OptionType::Double:
		if (auto* d = std::get_if<double>(&v)) {
			return *d;
		}
		if (auto* i = std::get_if<int64_t>(&v)) {
			return static_cast<double>(*i);
		}
		return bad();
	case OptionType::String: {
		auto* s = std::get_if<std::string>(&v);
		if (s == nullptr) {
			return bad();
		}
		if (!spec.allowed.empty() && std::find(spec.allowed.begin(), spec.allowed.end(), *s) == spec.allowed.end()) {
			throw std::invalid_argument("option " + std::string(spec.name) + " does not accept '" + *s + "'" +
			                            (*s == "bc" ? "; the bc backend was removed in 0.4, use tbc" : ""));
		}
		return v;
	}
	}
	return bad();
}

void put32(std::vector<uint8_t>& out, uint32_t v) {
	for (int i = 0; i < 4; ++i) {
		out.push_back(static_cast<uint8_t>(v >> (8 * i)));
	}
}
void put64(std::vector<uint8_t>& out, uint64_t v) {
	for (int i = 0; i < 8; ++i) {
		out.push_back(static_cast<uint8_t>(v >> (8 * i)));
	}
}

} // namespace

const std::vector<DeprecatedAlias>& deprecatedAliases() {
	static const std::vector<DeprecatedAlias> aliases = {
	    {"engine.Compilation", "engine.compilation", mapUnchanged},
	    {"engine.tiered.backgroundPromotion", "engine.tiered.promotion", mapBackgroundPromotion},
	    {"engine.Blob.CacheDir", "engine.cache.directory", mapUnchanged},
	    {"engine.Blob.CacheKey", "engine.cache.key", mapUnchanged},
	};
	return aliases;
}

const std::vector<RemovedOption>& removedOptions() {
	static constexpr std::string_view onePipeline = "NIR is the only pipeline";
	static constexpr std::string_view conversion = "the conversion always does this work";
	static constexpr std::string_view lowering = "the lowering of tbc always does this";
	static const std::vector<RemovedOption> removed = {
	    {"tracing.nirTracer", onePipeline},
	    {"tracing.nirChain", onePipeline},
	    {"dump.after_tracing", "use dump.after_nir_tracing"},
	    {"dump.after_ir_creation", "use dump.after_nir_conversion"},
	    {"ir.disableConstantFolding", conversion},
	    {"ir.disableAlgebraicSimplification", conversion},
	    {"ir.disableConstantBranchFolding", conversion},
	    {"ir.disableEmptyBlockElimination", conversion},
	    {"ir.disableBlockMerging", conversion},
	    {"ir.disableDeadCodeElimination", conversion},
	    {"ir.disableBlockArgumentPruning", conversion},
	    {"ir.disableAttributeInference", conversion},
	    {"ir.enableLocalCSE", conversion},
	    {"tbc.registerAllocator", lowering},
	    {"tbc.coalescing", lowering},
	    {"tbc.superinstructions", lowering},
	    {"tbc.immediates", lowering},
	    {"engine.compilationStrategy", "the compiler is always tiered; set engine.backend for a single tier"},
	};
	return removed;
}

OptionValue parseOptionValue(const OptionSpec& spec, std::string_view text) {
	switch (spec.type) {
	case OptionType::Bool:
		if (text == "true") {
			return true;
		}
		if (text == "false") {
			return false;
		}
		break;
	case OptionType::Int: {
		int64_t v = 0;
		auto r = std::from_chars(text.data(), text.data() + text.size(), v);
		if (r.ec == std::errc() && r.ptr == text.data() + text.size() && !text.empty()) {
			return v;
		}
		break;
	}
	case OptionType::Double: {
		double v = 0;
		if (parseFloatText(text, v)) {
			return v;
		}
		break;
	}
	case OptionType::String:
		return coerce(spec, OptionValue(std::string(text)));
	}
	throw std::invalid_argument("option " + std::string(spec.name) + " does not accept '" + std::string(text) + "'");
}

EffectiveOptions effectiveOptions(const OptionMap& set, const std::vector<OptionSpec>& registry,
                                  const std::vector<DeprecatedAlias>& aliases) {
	EffectiveOptions result;
	for (auto& spec : registry) {
		if (!spec.defaultText.empty()) {
			result.values[std::string(spec.name)] = parseOptionValue(spec, spec.defaultText);
		}
	}
	// aliases are applied last, so that they win over their target (11 §4.7)
	std::vector<std::pair<const DeprecatedAlias*, const OptionValue*>> usedAliases;
	for (auto& [key, value] : set) {
		const DeprecatedAlias* alias = nullptr;
		for (auto& a : aliases) {
			if (a.name == key) {
				alias = &a;
			}
		}
		if (alias != nullptr) {
			usedAliases.push_back({alias, &value});
			continue;
		}
		if (auto* spec = find(registry, key)) {
			result.values[key] = coerce(*spec, value);
		} else {
			result.values[key] = value; // an application option
		}
	}
	for (auto [alias, value] : usedAliases) {
		result.warnings.push_back("option " + std::string(alias->name) + " is deprecated, use " +
		                          std::string(alias->target));
		auto* target = find(registry, alias->target);
		if (target == nullptr) {
			continue;
		}
		auto mapped = alias->map ? alias->map(*value) : std::optional<OptionValue>(*value);
		if (!mapped) {
			continue;
		}
		if (set.count(std::string(alias->target))) {
			result.warnings.push_back("option " + std::string(alias->name) + " overrides " +
			                          std::string(alias->target));
		}
		result.values[std::string(alias->target)] = *mapped;
	}
	for (auto& spec : registry) {
		if (spec.resolve != nullptr) {
			auto it = result.values.find(std::string(spec.name));
			if (it != result.values.end()) {
				it->second = spec.resolve(it->second);
			}
		}
	}
	return result;
}

std::vector<uint8_t> encodeOptionsBlock(const EffectiveOptions& options, const std::vector<OptionSpec>& registry) {
	std::vector<std::pair<std::string, const OptionValue*>> entries;
	for (auto& spec : registry) {
		if (!spec.affectsCode) {
			continue;
		}
		auto it = options.values.find(std::string(spec.name));
		if (it != options.values.end()) {
			entries.push_back({it->first, &it->second});
		}
	}
	std::sort(entries.begin(), entries.end(), [](auto& a, auto& b) { return a.first < b.first; });
	std::vector<uint8_t> out;
	put32(out, static_cast<uint32_t>(entries.size()));
	for (auto& [name, value] : entries) {
		put32(out, static_cast<uint32_t>(name.size()));
		out.insert(out.end(), name.begin(), name.end());
		if (auto* b = std::get_if<bool>(value)) {
			out.push_back(0);
			out.push_back(*b ? 1 : 0);
		} else if (auto* i = std::get_if<int64_t>(value)) {
			out.push_back(1);
			put64(out, static_cast<uint64_t>(*i));
		} else if (auto* d = std::get_if<double>(value)) {
			out.push_back(2);
			uint64_t bits;
			std::memcpy(&bits, d, 8);
			put64(out, bits);
		} else {
			auto& s = std::get<std::string>(*value);
			out.push_back(3);
			put32(out, static_cast<uint32_t>(s.size()));
			out.insert(out.end(), s.begin(), s.end());
		}
	}
	return out;
}

} // namespace nautilus
