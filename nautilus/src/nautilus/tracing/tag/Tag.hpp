#pragma once

#include <cstddef>
#include <cstdint>
#include <span>

namespace nautilus::tracing {

/// A return address on the call stack.
using TagAddress = uint64_t;

/// The call stack of a traced operation, from the innermost return address to the one before the root of its recorder.
/// A recorder makes one per stack, so two operations have the same stack if they have the same tag.
struct Tag {
	uint64_t hash;
	size_t depth;
	/// The tag that followed this one the last time: a loop repeats its operations in the same order.
	Tag* next;

	[[nodiscard]] std::span<const TagAddress> addresses() const {
		return {stack(), depth};
	}

private:
	friend class TagRecorder;
	/// `depth` addresses and then the root of the recorder, behind the tag.
	[[nodiscard]] const TagAddress* stack() const {
		return reinterpret_cast<const TagAddress*>(this + 1);
	}
};

} // namespace nautilus::tracing
