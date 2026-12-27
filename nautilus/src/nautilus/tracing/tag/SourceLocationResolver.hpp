#pragma once

#include "nautilus/tracing/tag/Tag.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace nautilus::tracing {

/// A source-level frame for one return address. An empty `file` and empty
/// `function` together mean "unresolved"; resolved frames always have at
/// least one non-empty string.
struct SourceFrame {
	std::string file;
	std::string function;
	uint32_t line = 0;
	uint32_t column = 0;
};

/// Symbolises return addresses captured by the tag recorder into
/// `(file, line, function)` triples. The first call to a known PC parses DWARF;
/// results are cached for the resolver's lifetime.
class SourceLocationResolver {
public:
	SourceLocationResolver();
	~SourceLocationResolver();

	SourceLocationResolver(const SourceLocationResolver&) = delete;
	SourceLocationResolver& operator=(const SourceLocationResolver&) = delete;

	const SourceFrame& resolve(TagAddress pc);

	/// Every source frame @p pc lies in, innermost first: the frame resolve() returns, followed by the frames it was
	/// inlined into, up to the function the return address belongs to.
	const std::vector<SourceFrame>& resolveInlined(TagAddress pc);

private:
	struct Impl;
	std::unique_ptr<Impl> impl_;
	std::unordered_map<TagAddress, SourceFrame> cache_;
	std::unordered_map<TagAddress, std::vector<SourceFrame>> inlinedCache_;
};

} // namespace nautilus::tracing
