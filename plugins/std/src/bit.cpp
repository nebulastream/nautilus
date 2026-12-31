#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include "rt/StdRuntime.hpp"
#include <cstdint>
#include <nautilus/function.hpp>
#include <nautilus/std/bit.h>

namespace nautilus {

// ============================================================================
// countl_zero - Count leading zeros
// ============================================================================

val<uint8_t> countl_zero(const val<uint8_t>& x) noexcept {
	return invoke<uint8_t, uint8_t>(nautilus_std_rt_countl_zero_u8, x);
}

val<uint16_t> countl_zero(const val<uint16_t>& x) noexcept {
	return invoke<uint16_t, uint16_t>(nautilus_std_rt_countl_zero_u16, x);
}

val<uint32_t> countl_zero(const val<uint32_t>& x) noexcept {
	return invoke<uint32_t, uint32_t>(nautilus_std_rt_countl_zero_u32, x);
}

val<uint64_t> countl_zero(const val<uint64_t>& x) noexcept {
	return invoke<uint64_t, uint64_t>(nautilus_std_rt_countl_zero_u64, x);
}

// ============================================================================
// countl_one - Count leading ones
// ============================================================================

val<uint8_t> countl_one(const val<uint8_t>& x) noexcept {
	return invoke<uint8_t, uint8_t>(nautilus_std_rt_countl_one_u8, x);
}

val<uint16_t> countl_one(const val<uint16_t>& x) noexcept {
	return invoke<uint16_t, uint16_t>(nautilus_std_rt_countl_one_u16, x);
}

val<uint32_t> countl_one(const val<uint32_t>& x) noexcept {
	return invoke<uint32_t, uint32_t>(nautilus_std_rt_countl_one_u32, x);
}

val<uint64_t> countl_one(const val<uint64_t>& x) noexcept {
	return invoke<uint64_t, uint64_t>(nautilus_std_rt_countl_one_u64, x);
}

// ============================================================================
// countr_zero - Count trailing zeros
// ============================================================================

val<uint8_t> countr_zero(const val<uint8_t>& x) noexcept {
	return invoke<uint8_t, uint8_t>(nautilus_std_rt_countr_zero_u8, x);
}

val<uint16_t> countr_zero(const val<uint16_t>& x) noexcept {
	return invoke<uint16_t, uint16_t>(nautilus_std_rt_countr_zero_u16, x);
}

val<uint32_t> countr_zero(const val<uint32_t>& x) noexcept {
	return invoke<uint32_t, uint32_t>(nautilus_std_rt_countr_zero_u32, x);
}

val<uint64_t> countr_zero(const val<uint64_t>& x) noexcept {
	return invoke<uint64_t, uint64_t>(nautilus_std_rt_countr_zero_u64, x);
}

// ============================================================================
// countr_one - Count trailing ones
// ============================================================================

val<uint8_t> countr_one(const val<uint8_t>& x) noexcept {
	return invoke<uint8_t, uint8_t>(nautilus_std_rt_countr_one_u8, x);
}

val<uint16_t> countr_one(const val<uint16_t>& x) noexcept {
	return invoke<uint16_t, uint16_t>(nautilus_std_rt_countr_one_u16, x);
}

val<uint32_t> countr_one(const val<uint32_t>& x) noexcept {
	return invoke<uint32_t, uint32_t>(nautilus_std_rt_countr_one_u32, x);
}

val<uint64_t> countr_one(const val<uint64_t>& x) noexcept {
	return invoke<uint64_t, uint64_t>(nautilus_std_rt_countr_one_u64, x);
}

// ============================================================================
// popcount - Population count (count set bits)
// ============================================================================

val<uint8_t> popcount(const val<uint8_t>& x) noexcept {
	return invoke<uint8_t, uint8_t>(nautilus_std_rt_popcount_u8, x);
}

val<uint16_t> popcount(const val<uint16_t>& x) noexcept {
	return invoke<uint16_t, uint16_t>(nautilus_std_rt_popcount_u16, x);
}

val<uint32_t> popcount(const val<uint32_t>& x) noexcept {
	return invoke<uint32_t, uint32_t>(nautilus_std_rt_popcount_u32, x);
}

val<uint64_t> popcount(const val<uint64_t>& x) noexcept {
	return invoke<uint64_t, uint64_t>(nautilus_std_rt_popcount_u64, x);
}

// ============================================================================
// has_single_bit - Check if power of two
// ============================================================================

val<bool> has_single_bit(const val<uint8_t>& x) noexcept {
	return invoke<bool, uint8_t>(nautilus_std_rt_has_single_bit_u8, x);
}

val<bool> has_single_bit(const val<uint16_t>& x) noexcept {
	return invoke<bool, uint16_t>(nautilus_std_rt_has_single_bit_u16, x);
}

val<bool> has_single_bit(const val<uint32_t>& x) noexcept {
	return invoke<bool, uint32_t>(nautilus_std_rt_has_single_bit_u32, x);
}

val<bool> has_single_bit(const val<uint64_t>& x) noexcept {
	return invoke<bool, uint64_t>(nautilus_std_rt_has_single_bit_u64, x);
}

// ============================================================================
// bit_width - Bit width needed to represent value
// ============================================================================

val<uint8_t> bit_width(const val<uint8_t>& x) noexcept {
	return invoke<uint8_t, uint8_t>(nautilus_std_rt_bit_width_u8, x);
}

val<uint16_t> bit_width(const val<uint16_t>& x) noexcept {
	return invoke<uint16_t, uint16_t>(nautilus_std_rt_bit_width_u16, x);
}

val<uint32_t> bit_width(const val<uint32_t>& x) noexcept {
	return invoke<uint32_t, uint32_t>(nautilus_std_rt_bit_width_u32, x);
}

val<uint64_t> bit_width(const val<uint64_t>& x) noexcept {
	return invoke<uint64_t, uint64_t>(nautilus_std_rt_bit_width_u64, x);
}

// ============================================================================
// bit_ceil - Round up to next power of two
// ============================================================================

val<uint8_t> bit_ceil(const val<uint8_t>& x) noexcept {
	return invoke<uint8_t, uint8_t>(nautilus_std_rt_bit_ceil_u8, x);
}

val<uint16_t> bit_ceil(const val<uint16_t>& x) noexcept {
	return invoke<uint16_t, uint16_t>(nautilus_std_rt_bit_ceil_u16, x);
}

val<uint32_t> bit_ceil(const val<uint32_t>& x) noexcept {
	return invoke<uint32_t, uint32_t>(nautilus_std_rt_bit_ceil_u32, x);
}

val<uint64_t> bit_ceil(const val<uint64_t>& x) noexcept {
	return invoke<uint64_t, uint64_t>(nautilus_std_rt_bit_ceil_u64, x);
}

// ============================================================================
// bit_floor - Round down to previous power of two
// ============================================================================

val<uint8_t> bit_floor(const val<uint8_t>& x) noexcept {
	return invoke<uint8_t, uint8_t>(nautilus_std_rt_bit_floor_u8, x);
}

val<uint16_t> bit_floor(const val<uint16_t>& x) noexcept {
	return invoke<uint16_t, uint16_t>(nautilus_std_rt_bit_floor_u16, x);
}

val<uint32_t> bit_floor(const val<uint32_t>& x) noexcept {
	return invoke<uint32_t, uint32_t>(nautilus_std_rt_bit_floor_u32, x);
}

val<uint64_t> bit_floor(const val<uint64_t>& x) noexcept {
	return invoke<uint64_t, uint64_t>(nautilus_std_rt_bit_floor_u64, x);
}

// ============================================================================
// rotl - Rotate left
// ============================================================================

val<uint8_t> rotl(const val<uint8_t>& x, const val<uint8_t>& s) noexcept {
	return invoke<uint8_t, uint8_t, uint8_t>(nautilus_std_rt_rotl_u8, x, s);
}

val<uint16_t> rotl(const val<uint16_t>& x, const val<uint16_t>& s) noexcept {
	return invoke<uint16_t, uint16_t, uint16_t>(nautilus_std_rt_rotl_u16, x, s);
}

val<uint32_t> rotl(const val<uint32_t>& x, const val<uint32_t>& s) noexcept {
	return invoke<uint32_t, uint32_t, uint32_t>(nautilus_std_rt_rotl_u32, x, s);
}

val<uint64_t> rotl(const val<uint64_t>& x, const val<uint64_t>& s) noexcept {
	return invoke<uint64_t, uint64_t, uint64_t>(nautilus_std_rt_rotl_u64, x, s);
}

// ============================================================================
// rotr - Rotate right
// ============================================================================

val<uint8_t> rotr(const val<uint8_t>& x, const val<uint8_t>& s) noexcept {
	return invoke<uint8_t, uint8_t, uint8_t>(nautilus_std_rt_rotr_u8, x, s);
}

val<uint16_t> rotr(const val<uint16_t>& x, const val<uint16_t>& s) noexcept {
	return invoke<uint16_t, uint16_t, uint16_t>(nautilus_std_rt_rotr_u16, x, s);
}

val<uint32_t> rotr(const val<uint32_t>& x, const val<uint32_t>& s) noexcept {
	return invoke<uint32_t, uint32_t, uint32_t>(nautilus_std_rt_rotr_u32, x, s);
}

val<uint64_t> rotr(const val<uint64_t>& x, const val<uint64_t>& s) noexcept {
	return invoke<uint64_t, uint64_t, uint64_t>(nautilus_std_rt_rotr_u64, x, s);
}

// ============================================================================
// byteswap - Reverse byte order
// ============================================================================

val<uint16_t> byteswap(const val<uint16_t>& x) noexcept {
	return invoke<uint16_t, uint16_t>(nautilus_std_rt_byteswap_u16, x);
}

val<uint32_t> byteswap(const val<uint32_t>& x) noexcept {
	return invoke<uint32_t, uint32_t>(nautilus_std_rt_byteswap_u32, x);
}

val<uint64_t> byteswap(const val<uint64_t>& x) noexcept {
	return invoke<uint64_t, uint64_t>(nautilus_std_rt_byteswap_u64, x);
}

} // namespace nautilus

