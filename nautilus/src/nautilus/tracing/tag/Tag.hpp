#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <span>

namespace nautilus::tracing {

/// A return address on the call stack.
using TagAddress = uint64_t;

/// The call stack of a traced operation, from the innermost return address to the one in the root of its recorder.
/// Two operations of a recorder have the same stack if `isSameStack` holds for their tags: a recorder may make several
/// tags for a stack, since most stacks are met once and the tag map compares them anyway.
struct Tag {
	/// Of the addresses and the recorder.
	uint64_t hash;
	uint32_t depth;
	/// The recorder that made it: scopes with the same stack below their roots do not share operations.
	uint32_t recorder;
	/// The tag that followed this one the last time: a loop repeats its operations in the same order.
	Tag* next;

	[[nodiscard]] std::span<const TagAddress> addresses() const {
		return {stack(), depth};
	}

	[[nodiscard]] bool isSameStack(const Tag& other) const {
		return hash == other.hash && depth == other.depth && recorder == other.recorder &&
		       std::equal(stack(), stack() + depth, other.stack());
	}

private:
	friend class TagRecorder;
	/// `depth` addresses and then a zero, behind the tag.
	[[nodiscard]] const TagAddress* stack() const {
		return reinterpret_cast<const TagAddress*>(this + 1);
	}
};

} // namespace nautilus::tracing
