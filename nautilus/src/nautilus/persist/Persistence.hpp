#pragma once

#include "nautilus/nir/Eligibility.hpp"
#include "nautilus/nir/Module.hpp"
#include <memory>

/// Saving, inspecting and loading modules (docs/plans/nautilus-0.4/07-serialization.md, plan M5.1-M5.5).
namespace nautilus::persist {

/// What a compiled module keeps so that it can be saved and explained: the canonical NIR is small and flat, and the
/// tiers share it already (13 §4.4.3), so keeping it costs a reference (07 §2, "a compiled module always keeps its
/// canonical NIR"). Created by the NIR front end after the conversion, or by `loadModule`.
struct Persistence {
	/// The SSA module that was compiled: what the backends read and what the image is written from.
	std::shared_ptr<const nir::Module> module;
	/// The eligibility scan (07 §5): of the pre-SSA module of a traced one, before the conversion folded anything; of
	/// the tables of a loaded one.
	nir::EligibilityReport eligibility;
	/// Loaded from an image rather than traced: its signatures are checked when a function is requested (07 §2).
	bool loaded = false;
};

} // namespace nautilus::persist
