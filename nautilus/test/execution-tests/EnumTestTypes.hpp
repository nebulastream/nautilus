#pragma once

#include "nautilus/val.hpp"
#include <array>
#include <cstdint>
#include <limits>
#include <type_traits>

/// The enums of the Enum*ExecutionTest files and their values.
namespace nautilus::testing {

enum class I8 : int8_t {};
enum class U8 : uint8_t {};
enum class I16 : int16_t {};
enum class U16 : uint16_t {};
enum class I32 : int32_t {};
enum class U32 : uint32_t {};
enum class I64 : int64_t {};
enum class U64 : uint64_t {};
enum class Flag : bool { No, Yes };
enum Plain { PlainLow = -100, PlainZero = 0, PlainMid = 7, PlainHigh = 100 };
enum Fixed : int16_t { FixedLow = -300, FixedZero = 0, FixedHigh = 300 };

template <typename E>
constexpr auto valuesOf() {
	using U = std::underlying_type_t<E>;
	using L = std::numeric_limits<U>;
	if constexpr (std::is_same_v<E, Plain>) {
		return std::array {PlainLow, PlainZero, PlainMid, PlainHigh};
	} else if constexpr (std::is_same_v<U, bool>) {
		return std::array {Flag::No, Flag::Yes};
	} else {
		// -1 and -2 for a signed type, the largest values for an unsigned one
		return std::array {E(L::min()), E(U(L::min() + 1)), E(U(-2)),   E(U(-1)), E(0),
		                   E(1),        E(U(L::max() / 2)), E(L::max())};
	}
}

/// T, or val<T> where the traced code runs: the kernels below are written once and give the expected values too.
template <bool Traced, typename T>
using V = std::conditional_t<Traced, val<T>, T>;

/// The enumerator the kernels compare with: a negative one of the signed types.
template <typename E>
constexpr E Constant = valuesOf<E>()[valuesOf<E>().size() > 4 ? 3 : 0];

} // namespace nautilus::testing
