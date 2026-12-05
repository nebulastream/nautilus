#pragma once

#include "nautilus/nir/Module.hpp"
#include <string>
#include <vector>

namespace nautilus::nir {

/// One reason why a module cannot be persisted portably (docs/plans/nautilus-0.4/07-serialization.md §5).
struct EligibilityIssue {
	/// Stable and short, for `artifact.ineligibleReason` and tests: `pointer.processLocal`, `constant.rawProcessValue`,
	/// `constant.encodedAddress`, `extension.nonPortable`.
	std::string code;
	/// Which entry, for a person: `callee pointer #p3 is a raw address (mode 0)`.
	std::string detail;
};

/// The result of `scanEligibility`: empty when a `Portable` image or a native payload may be produced.
struct EligibilityReport {
	/// The first issues found, in a fixed order (pointers, constants, extensions); at most `MAX_ISSUES`.
	std::vector<EligibilityIssue> issues;
	/// How many there were, including those not listed.
	size_t total = 0;

	static constexpr size_t MAX_ISSUES = 16;

	[[nodiscard]] bool eligible() const {
		return total == 0;
	}
	/// The distinct codes of the listed issues, comma separated, in the order they were found; empty if eligible.
	[[nodiscard]] std::string reason() const;
	/// One line per listed issue; a last line says how many more there were.
	[[nodiscard]] std::string describe() const;
	void add(std::string code, std::string detail);
};

struct EligibilityOptions {
	/// Recognise pointer-width integer constants that are addresses of this process (07 §5, "encoded addresses"): an
	/// address the host cast to an integer before tracing is a literal as far as the tracer can tell. The check asks
	/// the OS whether the page the value lies in is mapped, so it is a property of the producing process.
	bool encodedAddresses = true;
};

/// The eligibility scan of 07 §5. It reads the side tables and, only when a registered extension is not portable, the
/// instructions:
///
///  - a `pointers` entry in mode 0 (`ProcessLocal`) is a raw address of the producing process: callee, thunk,
///    destructor, traced address or extension payload;
///  - a constant of provenance `RawProcessValue`, and a `Literal` pointer-width integer that is a mapped address of
///    this process (an encoded address); `AuditedInvariant` constants are the user's word and pass;
///  - a use of an extension operation or type that declares its payloads non-portable.
///
/// Data objects are `Literal` by construction and never block persistence. The scan runs on the pre-SSA module before
/// the conversion folds anything (a folded constant keeps the least trusted provenance of its inputs, so the SSA-level
/// scan of a module built without a pre-SSA level, and the one `saveModule` repeats on the copy it writes, find the same
/// things). It fails closed: whatever it cannot account for is an issue.
EligibilityReport scanEligibility(const Module& m, const EligibilityOptions& options = {});

} // namespace nautilus::nir
