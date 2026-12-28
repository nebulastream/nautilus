#pragma once

#include "nautilus/tracing/tag/Tag.hpp"
#include <cinttypes>
#include <functional>

namespace nautilus::tracing {

struct Snapshot {
public:
	Snapshot(const Tag* tag, uint64_t staticValueHash) : staticValueHash(staticValueHash), tag(tag) {
	}

	Snapshot() : staticValueHash(), tag() {
	}

	Snapshot(const Snapshot& snapshot) = default;

	Snapshot& operator=(const Snapshot& snapshot) = default;

	bool operator==(const Snapshot& rhs) const {
		return staticValueHash == rhs.staticValueHash && tag == rhs.tag;
	}

	bool operator!=(const Snapshot& rhs) const {
		return !(rhs == *this);
	}

	[[nodiscard]] uint64_t getStaticValueHash() const {
		return staticValueHash;
	}

	[[nodiscard]] const Tag* getTag() const {
		return tag;
	}

private:
	friend std::hash<Snapshot>;
	uint64_t staticValueHash;
	const Tag* tag;
};
} // namespace nautilus::tracing

namespace std {
template <>
struct hash<nautilus::tracing::Snapshot> {
	size_t operator()(const nautilus::tracing::Snapshot& s) const;
};
} // namespace std
