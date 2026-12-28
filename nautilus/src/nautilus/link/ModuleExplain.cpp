#include "nautilus/Module.hpp"
#include "nautilus/link/ModuleRegistry.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Names.hpp"
#include "nautilus/nir/Records.hpp"
#include "nautilus/persist/Persistence.hpp"
#include <fmt/format.h>
#include <string>
#include <string_view>

// `CompiledModule::explain()` and the rendering of `ModuleExplanation` (plan M4.9, 15 §4.3). Everything here reads
// state that the compile has already recorded; nothing runs on the compile path.

namespace nautilus::engine {

namespace {

const char* tierName(Tier tier) {
	switch (tier) {
	case Tier::interpreted:
		return "interpreted";
	case Tier::tier0:
		return "tier0";
	case Tier::tier1:
		return "tier1";
	}
	return "unknown";
}

const char* promotionName(PromotionState state) {
	switch (state) {
	case PromotionState::none:
		return "none";
	case PromotionState::queued:
		return "queued";
	case PromotionState::running:
		return "running";
	case PromotionState::done:
		return "done";
	case PromotionState::failed:
		return "failed";
	case PromotionState::cancelled:
		return "cancelled";
	case PromotionState::skipped:
		return "skipped";
	}
	return "unknown";
}

std::vector<std::string> attributeNames(uint32_t bits) {
	std::vector<std::string> names;
	// the guarantees, without the mark that a user declared them
	for (uint32_t bit = 0; (nir::GUARANTEE_MASK >> bit) != 0; ++bit) {
		if ((bits & nir::GUARANTEE_MASK & (1u << bit)) != 0) {
			names.emplace_back(nir::ATTRIBUTE_NAMES[bit]);
		}
	}
	return names;
}

std::string backendOf(const compiler::CompilationStatistics* statistics) {
	if (statistics != nullptr) {
		if (const auto* value = statistics->find("backend.name"); value != nullptr) {
			if (const auto* text = std::get_if<std::string>(value)) {
				return *text;
			}
		}
	}
	return "unknown";
}

/// The kernels of a compile, which the partition pass of the GPU plugin records as `gpu.kernel.<n>.name` and, after it,
/// one integer per resource.
std::vector<ModuleExplanation::Kernel> kernelsOf(const compiler::CompilationStatistics& statistics) {
	constexpr std::string_view prefix = "gpu.kernel.";
	std::vector<ModuleExplanation::Kernel> kernels;
	std::string device;
	for (const auto& [key, value] : statistics) {
		if (key == "gpu.device" && std::holds_alternative<std::string>(value)) {
			device = std::get<std::string>(value);
		}
		if (!key.starts_with(prefix)) {
			continue;
		}
		const auto property = key.substr(key.find('.', prefix.size()) + 1);
		if (property == "name" && std::holds_alternative<std::string>(value)) {
			kernels.push_back({std::get<std::string>(value), device, {}});
		} else if (!kernels.empty() && std::holds_alternative<int64_t>(value)) {
			kernels.back().resources.emplace_back(property, std::get<int64_t>(value));
		}
	}
	return kernels;
}

void appendJsonString(std::string& out, std::string_view text) {
	out += '"';
	for (const unsigned char c : text) {
		switch (c) {
		case '"':
			out += "\\\"";
			break;
		case '\\':
			out += "\\\\";
			break;
		case '\n':
			out += "\\n";
			break;
		case '\r':
			out += "\\r";
			break;
		case '\t':
			out += "\\t";
			break;
		default:
			if (c < 0x20) {
				out += fmt::format("\\u{:04x}", c);
			} else {
				out += static_cast<char>(c);
			}
		}
	}
	out += '"';
}

void appendJsonStrings(std::string& out, const std::vector<std::string>& values) {
	out += '[';
	for (size_t i = 0; i < values.size(); ++i) {
		out += i == 0 ? "" : ",";
		appendJsonString(out, values[i]);
	}
	out += ']';
}

void appendJsonPending(std::string& out, const ModuleExplanation::Pending& pending) {
	out += fmt::format("{{\"available\":{},\"status\":", pending.available ? "true" : "false");
	appendJsonString(out, pending.status);
	out += ",\"details\":[";
	for (size_t i = 0; i < pending.details.size(); ++i) {
		out += i == 0 ? "" : ",";
		appendJsonString(out, pending.details[i]);
	}
	out += "]}";
}

} // namespace

ModuleExplanation CompiledModule::explain() const {
	ModuleExplanation report;
	std::shared_ptr<const compiler::CompilationStatistics> statistics;
	std::shared_ptr<void> link;
	Tier current;
	{
		std::shared_lock<std::shared_mutex> lock(state_->mutex);
		if (state_->executable) {
			statistics = state_->executable->getCompilationStatistics();
		}
		current = state_->executable ? state_->tier.load(std::memory_order_relaxed) : Tier::interpreted;
		link = state_->link;
	}
	const auto promotion = promotionStatus();
	report.tier = tierName(current);
	report.promotion = promotionName(promotion.state);
	report.promotionError = promotion.error;
	report.statistics = statistics;
	if (statistics != nullptr) {
		report.kernels = kernelsOf(*statistics);
		// what the inlining pass of the compile that produced the running code decided (13 §4.4.3)
		if (const auto* runs = statistics->find("irPasses.inline.runs"); runs != nullptr) {
			report.inlining.status = "ran";
			for (const auto* key : {"irPasses.inline.decisions", "irPasses.inline.importedModules"}) {
				if (const auto* text = statistics->find(key);
				    text != nullptr && std::holds_alternative<std::string>(*text)) {
					const auto& lines = std::get<std::string>(*text);
					size_t start = 0;
					while (start < lines.size()) {
						auto end = lines.find_first_of("\n;", start);
						end = end == std::string::npos ? lines.size() : end;
						if (end > start) {
							report.inlining.details.push_back(
							    (std::string(key) == "irPasses.inline.importedModules" ? "inlined import " : "") +
							    lines.substr(start, end - start));
						}
						start = end + 1;
					}
				}
			}
		}
	}
	report.backend = current == Tier::interpreted ? "interpreter" : backendOf(statistics.get());

	// whether the module can be saved portably (07 §5): the eligibility scan of its compile
	if (const auto& persistence = state_->persistence; persistence != nullptr) {
		auto& p = report.persistability;
		p.available = true;
		if (persistence->eligibility().eligible()) {
			p.status = "eligible";
		} else {
			p.status = "ineligible";
			p.details.push_back("artifact.ineligibleReason = " + persistence->eligibility().reason());
			const auto lines = persistence->eligibility().describe();
			size_t start = 0;
			while (start < lines.size()) {
				const auto end = lines.find('\n', start);
				p.details.push_back(lines.substr(start, end - start));
				start = end == std::string::npos ? lines.size() : end + 1;
			}
		}
	} else {
		report.persistability.status = "no NIR kept (the module is interpreted)";
	}

	// The tiers: a module with a promotion has two, whose backends the promotion remembers; any other has the one it
	// runs.
	if (const auto& control = state_->promotionState().promotionControl; control != nullptr) {
		const auto backends = control->tierBackends();
		const bool tier0Interpreted = backends.tier0 == "interpreter";
		report.tiers.push_back({tier0Interpreted ? "interpreted" : "tier0",
		                        tier0Interpreted ? "interpreter" : backends.tier0,
		                        current == Tier::tier1 ? "replaced" : "active"});
		report.tiers.push_back({"tier1", backends.tier1, current == Tier::tier1 ? "active" : report.promotion});
	} else {
		report.tiers.push_back({report.tier, report.backend, "active"});
	}

	// The registry's view of the module: its name and imports. It does not know a loaded or recorded module, whose NIR
	// is kept with the state all the same.
	const auto handle = std::static_pointer_cast<link::ModuleHandle>(link);
	auto module = state_->persistence != nullptr ? state_->persistence->module : nullptr;
	if (handle == nullptr) {
		report.stage = "unregistered";
	} else {
		report.name = handle->name();
		report.stage = link::toString(handle->stage());
		report.importedModules = handle->importedModules();
		module = handle->module();
	}
	// The functions as units of tiering: each has a tier, a count and variants of its own.
	if (const auto table = functionTable(); table != nullptr) {
		for (const auto& function : table->functions) {
			const auto status = functionStatus(function.name);
			ModuleExplanation::Tiering entry;
			entry.name = function.name;
			entry.tier = tierName(status.tier);
			entry.promotion = promotionName(status.promotion.state);
			entry.promotionError = status.promotion.error;
			entry.calls = status.calls;
			for (const auto& variant : status.variants) {
				entry.variants.push_back(toString(variant.constraints));
			}
			entry.guardFailures = status.guardFailures;
			report.tiering.push_back(std::move(entry));
		}
	}
	const auto tierOf = [&report](const std::string& function) -> const std::string& {
		for (const auto& entry : report.tiering) {
			if (entry.name == function) {
				return entry.tier;
			}
		}
		return report.tier;
	};
	if (module != nullptr) {
		report.functionsAvailable = true;
		for (const auto& function : module->functions) {
			ModuleExplanation::Function entry;
			entry.name = std::string {module->name(function.nameId)};
			entry.tier = tierOf(entry.name);
			// a function that was promoted alone runs the backend of tier 1, whatever its module runs
			entry.backend = entry.tier == report.tier ? report.backend : report.tiers.back().backend;
			entry.blocks = function.blockCount;
			entry.instructions = function.instCount;
			entry.attributes = attributeNames(function.attrs);
			entry.exported = function.visibility == static_cast<uint8_t>(nir::Visibility::Exported);
			report.functions.push_back(std::move(entry));
		}
	}
	return report;
}

std::string ModuleExplanation::toString() const {
	std::string out;
	const auto line = [&](std::string_view key, std::string_view value) {
		out += fmt::format("{} = {}\n", key, value);
	};
	line("module.name", name.empty() ? "(anonymous)" : name);
	line("module.stage", stage);
	line("tier", tier);
	line("backend", backend);
	line("promotion", promotion);
	if (!promotionError.empty()) {
		line("promotion.error", promotionError);
	}
	for (const auto& t : tiers) {
		out += fmt::format("tiers.{} = backend {}, {}\n", t.tier, t.backend, t.status);
	}
	for (const auto& imported : importedModules) {
		line("imports", imported);
	}
	if (!functionsAvailable) {
		line("functions", "not recorded (no NIR kept for this module)");
	}
	for (const auto& f : functions) {
		std::string attributesText;
		for (const auto& a : f.attributes) {
			attributesText += (attributesText.empty() ? "" : ",") + a;
		}
		out += fmt::format("function {}: {} blocks, {} instructions, {}{}, attributes [{}]\n", f.name, f.blocks,
		                   f.instructions, f.tier, f.backend.empty() ? "" : " on " + f.backend, attributesText);
	}
	for (const auto& t : tiering) {
		out += fmt::format("tiering {}: {}, {} calls counted, promotion {}{}\n", t.name, t.tier, t.calls, t.promotion,
		                   t.promotionError.empty() ? "" : " (" + t.promotionError + ")");
		for (const auto& variant : t.variants) {
			out += fmt::format("  variant for {}\n", variant);
		}
		if (t.guardFailures != 0) {
			out += fmt::format("  {} calls that no variant accepted\n", t.guardFailures);
		}
	}
	for (const auto& k : kernels) {
		out += fmt::format("kernel {}: on {}", k.name, k.device);
		for (const auto& [resource, value] : k.resources) {
			out += fmt::format(", {} {}", resource, value);
		}
		out += '\n';
	}
	out += fmt::format("persistability = {}\n", persistability.status);
	for (const auto& d : persistability.details) {
		out += "  " + d + "\n";
	}
	out += fmt::format("inlining = {}\n", inlining.status);
	for (const auto& d : inlining.details) {
		out += "  " + d + "\n";
	}
	if (statistics != nullptr) {
		out += "statistics:\n";
		out += statistics->toString();
	} else {
		line("statistics", "none (no executable)");
	}
	return out;
}

std::string ModuleExplanation::toJson() const {
	std::string out = "{\"module\":{\"name\":";
	appendJsonString(out, name);
	out += ",\"stage\":";
	appendJsonString(out, stage);
	out += "},\"tier\":";
	appendJsonString(out, tier);
	out += ",\"backend\":";
	appendJsonString(out, backend);
	out += ",\"promotion\":{\"status\":";
	appendJsonString(out, promotion);
	out += ",\"error\":";
	appendJsonString(out, promotionError);
	out += "},\"tiers\":[";
	for (size_t i = 0; i < tiers.size(); ++i) {
		out += i == 0 ? "{\"tier\":" : ",{\"tier\":";
		appendJsonString(out, tiers[i].tier);
		out += ",\"backend\":";
		appendJsonString(out, tiers[i].backend);
		out += ",\"status\":";
		appendJsonString(out, tiers[i].status);
		out += '}';
	}
	out += "],\"imports\":";
	appendJsonStrings(out, importedModules);
	out += fmt::format(",\"functionsAvailable\":{},\"functions\":[", functionsAvailable ? "true" : "false");
	for (size_t i = 0; i < functions.size(); ++i) {
		const auto& f = functions[i];
		out += i == 0 ? "{\"name\":" : ",{\"name\":";
		appendJsonString(out, f.name);
		out += ",\"tier\":";
		appendJsonString(out, f.tier);
		out += ",\"backend\":";
		appendJsonString(out, f.backend);
		out += fmt::format(",\"blocks\":{},\"instructions\":{},\"exported\":{},\"attributes\":", f.blocks,
		                   f.instructions, f.exported ? "true" : "false");
		appendJsonStrings(out, f.attributes);
		out += '}';
	}
	out += "],\"tiering\":[";
	for (size_t i = 0; i < tiering.size(); ++i) {
		const auto& t = tiering[i];
		out += i == 0 ? "{\"name\":" : ",{\"name\":";
		appendJsonString(out, t.name);
		out += ",\"tier\":";
		appendJsonString(out, t.tier);
		out += ",\"promotion\":{\"status\":";
		appendJsonString(out, t.promotion);
		out += ",\"error\":";
		appendJsonString(out, t.promotionError);
		out += fmt::format("}},\"calls\":{},\"guardFailures\":{},\"variants\":", t.calls, t.guardFailures);
		appendJsonStrings(out, t.variants);
		out += '}';
	}
	out += "],\"kernels\":[";
	for (size_t i = 0; i < kernels.size(); ++i) {
		out += i == 0 ? "{\"name\":" : ",{\"name\":";
		appendJsonString(out, kernels[i].name);
		out += ",\"device\":";
		appendJsonString(out, kernels[i].device);
		out += ",\"resources\":{";
		for (size_t r = 0; r < kernels[i].resources.size(); ++r) {
			out += r == 0 ? "" : ",";
			appendJsonString(out, kernels[i].resources[r].first);
			out += fmt::format(":{}", kernels[i].resources[r].second);
		}
		out += "}}";
	}
	out += "],\"persistability\":";
	appendJsonPending(out, persistability);
	out += ",\"inlining\":";
	appendJsonPending(out, inlining);
	out += ",\"statistics\":";
	out += statistics != nullptr ? statistics->toJson() : "null";
	out += '}';
	return out;
}

} // namespace nautilus::engine