// The backend-neutral registration (04 §3.5): bit operations are pure functions of their arguments.
namespace {

struct BitIntrinsicRegistrar {
	BitIntrinsicRegistrar() {
		using namespace nautilus::ext;
		using namespace nautilus;
		constexpr uint32_t pure =
		    AttrNoArgRead | AttrNoArgWrite | AttrNoOtherRead | AttrNoOtherWrite | AttrNoUnwind | AttrWillReturn;
#define NAUTILUS_REGISTER_BIT(fn)                                                                                      \
	registerIntrinsicFor("std." #fn, &nautilus_std_rt_##fn, pure, Owner::Plugin, "nautilus_std_rt_" #fn)
#define NAUTILUS_REGISTER_BIT_WIDTHS(op)                                                                               \
	NAUTILUS_REGISTER_BIT(op##_u8);                                                                                    \
	NAUTILUS_REGISTER_BIT(op##_u16);                                                                                   \
	NAUTILUS_REGISTER_BIT(op##_u32);                                                                                   \
	NAUTILUS_REGISTER_BIT(op##_u64)
		NAUTILUS_REGISTER_BIT_WIDTHS(countl_zero);
		NAUTILUS_REGISTER_BIT_WIDTHS(countr_zero);
		NAUTILUS_REGISTER_BIT_WIDTHS(popcount);
		NAUTILUS_REGISTER_BIT_WIDTHS(rotl);
		NAUTILUS_REGISTER_BIT_WIDTHS(rotr);
		NAUTILUS_REGISTER_BIT(byteswap_u16);
		NAUTILUS_REGISTER_BIT(byteswap_u32);
		NAUTILUS_REGISTER_BIT(byteswap_u64);
#undef NAUTILUS_REGISTER_BIT_WIDTHS
#undef NAUTILUS_REGISTER_BIT
	}
};
const BitIntrinsicRegistrar bitRegistrar_;

} // namespace
