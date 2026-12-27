#pragma once

#include "../api-compat/common/PointerFunctions.hpp"

namespace nautilus {

/// Copies an element from one place to another, without naming its type.
template <typename To, typename From>
void copyElement(val<To*> to, val<const From*> from, val<int32_t> index) {
	to[index] = from[index];
}
template <typename T>
void copyWithin(val<T*> array, val<int32_t> to, val<int32_t> from) {
	array[to] = array[from];
}

template <typename OffsetType>
val<int32_t*> pointerSubOffset(val<int32_t*> ptr, val<OffsetType> offset) {
	return ptr - offset;
}

} // namespace nautilus
