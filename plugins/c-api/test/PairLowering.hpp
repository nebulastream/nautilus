#pragma once

#include "nautilus/nir/Types.hpp"
#include <cstdint>

namespace nautilus::capi::test {

/// What a plugin with a type of its own registers: `captest.pair`, two 64-bit integers, and operations on it.
struct PairExtension {
	nir::TypeId type;
	uint16_t make;   ///< (i64, i64) -> pair
	uint16_t add;    ///< (pair, pair) -> pair
	uint16_t sum;    ///< (pair) -> i64
	uint16_t sumAll; ///< (a list of three i64) -> i64
};

/// Registers how the MLIR backend lowers them; only in builds that have it.
void registerPairLowering(const PairExtension& pair);

} // namespace nautilus::capi::test
