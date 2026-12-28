#pragma once

#include "Tag.hpp"
#include "nautilus/common/Arena.hpp"

namespace nautilus::tracing {

/// Derives the tag of an operation from its call stack: the return addresses up to the root, which is the function that
/// runs the traced code.
class TagRecorder final {
public:
	static constexpr size_t MAX_TAG_SIZE = 256;

	/// @p arena holds the tags, so they stay valid as long as the trace they are attached to, not only as long as the
	/// recorder.
	explicit TagRecorder(common::Arena& arena);

	/// The operations are those that the function with the frame @p frame calls, directly or not: a tag is the stack
	/// below it. @p returnAddress is the one of that function, for a platform without frame pointers. Before the
	/// first tag.
	void setRoot(const void* frame, const void* returnAddress);

	/// The tag of the caller. Out of line, so that the frame of this function is the first one of the walk.
	[[nodiscard]] __attribute__((noinline)) const Tag* createTag();

private:
	/// The tag of the stack that starts at @p frame: looked up, and added if it is new.
	Tag* find(void** frame);
	/// Writes the stack below the root to @p stack without frame pointers; its depth.
	size_t backtraceStack(TagAddress* stack) const;
	void grow();

	const void* rootFrame = nullptr;
	TagAddress rootAddress = 0;
	Tag* last = nullptr;
	/// The tags by their stack, an open-addressing table that is at most half full.
	Tag** table = nullptr;
	size_t capacity = 0;
	size_t size = 0;
	common::Arena& arena;
	bool useBuiltinTagCreation;
};
} // namespace nautilus::tracing
