#pragma once

#include "Ast.hpp"
#include "Types.hpp"
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <type_traits>

#ifdef NAUTILUS_FUZZ_HAS_EXTENSIONS
#include <nautilus/builtin/int128/int128.hpp>
#include <nautilus/builtin/plugin.hpp>
#include <nautilus/simd/plugin.hpp>
#include <nautilus/vector.hpp>
#endif

namespace nautilus::fuzz {

/// The extension mode (NAUTILUS_FUZZ_EXTENSIONS=1, docs/plans/nautilus-0.4/04-extensions.md §5): the operators of the
/// generated programs run on values of extension types. An operand is broadcast to a `val<vec<T>>` (float, double,
/// int32_t, int64_t) or widened to a `val<__int128>` (every integer type; int64_t takes turns), the operation is the
/// one of that type, and a lane or the low half is the result. The merged value of an `if` and the accumulator of a
/// loop are kept in the extension type, so values of it cross control flow. What is computed is what the scalar
/// operator computes, so the oracle is the same, and the configs run every backend with the handlers, with the
/// fallbacks alone and with the traits ignored (Harness.hpp).
inline bool extensionMode() {
#ifdef NAUTILUS_FUZZ_HAS_EXTENSIONS
	static const bool on = std::getenv("NAUTILUS_FUZZ_EXTENSIONS") != nullptr;
	return on;
#else
	return false;
#endif
}

namespace detail {

template <typename T>
inline constexpr bool fitsVector = std::is_same_v<T, float> || std::is_same_v<T, double> ||
                                   std::is_same_v<T, int32_t> || std::is_same_v<T, int64_t>;
template <typename T>
inline constexpr bool fitsInt128 = std::is_integral_v<T> && !std::is_same_v<T, bool>;

#ifdef NAUTILUS_FUZZ_HAS_EXTENSIONS

template <typename T>
struct VectorForm {
	using Value = val<vec<T>>;
	static Value widen(const val<T>& v) {
		return Value::Broadcast(v);
	}
	/// Lane 0 or the last one: every lane has the same value.
	static val<T> narrow(const Value& v, int idx) {
		return v.Get(val<int32_t>((idx & 1) != 0 ? static_cast<int32_t>(vec<T>::Lanes()) - 1 : 0));
	}
	static val<T> choose(const val<bool>& c, const val<T>& t, const val<T>& f, int idx) {
		const Value mask = widen(select(c, val<T>(T(1)), val<T>(T(0)))) != widen(val<T>(T(0)));
		return narrow(Blend(mask, widen(t), widen(f)), idx);
	}
	static val<T> truth(const Value& mask, int idx) {
		// a mask lane is all ones, which is a NaN as a float: a lane-wise choice reads it
		return narrow(Blend(mask, widen(val<T>(T(1))), widen(val<T>(T(0)))), idx);
	}
};

template <typename T>
struct Int128Form {
	using Value = val<__int128>;
	static Value widen(const val<T>& v) {
		return Value(v);
	}
	static val<T> narrow(const Value& v, int) {
		return static_cast<val<T>>(v);
	}
	static val<T> truth(const val<bool>& v, int) {
		return select(v, val<T>(T(1)), val<T>(T(0)));
	}
};

/// `l kind r` computed in the form F, or nothing if F has no such operation.
template <typename F, typename T>
std::optional<val<T>> extensionBinary(Kind kind, const val<T>& left, const val<T>& right, int idx) {
	const auto l = F::widen(left), r = F::widen(right);
	switch (kind) {
	case Kind::Add:
		return F::narrow(l + r, idx);
	case Kind::Sub:
		return F::narrow(l - r, idx);
	case Kind::Mul:
		return F::narrow(l * r, idx);
	case Kind::Eq:
		return F::truth(l == r, idx);
	case Kind::Ne:
		return F::truth(l != r, idx);
	case Kind::Lt:
		return F::truth(l < r, idx);
	case Kind::Le:
		return F::truth(l <= r, idx);
	case Kind::Gt:
		return F::truth(l > r, idx);
	case Kind::Ge:
		return F::truth(l >= r, idx);
	case Kind::Div:
		return F::narrow(l / r, idx); // the program has made an integer divisor safe
	default:
		break;
	}
	if constexpr (std::is_integral_v<T>) {
		switch (kind) {
		case Kind::And:
			return F::narrow(l & r, idx);
		case Kind::Or:
			return F::narrow(l | r, idx);
		case Kind::Xor:
			return F::narrow(l ^ r, idx);
		default:
			break;
		}
		if constexpr (std::is_same_v<F, Int128Form<T>>) {
			// the amount is below the width of T
			const auto amount = static_cast<val<uint32_t>>(static_cast<val<uint64_t>>(right));
			switch (kind) {
			case Kind::Mod:
				return F::narrow(l % r, idx);
			case Kind::Shl:
				return F::narrow(l << amount, idx);
			case Kind::Shr:
				return F::narrow(l >> amount, idx);
			default:
				break;
			}
		} else {
			switch (kind) {
			case Kind::Shl:
				return F::narrow(l << r, idx);
			case Kind::Shr:
				return F::narrow(l >> r, idx);
			default:
				break;
			}
		}
	}
	return std::nullopt;
}

template <typename T>
using ExtensionForm = std::conditional_t<fitsVector<T>, VectorForm<T>, Int128Form<T>>;

#endif

/// The binary operator @p kind on extension values in the extension mode; nothing: use the scalar operator.
template <typename T>
std::optional<val<T>> tryExtensionBinary([[maybe_unused]] Kind kind, [[maybe_unused]] const val<T>& l,
                                         [[maybe_unused]] const val<T>& r, [[maybe_unused]] int idx) {
#ifdef NAUTILUS_FUZZ_HAS_EXTENSIONS
	if (extensionMode()) {
		if constexpr (fitsVector<T> && fitsInt128<T>) {
			if ((idx & 2) != 0) {
				return extensionBinary<Int128Form<T>>(kind, l, r, idx);
			}
		}
		if constexpr (fitsVector<T> || fitsInt128<T>) {
			return extensionBinary<ExtensionForm<T>>(kind, l, r, idx);
		}
	}
#endif
	return std::nullopt;
}

/// `c ? t : f` as a blend, in the extension mode.
template <typename T>
std::optional<val<T>> tryExtensionSelect([[maybe_unused]] const val<bool>& c, [[maybe_unused]] const val<T>& t,
                                         [[maybe_unused]] const val<T>& f, [[maybe_unused]] int idx) {
#ifdef NAUTILUS_FUZZ_HAS_EXTENSIONS
	if constexpr (fitsVector<T>) {
		if (extensionMode()) {
			return VectorForm<T>::choose(c, t, f, idx);
		}
	}
#endif
	return std::nullopt;
}

/// A scalar that is assigned across control flow. In the extension mode the value is held in the extension type, so
/// that the merge of the branches and the loop-carried value are of that type.
template <typename T>
class CarriedValue {
public:
	explicit CarriedValue(const val<T>& v) : scalar_(v) {
#ifdef NAUTILUS_FUZZ_HAS_EXTENSIONS
		if constexpr (carries) {
			if (extensionMode()) {
				wide_.emplace(ExtensionForm<T>::widen(v));
			}
		}
#endif
	}
	void set(const val<T>& v) {
#ifdef NAUTILUS_FUZZ_HAS_EXTENSIONS
		if constexpr (carries) {
			if (wide_) {
				*wide_ = ExtensionForm<T>::widen(v);
				return;
			}
		}
#endif
		scalar_ = v;
	}
	[[nodiscard]] val<T> get([[maybe_unused]] int idx) const {
#ifdef NAUTILUS_FUZZ_HAS_EXTENSIONS
		if constexpr (carries) {
			if (wide_) {
				return ExtensionForm<T>::narrow(*wide_, idx);
			}
		}
#endif
		return scalar_;
	}

private:
	static constexpr bool carries = fitsVector<T> || fitsInt128<T>;
	val<T> scalar_;
#ifdef NAUTILUS_FUZZ_HAS_EXTENSIONS
	struct None {};
	std::conditional_t<carries, std::optional<typename std::conditional_t<carries, ExtensionForm<T>, VectorForm<float>>::Value>,
	                   None>
	    wide_;
#endif
};

} // namespace detail
} // namespace nautilus::fuzz
