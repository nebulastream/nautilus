#pragma once

#include "Tag.hpp"
#include "nautilus/common/Arena.hpp"

namespace nautilus::tracing {

/// Derives the tag of an operation from its call stack: the return addresses up to the root of the recorder.
class TagRecorder final {
public:
	static constexpr size_t MAX_TAG_SIZE = 256;

	/// The recorder of the operations whose stack leads to @p startAddress. @p arena holds the tags, so they stay
	/// valid as long as the trace they are attached to, not only as long as the recorder.
	explicit TagRecorder(TagAddress startAddress, common::Arena& arena);

	/// The tag of the caller. Out of line, so that the frame of this function is the first one of the walk.
	[[nodiscard]] __attribute__((noinline)) const Tag* createTag();

private:
	/// The tag of the stack that starts at @p frame: looked up, and added if it is new.
	Tag* find(void** frame);
	void grow();

	const TagAddress startAddress;
	Tag* last = nullptr;
	/// The tags by their stack, an open-addressing table that is at most half full.
	Tag** table = nullptr;
	size_t capacity = 0;
	size_t size = 0;
	common::Arena& arena;
	bool useBuiltinTagCreation;
};
} // namespace nautilus::tracing
