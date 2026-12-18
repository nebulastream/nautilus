// Differential tests for bool handling in traced code: one source, two instantiations.
//
// Every case is a function template over the value type I and the pointer type P:
//   I = int64_t,      P = int64_t*      the C++ reference (plain C++ semantics)
//   I = val<int64_t>, P = val<int64_t*> the Nautilus function (run directly and compiled by every backend)
// S1 and S2 are plain C++ bools, fixed per instantiation (decided while tracing).
// The observable result is the return value and the eight slots of `out`.
#pragma once

#include <cstdint>
#include <nautilus/function.hpp>
#include <nautilus/val.hpp>
#include <nautilus/val_ptr.hpp>
#include <type_traits>

namespace bdt {

template <class T>
inline constexpr bool isTraced = false;
template <class T>
inline constexpr bool isTraced<nautilus::val<T>> = true;

/// Host functions called with nautilus::invoke in the traced instantiation, directly in the reference
inline void hostBump(int64_t* out, int64_t slot) {
	out[slot] += 100;
}
inline bool hostGt(int64_t* out, int64_t slot, int64_t x, int64_t k) {
	out[slot] += 1000;
	return x > k;
}

/// out[slot] += 1 (a traced store)
template <class P>
void bump(P out, int64_t slot) {
	if constexpr (isTraced<P>) {
		out[nautilus::val<int64_t>(slot)] = out[nautilus::val<int64_t>(slot)] + nautilus::val<int64_t>(1);
	} else {
		out[slot] = out[slot] + 1;
	}
}

/// out[slot] += 100 through a runtime call
template <class P>
void callBump(P out, int64_t slot) {
	if constexpr (isTraced<P>) {
		nautilus::invoke(hostBump, out, nautilus::val<int64_t>(slot));
	} else {
		hostBump(out, slot);
	}
}

/// Condition with a side effect: out[slot] += 1, then x > k
template <class P, class I>
auto effCmp(P out, int64_t slot, I x, int64_t k) {
	bump(out, slot);
	return x > I(k);
}

/// Condition from a runtime call with a side effect: out[slot] += 1000, then x > k
template <class P, class I>
auto callCmp(P out, int64_t slot, I x, int64_t k) {
	if constexpr (isTraced<P>) {
		return nautilus::invoke(hostGt, out, nautilus::val<int64_t>(slot), x, nautilus::val<int64_t>(k));
	} else {
		return hostGt(out, slot, x, k);
	}
}

/// Reads out[slot]
template <class P>
auto load(P out, int64_t slot) {
	if constexpr (isTraced<P>) {
		return nautilus::val<int64_t>(out[nautilus::val<int64_t>(slot)]);
	} else {
		return out[slot];
	}
}

} // namespace bdt

/// Declares a case: CASE(name) { body using a, b, out, S1, S2; returns I }
#define BDT_CASE(name)                                                                                                         \
	template <class I, class P, bool S1, bool S2>                                                                              \
	I name(I a, I b, P out)
