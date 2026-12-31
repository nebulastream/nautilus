#include "rt/StdRuntime.hpp"
#include <bit>
#include <version>

// Check for required C++20 <bit> header features
// These are available in GCC 10+, Clang 12+, Apple Clang 12+, MSVC 19.27+
#ifndef __cpp_lib_bitops
#error                                                                                                                 \
    "C++20 <bit> header with bit operations is required. Please use GCC 10+, Clang 12+, or Apple Clang 12+ with -std=c++20"
#endif

#ifndef __cpp_lib_int_pow2
#error                                                                                                                 \
    "C++20 <bit> header with power-of-2 functions is required. Please use GCC 10+, Clang 12+, or Apple Clang 12+ with -std=c++20"
#endif

extern "C" {

uint8_t nautilus_std_rt_countl_zero_u8(uint8_t x) noexcept {
	return std::countl_zero(x);
}

uint16_t nautilus_std_rt_countl_zero_u16(uint16_t x) noexcept {
	return std::countl_zero(x);
}

uint32_t nautilus_std_rt_countl_zero_u32(uint32_t x) noexcept {
	return std::countl_zero(x);
}

uint64_t nautilus_std_rt_countl_zero_u64(uint64_t x) noexcept {
	return std::countl_zero(x);
}

uint8_t nautilus_std_rt_countr_zero_u8(uint8_t x) noexcept {
	return std::countr_zero(x);
}

uint16_t nautilus_std_rt_countr_zero_u16(uint16_t x) noexcept {
	return std::countr_zero(x);
}

uint32_t nautilus_std_rt_countr_zero_u32(uint32_t x) noexcept {
	return std::countr_zero(x);
}

uint64_t nautilus_std_rt_countr_zero_u64(uint64_t x) noexcept {
	return std::countr_zero(x);
}

uint8_t nautilus_std_rt_popcount_u8(uint8_t x) noexcept {
	return std::popcount(x);
}

uint16_t nautilus_std_rt_popcount_u16(uint16_t x) noexcept {
	return std::popcount(x);
}

uint32_t nautilus_std_rt_popcount_u32(uint32_t x) noexcept {
	return std::popcount(x);
}

uint64_t nautilus_std_rt_popcount_u64(uint64_t x) noexcept {
	return std::popcount(x);
}

uint8_t nautilus_std_rt_rotl_u8(uint8_t x, uint8_t s) noexcept {
	return std::rotl(x, static_cast<int>(s));
}

uint16_t nautilus_std_rt_rotl_u16(uint16_t x, uint16_t s) noexcept {
	return std::rotl(x, static_cast<int>(s));
}

uint32_t nautilus_std_rt_rotl_u32(uint32_t x, uint32_t s) noexcept {
	return std::rotl(x, static_cast<int>(s));
}

uint64_t nautilus_std_rt_rotl_u64(uint64_t x, uint64_t s) noexcept {
	return std::rotl(x, static_cast<int>(s));
}

uint8_t nautilus_std_rt_rotr_u8(uint8_t x, uint8_t s) noexcept {
	return std::rotr(x, static_cast<int>(s));
}

uint16_t nautilus_std_rt_rotr_u16(uint16_t x, uint16_t s) noexcept {
	return std::rotr(x, static_cast<int>(s));
}

uint32_t nautilus_std_rt_rotr_u32(uint32_t x, uint32_t s) noexcept {
	return std::rotr(x, static_cast<int>(s));
}

uint64_t nautilus_std_rt_rotr_u64(uint64_t x, uint64_t s) noexcept {
	return std::rotr(x, static_cast<int>(s));
}

uint8_t nautilus_std_rt_countl_one_u8(uint8_t x) noexcept {
	return std::countl_one(x);
}

uint16_t nautilus_std_rt_countl_one_u16(uint16_t x) noexcept {
	return std::countl_one(x);
}

uint32_t nautilus_std_rt_countl_one_u32(uint32_t x) noexcept {
	return std::countl_one(x);
}

uint64_t nautilus_std_rt_countl_one_u64(uint64_t x) noexcept {
	return std::countl_one(x);
}

uint8_t nautilus_std_rt_countr_one_u8(uint8_t x) noexcept {
	return std::countr_one(x);
}

uint16_t nautilus_std_rt_countr_one_u16(uint16_t x) noexcept {
	return std::countr_one(x);
}

uint32_t nautilus_std_rt_countr_one_u32(uint32_t x) noexcept {
	return std::countr_one(x);
}

uint64_t nautilus_std_rt_countr_one_u64(uint64_t x) noexcept {
	return std::countr_one(x);
}

bool nautilus_std_rt_has_single_bit_u8(uint8_t x) noexcept {
	return std::has_single_bit(x);
}

bool nautilus_std_rt_has_single_bit_u16(uint16_t x) noexcept {
	return std::has_single_bit(x);
}

bool nautilus_std_rt_has_single_bit_u32(uint32_t x) noexcept {
	return std::has_single_bit(x);
}

bool nautilus_std_rt_has_single_bit_u64(uint64_t x) noexcept {
	return std::has_single_bit(x);
}

uint8_t nautilus_std_rt_bit_width_u8(uint8_t x) noexcept {
	return std::bit_width(x);
}

uint16_t nautilus_std_rt_bit_width_u16(uint16_t x) noexcept {
	return std::bit_width(x);
}

uint32_t nautilus_std_rt_bit_width_u32(uint32_t x) noexcept {
	return std::bit_width(x);
}

uint64_t nautilus_std_rt_bit_width_u64(uint64_t x) noexcept {
	return std::bit_width(x);
}

uint8_t nautilus_std_rt_bit_ceil_u8(uint8_t x) noexcept {
	return std::bit_ceil(x);
}

uint16_t nautilus_std_rt_bit_ceil_u16(uint16_t x) noexcept {
	return std::bit_ceil(x);
}

uint32_t nautilus_std_rt_bit_ceil_u32(uint32_t x) noexcept {
	return std::bit_ceil(x);
}

uint64_t nautilus_std_rt_bit_ceil_u64(uint64_t x) noexcept {
	return std::bit_ceil(x);
}

uint8_t nautilus_std_rt_bit_floor_u8(uint8_t x) noexcept {
	return std::bit_floor(x);
}

uint16_t nautilus_std_rt_bit_floor_u16(uint16_t x) noexcept {
	return std::bit_floor(x);
}

uint32_t nautilus_std_rt_bit_floor_u32(uint32_t x) noexcept {
	return std::bit_floor(x);
}

uint64_t nautilus_std_rt_bit_floor_u64(uint64_t x) noexcept {
	return std::bit_floor(x);
}

#if __cpp_lib_byteswap >= 202110L
uint16_t nautilus_std_rt_byteswap_u16(uint16_t x) noexcept {
	return std::byteswap(x);
}

uint32_t nautilus_std_rt_byteswap_u32(uint32_t x) noexcept {
	return std::byteswap(x);
}

uint64_t nautilus_std_rt_byteswap_u64(uint64_t x) noexcept {
	return std::byteswap(x);
}
#else
uint16_t nautilus_std_rt_byteswap_u16(uint16_t x) noexcept {
	return (x >> 8) | (x << 8);
}

uint32_t nautilus_std_rt_byteswap_u32(uint32_t x) noexcept {
	return ((x >> 24) & 0x000000FF) | ((x >> 8) & 0x0000FF00) | ((x << 8) & 0x00FF0000) | ((x << 24) & 0xFF000000);
}

uint64_t nautilus_std_rt_byteswap_u64(uint64_t x) noexcept {
	return ((x >> 56) & 0x00000000000000FFULL) | ((x >> 40) & 0x000000000000FF00ULL) |
	       ((x >> 24) & 0x0000000000FF0000ULL) | ((x >> 8) & 0x00000000FF000000ULL) |
	       ((x << 8) & 0x000000FF00000000ULL) | ((x << 24) & 0x0000FF0000000000ULL) |
	       ((x << 40) & 0x00FF000000000000ULL) | ((x << 56) & 0xFF00000000000000ULL);
}
#endif

} // extern "C"
