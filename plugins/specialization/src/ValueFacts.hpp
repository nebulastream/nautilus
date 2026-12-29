#pragma once

#include "nautilus/nir/Inst.hpp"
#include "nautilus/nir/Semantics.hpp"
#include "nautilus/nir/Types.hpp"
#include <algorithm>
#include <bit>
#include <cstdint>
#include <optional>

/// The abstract domain of the assumption pass: what is known about the bits of one integer, `bool` or `ptr` value.
namespace nautilus::specialization {

using nir::TypeId;

/// 128-bit intermediate results: no operation on two 64-bit bounds overflows them.
__extension__ using Wide = __int128;

constexpr bool hasFacts(TypeId t) {
	return nir::isInteger(t) || t == TypeId::Bool || t == TypeId::Ptr;
}
/// `bool` is the two values 0 and 1 in both views; its sign extension is a case of `cast`.
inline int64_t signedMin(TypeId t) {
	return t == TypeId::Bool ? 0 : nir::semantics::sext(1ull << (nir::semantics::widthOf(t) - 1), t);
}
inline int64_t signedMax(TypeId t) {
	return t == TypeId::Bool ? 1 : static_cast<int64_t>(nir::semantics::mask(t) >> 1);
}
inline uint64_t unsignedMax(TypeId t) {
	return nir::semantics::mask(t);
}
/// The signed reading of a bit pattern in the sense of `signedMin`.
inline int64_t asSigned(uint64_t bits, TypeId t) {
	return t == TypeId::Bool ? static_cast<int64_t>(bits & 1) : nir::semantics::sext(bits, t);
}

/// The intervals of the signed and of the unsigned reading, the number of low bits known to be zero, and `value != 0`
/// (which an interval around zero cannot say). An empty fact is a contradiction: the code it is about never runs.
struct Fact {
	int64_t smin = 0, smax = 0;
	uint64_t umin = 0, umax = 0;
	uint8_t trailingZeros = 0;
	bool nonZero = false;
	bool empty = false;

	bool operator==(const Fact&) const = default;

	static Fact any(TypeId t) {
		Fact f;
		f.smin = signedMin(t);
		f.smax = signedMax(t);
		f.umax = unsignedMax(t);
		return f;
	}
	static Fact constant(uint64_t bits, TypeId t) {
		bits = nir::semantics::canon(bits, t);
		Fact f;
		f.smin = f.smax = asSigned(bits, t);
		f.umin = f.umax = bits;
		f.nonZero = bits != 0;
		f.trailingZeros = static_cast<uint8_t>(
		    std::min<uint32_t>(static_cast<uint32_t>(std::countr_zero(bits)), nir::semantics::widthOf(t)));
		return f;
	}
	/// The signed interval [lo, hi], or `any` if it does not fit the type.
	static Fact signedRange(Wide lo, Wide hi, TypeId t) {
		Fact f = any(t);
		if (lo >= f.smin && hi <= f.smax) {
			f.smin = static_cast<int64_t>(lo);
			f.smax = static_cast<int64_t>(hi);
		}
		return f.normalized(t);
	}
	static Fact unsignedRange(Wide lo, Wide hi, TypeId t) {
		Fact f = any(t);
		if (lo >= 0 && hi <= static_cast<Wide>(f.umax)) {
			f.umin = static_cast<uint64_t>(lo);
			f.umax = static_cast<uint64_t>(hi);
		}
		return f.normalized(t);
	}

