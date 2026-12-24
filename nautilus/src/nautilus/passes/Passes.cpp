#include "nautilus/passes/Passes.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include <algorithm>

namespace nautilus::passes {

OptionalPasses optionalPassesOf(const engine::Options& options) {
	OptionalPasses which;
	which.inlining = options.getOptionOrDefault("ir.inline", false);
	which.licm = options.getOptionOrDefault("ir.enableLICM", false);
	which.strengthReduction = options.getOptionOrDefault("ir.enableStrengthReduction", false);
	which.inlineConfig.maxInsts =
	    static_cast<uint32_t>(std::max(0, options.getOptionOrDefault("ir.inline.maxInsts", 64)));
	which.inlineConfig.crossModule = options.getOptionOrDefault("ir.inline.crossModule", true);
	which.maxIterations = static_cast<size_t>(std::max(1, options.getOptionOrDefault("ir.maxPipelineIterations", 4)));
	return which;
}

void addOptionalPasses(PassManager& manager, const OptionalPasses& which, std::vector<std::unique_ptr<Pass>> loops) {
	std::vector<std::unique_ptr<Pass>> group;
	if (which.inlining) {
		group.push_back(makeInlinePass(which.inlineConfig));
	}
	if (!loops.empty()) {
		manager.addGroup(std::move(group), which.maxIterations);
		group.clear();
		manager.addGroup(std::move(loops), 1);
	}
	if (which.licm) {
		group.push_back(makeLicmPass());
	}
	if (which.strengthReduction) {
		group.push_back(makeStrengthReductionPass());
	}
	manager.addGroup(std::move(group), which.maxIterations);
}

std::vector<std::unique_ptr<Pass>> pluginPasses(ext::PassPoint point, std::optional<ext::PassRequirement> requirement,
                                                const nir::Module& module, const engine::Options& options,
                                                const PluginPassTargets& targets) {
	std::vector<std::unique_ptr<Pass>> passes;
	const auto& registry = ext::ExtensionRegistry::instance();
	if (!registry.hasPassesAt(point)) {
		return passes;
	}
	for (const auto* info : registry.passesAt(point)) {
		if ((requirement && info->requirement != *requirement) || (info->applies && !info->applies(module, options))) {
			continue;
		}
		passes.push_back(std::make_unique<FunctionPass>(info->name, [run = info->run, targets](const nir::Module& in,
		                                                                                       PassContext& context) {
			return run(in, ext::PassEnvironment {context.options, targets.backend, targets.statistics, targets.dumps,
			                                     targets.resources, context.notes, &context.changes});
		}));
	}
	return passes;
}

void addLoweringPasses(PassManager& manager, const OptionalPasses& which, bool optional, const nir::Module& module,
                       const engine::Options& options, const PluginPassTargets& targets) {
	using Kind = ext::PassRequirement;
	const auto at = [&](ext::PassPoint point, std::optional<Kind> requirement) {
		return pluginPasses(point, requirement, module, options, targets);
	};
	// (a compile without the optional passes has the required ones only)
	const std::optional<Kind> wanted = optional ? std::nullopt : std::optional(Kind::Required);
	if (optional) {
		// the required ones of this point ran on the module that all tiers share
		manager.addGroup(at(ext::PassPoint::AfterConversion, Kind::Optional), 1);
	}
	addOptionalPasses(manager, which, at(ext::PassPoint::AfterInlining, wanted));
	manager.addGroup(at(ext::PassPoint::BeforeLowering, wanted), 1);
	manager.addGroup(at(ext::PassPoint::Legalization, wanted), 1);
}

} // namespace nautilus::passes
