#include "nautilus/tracing/Snapshot.hpp"

namespace nautilus::tracing {

} // namespace nautilus::tracing

namespace std {

size_t hash<nautilus::tracing::Snapshot>::operator()(const nautilus::tracing::Snapshot& s) const {
	return static_cast<size_t>(s.getHash());
}
} // namespace std
