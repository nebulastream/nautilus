#pragma once

#include <bit>
#include <cstdint>

// The multipliers that replace an integer division by a constant (Granlund and Montgomery, "Division by Invariant
// Integers using Multiplication"; Warren, "Hacker's Delight", chapter 10). Independent of the target: the lowerings
// turn them into instructions.

namespace nautilus::compiler::asmjit {

/// Values of up to 32 bits, extended to 64: `x / d` is `(x * multiplier) >> shift`, computed exactly in 64 bits; for a
/// negative x one is added to the arithmetic shift, which rounds it toward zero.
struct NarrowMagic {
	uint64_t multiplier = 0;
	unsigned shift = 0;
	bool fits = false; ///< the product fits 64 bits; only some unsigned 32-bit divisions do not
};

/// `magnitude` bits hold every |x| that is divided: the width of an unsigned type, one less for a signed one.
/// The divisor is at least 3 and no power of two.
constexpr NarrowMagic narrowMagic(uint64_t divisor, unsigned magnitude, bool isSigned) {
	// the least shift whose rounded-up multiplier has an error of at most 2^(shift - magnitude) per divisor; the signed
	// form needs a multiplier that is strictly larger than the quotient, which holds since d is no power of two
	for (unsigned shift = magnitude; shift < 64; ++shift) {
		const uint64_t power = uint64_t {1} << shift;
		const uint64_t multiplier = power / divisor + 1;
		if (multiplier * divisor - power <= uint64_t {1} << (shift - magnitude)) {
			const unsigned width = 64 - static_cast<unsigned>(std::countl_zero(multiplier));
			return {multiplier, shift, width + magnitude <= (isSigned ? 63u : 64u)};
		}
	}
	return {};
}

/// 64-bit unsigned: with `high` the upper half of the product, `x / d` is `high >> shift`, or, if `add`,
/// `(((x - high) >> 1) + high) >> (shift - 1)`.
struct WideMagic {
	uint64_t multiplier = 0;
	unsigned shift = 0;
	bool add = false;
};

namespace detail {
/// The quotient and the remainder of `high * 2^64 / divisor`, for high < divisor.
constexpr uint64_t divideShifted(uint64_t high, uint64_t divisor, uint64_t& remainder) {
	uint64_t quotient = 0;
	for (int i = 0; i < 64; ++i) {
		const bool carry = high >> 63 != 0;
		high <<= 1;
		quotient <<= 1;
		if (carry || high >= divisor) {
			high -= divisor;
			quotient |= 1;
		}
	}
	remainder = high;
	return quotient;
}
} // namespace detail

/// The divisor is at least 3 and no power of two.
constexpr WideMagic unsignedMagic(uint64_t divisor) {
	const unsigned log = 63 - static_cast<unsigned>(std::countl_zero(divisor));
	uint64_t remainder = 0;
	const uint64_t quotient = detail::divideShifted(uint64_t {1} << log, divisor, remainder);
	if (divisor - remainder < uint64_t {1} << log) {
		return {quotient + 1, log, false};
	}
	// 65 bits: the multiplier of the next power of two without its top bit
	const uint64_t twice = remainder + remainder;
	const bool up = twice >= divisor || twice < remainder;
	return {quotient * 2 + (up ? 1 : 0) + 1, log + 1, true};
}

/// 64-bit signed, for |d| = `divisor` at least 3 and no power of two: with `high` the upper half of the signed product,
/// `x / |d|` is `(high + (add ? x : 0)) >> shift` (arithmetic), plus one for a negative x.
constexpr WideMagic signedMagic(uint64_t divisor) {
	const unsigned log = 63 - static_cast<unsigned>(std::countl_zero(divisor));
	uint64_t remainder = 0;
	const uint64_t quotient = detail::divideShifted(uint64_t {1} << (log - 1), divisor, remainder);
	if (divisor - remainder < uint64_t {1} << log) {
		return {quotient + 1, log - 1, false};
	}
	const uint64_t twice = remainder + remainder;
	const bool up = twice >= divisor || twice < remainder;
	return {quotient * 2 + (up ? 1 : 0) + 1, log, true};
}

} // namespace nautilus::compiler::asmjit
