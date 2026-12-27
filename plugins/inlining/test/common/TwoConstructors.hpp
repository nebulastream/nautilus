#pragma once

#include <cstdint>

namespace nautilus::engine {

/// The compiler makes two constructors of a class: for a whole object, and for the base of another one. Both have the
/// same address. The definition is in another file than the uses, so that the bitcode of those declares both.
struct ConstructedBase {
	explicit ConstructedBase(int32_t x);
	int32_t value;
};
struct ConstructedDerived : ConstructedBase {
	explicit ConstructedDerived(int32_t x) : ConstructedBase(x) {
	}
};

} // namespace nautilus::engine
