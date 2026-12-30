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
	/// recorder. @p id tells its tags from those of the other recorders of a trace.
	explicit TagRecorder(common::Arena& arena, uint32_t id = 0);

	/// The operations are those that the function with the frame @p frame calls, directly or not: a tag is the stack
	/// below it. @p returnAddress is the one of that function, for a platform without frame pointers. Before the
	/// first tag.
	void setRoot(const void* frame, const void* returnAddress);
	/// The frame that the tags end at, null if the frame pointers cannot be followed.
	[[nodiscard]] const void* root() const {
		return useBuiltinTagCreation ? rootFrame : nullptr;
	}

	/// The tag of the caller. Out of line, so that the frame of this function is the first one of the walk.
	[[nodiscard]] __attribute__((noinline)) const Tag* createTag();

private:
	/// A new tag of the stack that starts at @p frame.
	Tag* makeTag(void** frame);
	/// Writes the stack below the root to @p stack without frame pointers; its depth.
	size_t backtraceStack(TagAddress* stack) const;

	const void* rootFrame = nullptr;
	TagAddress rootAddress = 0;
	Tag* last = nullptr;
	common::Arena& arena;
	uint32_t id;
	bool useBuiltinTagCreation;
};
} // namespace nautilus::tracing
