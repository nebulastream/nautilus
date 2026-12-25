#pragma once

#include "nautilus/extensions/PassInfo.hpp"
#include "nautilus/passes/Pass.hpp"

namespace nautilus::passes {

/// Moves loop-invariant instructions that have no effect, cannot throw and read no memory into the preheader of their
/// loop (`ir.enableLICM`). Loads, stores and calls with effects stay.
std::unique_ptr<Pass> makeLicmPass();

/// Replaces `base + iv * stride` in a counted loop with a pointer the back edge advances
/// (`ir.enableStrengthReduction`).
std::unique_ptr<Pass> makeStrengthReductionPass();

struct InlineConfig {
	/// The largest callee, in instructions, that is inlined (`ir.inline.maxInsts`).
	uint32_t maxInsts = 64;
	/// A caller does not grow beyond this many instructions by inlining.
	uint32_t maxCallerInsts = 4096;
	/// Inline the body of an imported callee whose exporter is known (13 §4.4.3).
	bool crossModule = true;
};

/// Replaces calls of internal callees (and, across modules, of imported ones) by their bodies (`ir.inline`), callees
/// first, and removes the internal functions nothing refers to afterwards.
std::unique_ptr<Pass> makeInlinePass(InlineConfig config);

/// The options of the optional passes of `options`: which core passes are enabled.
struct OptionalPasses {
	bool inlining = false;
	bool licm = false;
	bool strengthReduction = false;
	InlineConfig inlineConfig;
	size_t maxIterations = 2;

	[[nodiscard]] bool any() const {
		return inlining || licm || strengthReduction;
	}
};
OptionalPasses optionalPassesOf(const engine::Options& options);

/// Adds the enabled core optional passes to `manager`: inlining, then `loops` (the plugin passes that rewrite whole
/// loops) once, then LICM and strength reduction.
void addOptionalPasses(PassManager& manager, const OptionalPasses& which,
                       std::vector<std::unique_ptr<Pass>> loops = {});

/// What a plugin pass of a compile is told besides the options (the views outlive the pass manager).
struct PluginPassTargets {
	std::string_view backend;
	compiler::CompilationStatistics* statistics = nullptr;
	const compiler::DumpHandler* dumps = nullptr;
	std::vector<std::shared_ptr<const void>>* resources = nullptr;
};

/// The plugin passes of `requirement` (of both kinds without it) that run at `point` in a compile of `module`. A pass
/// that says it does not apply to the module is left out.
std::vector<std::unique_ptr<Pass>> pluginPasses(ext::PassPoint point, std::optional<ext::PassRequirement> requirement,
                                                const nir::Module& module, const engine::Options& options,
                                                const PluginPassTargets& targets);

/// All passes that run on a module before `targets.backend` lowers it, in their order (03 §5). `optional` says whether
/// the optional passes of plugins run, `which` the optional ones of the core.
void addLoweringPasses(PassManager& manager, const OptionalPasses& which, bool optional, const nir::Module& module,
                       const engine::Options& options, const PluginPassTargets& targets);

} // namespace nautilus::passes
