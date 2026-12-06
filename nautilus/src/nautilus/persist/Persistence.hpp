#pragma once

#include "nautilus/nir/Eligibility.hpp"
#include "nautilus/nir/Module.hpp"
#include <memory>
#include <mutex>

/// Saving, inspecting and loading modules (docs/plans/nautilus-0.4/07-serialization.md, plan M5.1-M5.5).
namespace nautilus::persist {

/// What a compiled module keeps so that it can be saved and explained: the canonical NIR is small and flat, and the
/// tiers share it already (13 §4.4.3), so keeping it costs a reference (07 §2, "a compiled module always keeps its
/// canonical NIR"). Created by the NIR front end after the conversion, or by `loadModule`.
struct Persistence {
	/// The SSA module that was compiled: what the backends read and what the image is written from.
	std::shared_ptr<const nir::Module> module;
	/// The eligibility scan of 07 §5, run on first use (`explain()`, the statistics when they are read, a save), so a
	/// compile that nobody asks about pays nothing for it. The conversion keeps the least trusted provenance of what it
	/// folds, so the scan of the SSA module finds what the pre-SSA module has.
	[[nodiscard]] const nir::EligibilityReport& eligibility() const {
		std::call_once(scanned_, [this] { report_ = nir::scanEligibility(*module); });
		return report_;
	}
	/// Loaded from an image rather than traced: its signatures are checked when a function is requested (07 §2).
	bool loaded = false;

private:
	mutable std::once_flag scanned_;
	mutable nir::EligibilityReport report_;
};

} // namespace nautilus::persist