	/// Lets each view of the value tighten the others.
	[[nodiscard]] Fact normalized(TypeId t) const {
		Fact f = *this;
		const auto maxPositive = static_cast<uint64_t>(signedMax(t));
		for (int round = 0; round < 3 && !f.empty; ++round) {
			if (f.nonZero) {
				f.umin = std::max<uint64_t>(f.umin, 1);
				f.smin += f.smin == 0;
				f.smax -= f.smax == 0;
			}
			if (f.trailingZeros > 0 && f.trailingZeros < 64) {
				const uint64_t low = (1ull << f.trailingZeros) - 1;
				f.umin = f.umin > ~low ? ~low : (f.umin + low) & ~low;
				f.umax &= ~low;
			}
			if (f.smin > f.smax || f.umin > f.umax) {
				f.empty = true;
				break;
			}
			if (f.smin >= 0) {
				f.umin = std::max(f.umin, static_cast<uint64_t>(f.smin));
				f.umax = std::min(f.umax, static_cast<uint64_t>(f.smax));
			} else if (f.smax < 0) {
				f.umin = std::max(f.umin, nir::semantics::canon(static_cast<uint64_t>(f.smin), t));
				f.umax = std::min(f.umax, nir::semantics::canon(static_cast<uint64_t>(f.smax), t));
			}
			if (f.umin > f.umax) {
				f.empty = true;
				break;
			}
			if (f.umax <= maxPositive) {
				f.smin = std::max(f.smin, static_cast<int64_t>(f.umin));
				f.smax = std::min(f.smax, static_cast<int64_t>(f.umax));
			} else if (f.umin > maxPositive) {
				f.smin = std::max(f.smin, asSigned(f.umin, t));
				f.smax = std::min(f.smax, asSigned(f.umax, t));
			}
			f.empty = f.smin > f.smax;
			f.nonZero = f.nonZero || f.umin > 0;
		}
		return f;
	}
	[[nodiscard]] Fact meet(const Fact& o, TypeId t) const {
		Fact f;
		f.smin = std::max(smin, o.smin);
		f.smax = std::min(smax, o.smax);
		f.umin = std::max(umin, o.umin);
		f.umax = std::min(umax, o.umax);
		f.trailingZeros = std::max(trailingZeros, o.trailingZeros);
		f.nonZero = nonZero || o.nonZero;
		f.empty = empty || o.empty;
		return f.normalized(t);
	}
	/// What holds for a value that is one of the two.
	[[nodiscard]] Fact join(const Fact& o) const {
		Fact f;
		f.smin = std::min(smin, o.smin);
		f.smax = std::max(smax, o.smax);
		f.umin = std::min(umin, o.umin);
		f.umax = std::max(umax, o.umax);
		f.trailingZeros = std::min(trailingZeros, o.trailingZeros);
		f.nonZero = nonZero && o.nonZero;
		return f;
	}
	/// The one bit pattern the value can have, if there is only one.
	[[nodiscard]] std::optional<uint64_t> single(TypeId t) const {
		if (empty) {
			return std::nullopt;
		}
		if (umin == umax) {
			return umin;
		}
		if (smin == smax) {
			return nir::semantics::canon(static_cast<uint64_t>(smin), t);
		}
		return std::nullopt;
	}
};

/// Facts about the result of a binary integer (or `ptr` plus `i64`) operation from those of its operands. Every rule
/// returns `any` where the operation may wrap.
inline Fact binaryFact(nir::Op op, uint8_t flags, TypeId t, const Fact& a, const Fact& b) {
	using nir::Op;
	const uint32_t width = nir::semantics::widthOf(t);
	const bool isUnsigned = nir::hasUnsignedBit(flags);
	auto both = [t](const Fact& x, const Fact& y) {
		return x.meet(y, t);
	};
	auto upToPowerOfTwo = [](uint64_t v) {
		return v == 0 ? 0 : ~0ull >> std::countl_zero(v);
	};
	Fact r = Fact::any(t);
	switch (op) {
	case Op::Add:
		r = both(Fact::signedRange(Wide(a.smin) + b.smin, Wide(a.smax) + b.smax, t),
		         Fact::unsignedRange(Wide(a.umin) + b.umin, Wide(a.umax) + b.umax, t));
		r.trailingZeros = std::max(r.trailingZeros, std::min(a.trailingZeros, b.trailingZeros));
		break;
	case Op::Sub:
		r = both(Fact::signedRange(Wide(a.smin) - b.smax, Wide(a.smax) - b.smin, t),
		         Fact::unsignedRange(Wide(a.umin) - b.umax, Wide(a.umax) - b.umin, t));
		r.trailingZeros = std::max(r.trailingZeros, std::min(a.trailingZeros, b.trailingZeros));
		break;
	case Op::Mul: {
		const Wide c[4] = {Wide(a.smin) * b.smin, Wide(a.smin) * b.smax, Wide(a.smax) * b.smin, Wide(a.smax) * b.smax};
		r = Fact::signedRange(*std::min_element(c, c + 4), *std::max_element(c, c + 4), t);
		// the product of two unsigned 64-bit bounds does not fit the signed 128-bit type
		if (std::bit_width(a.umax) + std::bit_width(b.umax) <= 64) {
			r = both(r, Fact::unsignedRange(Wide(a.umin) * b.umin, Wide(a.umax) * b.umax, t));
		}
		r.trailingZeros = static_cast<uint8_t>(std::min<uint32_t>(width, uint32_t(a.trailingZeros) + b.trailingZeros));
		break;
	}
	case Op::Div:
		if (isUnsigned || (a.smin >= 0 && b.smin >= 0)) {
			if (b.umin > 0) {
				r = Fact::unsignedRange(a.umin / b.umax, a.umax / b.umin, t);
			} else {
				r = Fact::unsignedRange(0, a.umax, t); // a zero divisor has no result
			}
		}
		break;
	case Op::Rem:
		if (isUnsigned || (a.smin >= 0 && b.smin >= 0)) {
			r = Fact::unsignedRange(0, std::min(a.umax, b.umax == 0 ? 0 : b.umax - 1), t);
		} else if (b.smin > 0) {
			r = Fact::signedRange(a.smin >= 0 ? 0 : -(Wide(b.smax) - 1), a.smax <= 0 ? 0 : Wide(b.smax) - 1, t);
		}
		break;
	case Op::BAnd:
		r = Fact::unsignedRange(0, std::min(a.umax, b.umax), t);
		r.trailingZeros = std::max(a.trailingZeros, b.trailingZeros);
		break;
	case Op::BOr:
		r = Fact::unsignedRange(std::max(a.umin, b.umin), upToPowerOfTwo(a.umax | b.umax), t);
		r.trailingZeros = std::min(a.trailingZeros, b.trailingZeros);
		r.nonZero = a.nonZero || b.nonZero;
		break;
	case Op::BXor:
		r = Fact::unsignedRange(0, upToPowerOfTwo(a.umax | b.umax), t);
		r.trailingZeros = std::min(a.trailingZeros, b.trailingZeros);
		break;
	case Op::Shl:
		if (const auto amount = b.single(t)) {
			const auto k = static_cast<uint32_t>(*amount % width);
			if (static_cast<uint32_t>(std::bit_width(a.umax)) + k <= width) {
				r = Fact::unsignedRange(Wide(a.umin) << k, Wide(a.umax) << k, t);
			}
			r.trailingZeros = static_cast<uint8_t>(std::min<uint32_t>(width, a.trailingZeros + k));
		}
		break;
	case Op::Shr:
		if (const auto amount = b.single(t)) {
			const auto k = static_cast<uint32_t>(*amount % width);
			r = isUnsigned ? Fact::unsignedRange(a.umin >> k, a.umax >> k, t)
			               : Fact::signedRange(a.smin >> k, a.smax >> k, t);
			if (a.trailingZeros < width) {
				r.trailingZeros = static_cast<uint8_t>(a.trailingZeros > k ? a.trailingZeros - k : 0);
			}
		}
		break;
	default:
		break;
	}
	return r.normalized(t);
}

/// Facts about a cast between integers, `bool` and pointers.
inline Fact castFact(nir::CastKind kind, TypeId from, TypeId to, const Fact& a) {
	Fact r = Fact::any(to);
	switch (kind) {
	case nir::CastKind::Sext:
		r = from == TypeId::Bool ? Fact::signedRange(-Wide(a.smax), -Wide(a.smin), to)
		                         : Fact::signedRange(a.smin, a.smax, to);
		r.nonZero = a.nonZero;
		break;
	case nir::CastKind::Zext:
	case nir::CastKind::PtrToInt:
	case nir::CastKind::IntToPtr:
		r = Fact::unsignedRange(a.umin, a.umax, to);
		r.nonZero = a.nonZero;
		break;
	case nir::CastKind::Trunc:
		if (a.umax <= unsignedMax(to)) {
			r = Fact::unsignedRange(a.umin, a.umax, to);
		} else if (a.smin >= signedMin(to) && a.smax <= signedMax(to)) {
			r = Fact::signedRange(a.smin, a.smax, to);
		}
		break;
	default:
		return r;
	}
	if (from != TypeId::Bool) {
		r.trailingZeros = static_cast<uint8_t>(std::min<uint32_t>(a.trailingZeros, nir::semantics::widthOf(to)));
	}
	return r.normalized(to);
}

} // namespace nautilus::specialization
