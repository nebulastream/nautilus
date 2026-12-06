#include "nautilus/nir/Eligibility.hpp"
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include <algorithm>

namespace nautilus::nir {

void EligibilityReport::add(std::string code, std::string detail) {
	++total;
	if (issues.size() < MAX_ISSUES) {
		issues.push_back({std::move(code), std::move(detail)});
	}
}

std::string EligibilityReport::reason() const {
	std::string result;
	for (const auto& issue : issues) {
		if (result.find(issue.code) == std::string::npos) {
			result += result.empty() ? "" : ",";
			result += issue.code;
		}
	}
	return result;
}

std::string EligibilityReport::describe() const {
	std::string text;
	for (const auto& issue : issues) {
		text += issue.code + ": " + issue.detail + "\n";
	}
	if (total > issues.size()) {
		text += "... and " + std::to_string(total - issues.size()) + " more\n";
	}
	return text;
}

namespace {

const char* kindName(PointerKind kind) {
	switch (kind) {
	case PointerKind::Callee:
		return "callee";
	case PointerKind::CaptureThunk:
		return "capture thunk";
	case PointerKind::Destructor:
		return "destructor";
	case PointerKind::TracedAddress:
		return "traced address";
	case PointerKind::ExtensionPayload:
		return "extension payload address";
	}
	return "pointer";
}

/// Whether any registered extension operation or type declares non-portable payloads: only then are the instructions
/// worth walking. The answer cannot change once the registry is frozen, so it is computed once.
bool anyNonPortableExtension() {
	auto& registry = ext::ExtensionRegistry::instance();
	const auto compute = [&registry] {
		for (size_t i = 0; i < registry.opCount(); ++i) {
			if (const auto* op = registry.op(static_cast<uint16_t>(256 + i)); op != nullptr && !op->portable) {
				return true;
			}
		}
		for (size_t i = 0; i < registry.typeCount(); ++i) {
			if (const auto* type = registry.type(static_cast<uint8_t>(16 + i)); type != nullptr && !type->portable) {
				return true;
			}
		}
		return false;
	};
	if (!registry.frozen()) {
		return compute();
	}
	static const bool cached = compute();
	return cached;
}

bool nonPortableType(uint8_t type) {
	if (type < static_cast<uint8_t>(TypeId::FirstExtension)) {
		return false;
	}
	const auto* info = ext::ExtensionRegistry::instance().type(type);
	return info != nullptr && !info->portable;
}

} // namespace

EligibilityReport scanEligibility(const Module& m, const EligibilityOptions& options) {
	EligibilityReport report;

	// pointers: a raw address of this process is not portable, whatever the kind
	for (size_t i = 0; i < m.pointers.size(); ++i) {
		const auto& p = m.pointers[i];
		if (p.mode == static_cast<uint8_t>(PointerMode::ProcessLocal)) {
			report.add("pointer.processLocal", std::string(kindName(static_cast<PointerKind>(p.kind))) + " pointer #p" +
			                                       std::to_string(i) +
			                                       " is a raw address (mode 0): no SymbolNamer "
			                                       "named it and it is in no ELF object with a build id");
		}
	}

	// constants: provenance, and integers that are addresses. User space is 47 bits on x86-64 but up to 52 on AArch64
	// (Linux places the heap and executable at 0xaaaa'...' with 48-bit VA), so the bound is the widest of them.
	constexpr uint64_t USER_ADDRESS_LIMIT = 1ull << 52;
	const auto records = m.consts.records();
	for (size_t i = 0; i < records.size(); ++i) {
		const auto& c = records[i];
		if (c.provenance == static_cast<uint8_t>(Provenance::RawProcessValue)) {
			report.add("constant.rawProcessValue", "constant #c" + std::to_string(i) + " is a raw process value");
		} else if (options.encodedAddresses && c.provenance == static_cast<uint8_t>(Provenance::Literal) &&
		           c.type == static_cast<uint8_t>(TypeId::I64) && c.bits >= 0x10000 && c.bits < USER_ADDRESS_LIMIT &&
		           process::isMapped(c.bits)) {
			report.add("constant.encodedAddress",
			           "constant #c" + std::to_string(i) + " is an address of this process held as an integer");
		}
	}

	// extensions: payloads that carry process addresses
	if (anyNonPortableExtension()) {
		auto& registry = ext::ExtensionRegistry::instance();
		for (const auto& c : records) {
			if (nonPortableType(c.type)) {
				report.add("extension.nonPortable", "a constant has an extension type that is not portable");
				break;
			}
		}
		bool found = false;
		for (const auto& f : m.functions) {
			for (const auto& inst : m.functionInsts(static_cast<uint32_t>(&f - m.functions.data()))) {
				const auto* op = inst.op >= 256 ? registry.op(inst.op) : nullptr;
				if ((op != nullptr && !op->portable) || nonPortableType(inst.type)) {
					report.add("extension.nonPortable", "the module uses an extension operation or type that is not "
					                                    "portable");
					found = true;
					break;
				}
			}
			if (found) {
				break;
			}
		}
	}
	return report;
}

} // namespace nautilus::nir
