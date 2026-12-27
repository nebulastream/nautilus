#include "nautilus/tracing/SourceLocations.hpp"
#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>

namespace nautilus::tracing {

namespace {

/// Whether the user of the library wrote the code of @p frame.
bool isUserCode(const SourceFrame& frame) {
	if (frame.file.empty() || frame.line == 0) {
		return false;
	}
	static constexpr std::string_view others[] = {"/src/nautilus/", "/include/nautilus/", "/include/c++/", "/c++/v1/"};
	return std::none_of(std::begin(others), std::end(others),
	                    [&](std::string_view part) { return frame.file.find(part) != std::string::npos; });
}

} // namespace

const SourceFrame* findUserFrame(const std::vector<TagAddress>& stack, SourceLocationResolver& resolver) {
	for (const auto address : stack) {
		// a return address is behind its call, which can be on the line of the next statement
		for (const auto& frame : resolver.resolveInlined(address - 1)) {
			if (isUserCode(frame)) {
				return &frame;
			}
		}
	}
	return nullptr;
}

void resolveSourceLocations(nir::Module& module, const std::vector<std::vector<TagAddress>>& stacks) {
	if (stacks.empty()) {
		return;
	}
	SourceLocationResolver resolver;
	std::vector<uint32_t> locations;
	locations.reserve(stacks.size());
	for (const auto& stack : stacks) {
		const auto* frame = findUserFrame(stack, resolver);
		locations.push_back(frame == nullptr ? nir::NONE
		                                     : module.internDebugLocation(frame->file, frame->line, frame->column));
	}
	for (auto& location : module.debugInstLocations) {
		location = location == nir::NONE ? nir::NONE : locations.at(location);
	}
}

} // namespace nautilus::tracing
