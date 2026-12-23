#pragma once

#include "nautilus/extensions/ExtensionRegistry.hpp"
#include <nautilus/builtin/int128/int128.hpp>
#include <nautilus/val_ext.hpp>

// The type `builtin.i128` and its operations (docs/plans/nautilus-0.4/04-extensions.md §3.2, §4): the table that the
// `val<__int128>` front end records with and that the backends attach their lowerings to.

namespace nautilus::builtin::detail {

using Binary = ext::Operation<void, int128_data*, const int128_data*, const int128_data*>;
using Unary = ext::Operation<void, int128_data*, const int128_data*>;
using Shift = ext::Operation<void, int128_data*, const int128_data*, uint32_t>;
using Predicate = ext::Operation<bool, const int128_data*, const int128_data*>;

struct Int128Operations {
	uint8_t type;
	ext::Operation<void, int128_data*, uint64_t, int64_t> make;
	Binary add, sub, mul, bitAnd, bitOr, bitXor;
	Unary neg, bitNot;
	Shift shl, shr;
	Predicate eq, lt, addOverflows, subOverflows, mulOverflows;
	ext::Operation<uint64_t, const int128_data*> low;
	ext::Operation<int64_t, const int128_data*> high;
	ext::Operation<void, int128_data*, const void*> load;
	ext::Operation<void, void*, const int128_data*> store;
};

/// The registered operations. The first call registers them, which has to happen before the registry freezes: a static
/// of int128.cpp makes it.
const Int128Operations& int128Operations();

} // namespace nautilus::builtin::detail
