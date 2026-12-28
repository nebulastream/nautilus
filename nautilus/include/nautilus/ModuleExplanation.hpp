#pragma once

#include "nautilus/CompilationStatistics.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace nautilus::engine {

/// The result of `CompiledModule::explain()` (docs/plans/nautilus-0.4/15-agent-experience.md §4.3): what the engine
/// knows about a module, in one place, as plain data that renders as text or as JSON. Taking it reads state the
/// compile already recorded and costs the compile path nothing.
struct ModuleExplanation {
	/// A tier of the module. `status` is `active` (it runs the module), `replaced` (tier 0, after a promotion
	/// installed tier 1), or, for a tier 1 that is not running, the promotion state: `none`, `queued`, `running`,
	/// `failed`, `cancelled`, `skipped`.
	struct Tier {
		std::string tier; // `interpreted`, `tier0` or `tier1`
		std::string backend;
		std::string status;
	};

	/// A function of the module, when the engine kept its NIR (the NIR pipeline).
	struct Function {
		std::string name;
		/// The tier and backend that run it now: one executable holds every function of the module.
		std::string tier;
		std::string backend;
		uint32_t blocks = 0;
		uint32_t instructions = 0;
		/// The guarantees it declares or was inferred to have (13 §4.6.2): `noArgRead`, `noArgWrite`, `noOtherRead`,
		/// `noOtherWrite`, `noUnwind`, `willReturn`.
		std::vector<std::string> attributes;
		bool exported = false;
	};

	/// A function of the module as a unit of tiering (docs/plans/nautilus-0.4/20-function-tiering.md): what
	/// `CompiledModule::functionStatus()` reports for it.
	struct Tiering {
		std::string name;
		std::string tier;
		/// The promotion of the function alone, with the message of a failed one.
		std::string promotion;
		std::string promotionError;
		/// Calls through handles that were counted before the function was promoted.
		uint64_t calls = 0;
		/// What each installed variant requires of the arguments, as text: `#0 == 1`.
		std::vector<std::string> variants;
		/// Calls that no variant accepted.
		uint64_t guardFailures = 0;
	};

	/// A GPU kernel that the module launches (the GPU plugin, docs/gpu.md).
	struct Kernel {
		std::string name;
		/// What runs it: a value of `gpu.device`.
		std::string device;
		/// What it needs of the device, by name: `sharedBytes`, `maxThreadsPerBlock` where there is a limit, and what
		/// the toolchain of the device reports (`registers` and `localBytes` on CUDA, `warpSize` on Metal).
		std::vector<std::pair<std::string, int64_t>> resources;
	};

	/// A part of the report that not every module has. It is reported as a value, never left out, so a reader can
	/// tell "not available" from "nothing to report".
	struct Pending {
		bool available = false;
		std::string status = "not available";
		/// What the producer reports, one line each.
		std::vector<std::string> details;
	};

	/// The module's name; empty for an anonymous module.
	std::string name;
	/// The stage in the module registry (`built`, `linked`, `compiled`, `released`); `unregistered` for a module the
	/// registry does not know (a loaded image, interpreted modules).
	std::string stage;
	/// The tier that runs the module now, and that tier's backend.
	std::string tier;
	std::string backend;
	/// Where the promotion to tier 1 stands, with the message of a failed one.
	std::string promotion;
	std::string promotionError;
	std::vector<Tier> tiers;
	/// False when the engine did not keep the module's NIR, so `functions` is empty (the counts of the whole module
	/// are in the statistics, as far as the pipeline records them).
	bool functionsAvailable = false;
	std::vector<Function> functions;
	/// The functions that are promoted one by one; empty for a module that is promoted only as a whole (a single-tier
	/// compile, `engine.tiered.promotion=eager`).
	std::vector<Tiering> tiering;
	std::vector<std::string> importedModules;
	std::vector<Kernel> kernels;
	/// The statistics of the compile that produced the running executable; null when there is none.
	std::shared_ptr<const compiler::CompilationStatistics> statistics;
	/// Whether the module can be saved as a `Portable` image (07 §5): `status` is `eligible`, or `ineligible` with the
	/// reasons in `details` (`artifact.ineligibleReason`, then one line per issue), or says that no NIR was kept.
	Pending persistability {false, "not available", {}};
	/// Which calls were inlined and why others were not (`irPasses.inline.*` of the statistics): `status` is `not run`
	/// when the inlining pass did not run in the compile of the running code, else `ran`; `details` are its decisions
	/// and the imported modules whose bodies it copied, with the hash the compiled code is keyed on (13 §4.4.3).
	Pending inlining {true, "not run", {}};

	/// One line per fact, for a terminal or a log.
	[[nodiscard]] std::string toString() const;
	/// One JSON object with the same content. The keys are stable; the statistics are the object of
	/// `CompilationStatistics::toJson()`. Single line.
	[[nodiscard]] std::string toJson() const;
};

} // namespace nautilus::engine
