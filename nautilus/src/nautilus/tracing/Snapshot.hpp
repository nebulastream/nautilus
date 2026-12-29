#pragma once

#include "nautilus/tracing/tag/Tag.hpp"
#include <cinttypes>
#include <functional>

namespace nautilus::tracing {

struct Snapshot {
public:
	Snapshot(const Tag* tag, uint64_t staticValueHash)
	    : hash(tag->hash ^ (staticValueHash * 0xC2B2AE3D27D4EB4Full)), tag(tag) {
	}

	Snapshot() : hash(), tag() {
	}

	Snapshot(const Snapshot& snapshot) = default;

	Snapshot& operator=(const Snapshot& snapshot) = default;

	bool operator==(const Snapshot& rhs) const {
		// with the same stack, the hash is the same only if the one of the static values is
		return hash == rhs.hash &&
		       (tag == rhs.tag || (tag != nullptr && rhs.tag != nullptr && tag->isSameStack(*rhs.tag)));
	}

	bool operator!=(const Snapshot& rhs) const {
		return !(rhs == *this);
	}

	/// Of the stack and of the static values.
	[[nodiscard]] uint64_t getHash() const {
		return hash;
	}

	[[nodiscard]] const Tag* getTag() const {
		return tag;
	}

private:
	uint64_t hash;
	const Tag* tag;
};
} // namespace nautilus::tracing

namespace std {
template <>
struct hash<nautilus::tracing::Snapshot> {
	size_t operator()(const nautilus::tracing::Snapshot& s) const;
};
} // namespace std
