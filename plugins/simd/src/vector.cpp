// `val<vec<T>>`: in a trace, each method records operations of vector/VectorOps.hpp, the same that the loop vectorizer
// writes; `simd.legalize` and the lowerings of the backends do the rest. Without a tracer the lanes are computed here.

#include "nautilus/exceptions/ArithmeticException.hpp"
#include "nautilus/static.hpp"
#include "vector/VectorOps.hpp"
#include "vector/VectorTarget.hpp"
#include <algorithm>
#include <bit>
#include <cmath>
#include <initializer_list>
#include <limits>
#include <nautilus/vector.hpp>
#include <stdexcept>
#include <string>
#include <vector>

namespace nautilus {

static size_t simd_width_override = 0;

size_t RuntimeSimdWidth() {
	if (simd_width_override != 0) {
		return simd_width_override;
	}
	static const size_t width = simd::hostVectorBytes();
	return width;
}

void SetSimdWidth(size_t widthInBytes) {
	simd_width_override = widthInBytes;
}

void ResetSimdWidth() {
	simd_width_override = 0;
}

namespace {

/// The unsigned integer with the bits of a lane.
template <typename T>
using Bits = std::conditional_t<sizeof(T) == 4, uint32_t, uint64_t>;

template <typename T>
Bits<T> bitsOf(T value) {
	return std::bit_cast<Bits<T>>(value);
}
template <typename T>
T fromBits(Bits<T> bits) {
	return std::bit_cast<T>(bits);
}

/// Integer division as the `div` of the core: a zero divisor, and the minimum divided by -1, throw.
template <typename T>
T divideLane(T a, T b) {
	if constexpr (std::is_integral_v<T>) {
		if (b == 0 || (std::is_signed_v<T> && b == static_cast<T>(-1) && a == std::numeric_limits<T>::min())) {
			throw ArithmeticException("integer division or remainder by zero, or the minimum divided by -1");
		}
	}
	return a / b;
}

template <typename T>
T binaryLane(detail::VectorBinary op, T a, T b) {
	using Op = detail::VectorBinary;
	constexpr Bits<T> amount = sizeof(T) * 8 - 1;
	const auto x = bitsOf(a), y = bitsOf(b);
	if constexpr (std::is_integral_v<T>) {
		// (unsigned: a signed overflow wraps, as in compiled code)
		switch (op) {
		case Op::Add:
			return fromBits<T>(x + y);
		case Op::Sub:
			return fromBits<T>(x - y);
		case Op::Mul:
			return fromBits<T>(x * y);
		case Op::Shl:
			return fromBits<T>(x << (y & amount));
		case Op::Shr:
			return static_cast<T>(a >> (y & amount));
		case Op::ShrLogical:
			return fromBits<T>(x >> (y & amount));
		default:
			break;
		}
	}
	switch (op) {
	case Op::Add:
		return a + b;
	case Op::Sub:
		return a - b;
	case Op::Mul:
		return a * b;
	case Op::Div:
		return divideLane(a, b);
	case Op::Min:
		return b < a ? b : a;
	case Op::Max:
		return a < b ? b : a;
	case Op::And:
		return fromBits<T>(x & y);
	case Op::Or:
		return fromBits<T>(x | y);
	case Op::Xor:
		return fromBits<T>(x ^ y);
	default:
		return a;
	}
}

template <typename T>
bool compareLane(detail::VectorCompare how, T a, T b) {
	switch (how) {
	case detail::VectorCompare::Eq:
		return a == b;
	case detail::VectorCompare::Ne:
		return a != b;
	case detail::VectorCompare::Lt:
		return a < b;
	case detail::VectorCompare::Le:
		return a <= b;
	case detail::VectorCompare::Gt:
		return a > b;
	case detail::VectorCompare::Ge:
		break;
	}
	return a >= b;
}

} // namespace

/// Writes the operations of a trace for lanes of T, and computes outside of one.
template <typename T>
struct val<vec<T>>::Access {
	static val lanes(auto&& lane) {
		Lane result {};
		for (size_t k = 0; k < Lanes(); ++k) {
			result[k] = lane(k);
		}
		return val(result);
	}
	template <typename V>
	static V raw(const val<V>& value) {
		return details::RawValueResolver<V>::getRawValue(value);
	}

#ifdef ENABLE_TRACING
	using VOp = simd::VOp;
	using Ref = tracing::TypedValueRef;

	static constexpr bool isFloat = std::is_floating_point_v<T>;
	static constexpr uint8_t isUnsigned = std::is_unsigned_v<T> ? 1 : 0;
	static constexpr nir::TypeId INT = sizeof(T) == 4 ? nir::TypeId::I32 : nir::TypeId::I64;
	static constexpr nir::TypeId ELEM = !isFloat ? INT : sizeof(T) == 4 ? nir::TypeId::F32 : nir::TypeId::F64;

	/// The types with the lanes of the vector: of the elements, of integers of their size, and the mask.
	static nir::TypeId vector() {
		return simd::typeOf(ELEM, static_cast<uint32_t>(Lanes()));
	}
	static nir::TypeId integers() {
		return simd::typeOf(INT, static_cast<uint32_t>(Lanes()));
	}
	static nir::TypeId mask() {
		return simd::maskOf(static_cast<uint32_t>(Lanes()));
	}

	static Ref emit(VOp op, nir::TypeId type, std::initializer_list<Ref> inputs, std::vector<uint32_t> immediates = {},
	                uint8_t flags = 0) {
		return tracing::traceExtOp(simd::opcodeOf(op), static_cast<uint8_t>(type), std::vector<Ref>(inputs), immediates,
		                           flags);
	}
	template <typename V>
	static Ref ref(const val<V>& value) {
		return details::StateResolver<const val<V>&>::getState(value);
	}
	/// A scalar of the result type (the type id of a trace does not say whether it is signed).
	template <typename V>
	static val<V> scalar(Ref r) {
		r.type = tracing::TypeResolver<V>::to_type();
		return val<V>(r);
	}
	static Ref constant(Bits<T> bits) {
		return tracing::traceConstant(bits);
	}
	static Ref splat(Bits<T> bits) {
		return emit(VOp::Splat, integers(), {constant(bits)});
	}
	/// The bits of the lanes as integers, and back.
	static Ref bits(const Ref& v) {
		return isFloat ? emit(VOp::Cast, integers(), {v}, {}, 9) : v;
	}
	static Ref lanesOf(const Ref& v) {
		return isFloat ? emit(VOp::Cast, vector(), {v}, {}, 9) : v;
	}
	/// Whether the bits of a lane are not all 0. The legalizer sees through this where the lanes come from compares.
	static Ref maskOf(const Ref& v) {
		return emit(VOp::Cmp, mask(), {bits(v), splat(0)}, {}, 1);
	}
	static Ref all() {
		return emit(VOp::Splat, mask(), {tracing::traceConstant(true)});
	}
	static Ref indices(const val<const int32_t*>& from) {
		return emit(VOp::Load, simd::typeOf(nir::TypeId::I32, static_cast<uint32_t>(Lanes())), {ref(from)});
	}

	static Ref binary(Binary op, const Ref& a, const Ref& b) {
		switch (op) {
		case Binary::Add:
			return emit(VOp::Add, vector(), {a, b});
		case Binary::Sub:
			return emit(VOp::Sub, vector(), {a, b});
		case Binary::Mul:
			return emit(VOp::Mul, vector(), {a, b});
		case Binary::Div:
			return isFloat ? emit(VOp::Div, vector(), {a, b}) : divided(a, b);
		case Binary::Min:
			return emit(VOp::Min, vector(), {a, b}, {}, isUnsigned);
		case Binary::Max:
			return emit(VOp::Max, vector(), {a, b}, {}, isUnsigned);
		case Binary::And:
			return lanesOf(emit(VOp::BAnd, integers(), {bits(a), bits(b)}));
		case Binary::Or:
			return lanesOf(emit(VOp::BOr, integers(), {bits(a), bits(b)}));
		case Binary::Xor:
			return lanesOf(emit(VOp::BXor, integers(), {bits(a), bits(b)}));
		case Binary::Shl:
			return emit(VOp::Shl, vector(), {a, b});
		case Binary::Shr:
			return emit(VOp::Shr, vector(), {a, b}, {}, isUnsigned);
		case Binary::ShrLogical:
			break;
		}
		return emit(VOp::Shr, vector(), {a, b}, {}, 1);
	}
	/// No CPU divides integers lane by lane: the division of the core does, with its checks.
	static Ref divided(const Ref& a, const Ref& b) {
		Ref result = a;
		for (static_val<uint32_t> k = 0; k < static_cast<uint32_t>(Lanes()); k++) {
			const uint32_t lane = k;
			const val<T> quotient =
			    scalar<T>(emit(VOp::Extract, ELEM, {a}, {lane})) / scalar<T>(emit(VOp::Extract, ELEM, {b}, {lane}));
			result = emit(VOp::Insert, vector(), {result, ref(quotient)}, {lane});
		}
		return result;
	}
	/// Memory that holds the vector, for a lane that only the running code knows.
	static val<T*> spilled(const Ref& v) {
		const Ref slot = tracing::traceAlloca(Lanes() * sizeof(T), 16);
		emit(VOp::Store, nir::TypeId::Void, {slot, v});
		return val<T*>(slot);
	}
	static val<int32_t> wrapped(const val<int32_t>& idx) {
		return idx & static_cast<int32_t>(Lanes() - 1);
	}
#endif
};

#ifdef ENABLE_TRACING
#define NAUTILUS_IF_TRACING(...)                                                                                       \
	if (tracing::inTracer()) {                                                                                         \
		__VA_ARGS__;                                                                                                   \
	}
#else
#define NAUTILUS_IF_TRACING(...)
#endif

template <typename T>
val<vec<T>> val<vec<T>>::Load(val<const T*> ptr) {
	NAUTILUS_IF_TRACING(return val(Access::emit(simd::VOp::Load, Access::vector(), {Access::ref(ptr)})))
	const T* from = Access::raw(ptr);
	return Access::lanes([&](size_t k) { return from[k]; });
}

template <typename T>
void val<vec<T>>::Store(val<T*> ptr) const {
	NAUTILUS_IF_TRACING(Access::emit(simd::VOp::Store, nir::TypeId::Void, {Access::ref(ptr), state}); return)
	std::copy_n(lanes_.begin(), Lanes(), Access::raw(ptr));
}

template <typename T>
val<vec<T>> val<vec<T>>::Broadcast(val<T> scalar) {
	NAUTILUS_IF_TRACING(return val(Access::emit(simd::VOp::Splat, Access::vector(), {Access::ref(scalar)})))
	return Access::lanes([&](size_t) { return Access::raw(scalar); });
}

template <typename T>
val<vec<T>> val<vec<T>>::gather(val<const T*> base, val<const int32_t*> indices) {
	NAUTILUS_IF_TRACING(return val(Access::emit(simd::VOp::Gather, Access::vector(),
	                                            {Access::ref(base), Access::indices(indices), Access::all()})))
	const T* from = Access::raw(base);
	const int32_t* at = Access::raw(indices);
	return Access::lanes([&](size_t k) { return from[at[k]]; });
}

template <typename T>
void val<vec<T>>::scatter(val<T*> base, val<const int32_t*> indices) const {
	NAUTILUS_IF_TRACING(Access::emit(simd::VOp::Scatter, nir::TypeId::Void,
	                                 {Access::ref(base), Access::indices(indices), state, Access::all()});
	                    return)
	T* to = Access::raw(base);
	// (the indices are read before the first store, which may change them)
	std::array<int32_t, vec<T>::max_lanes> at {};
	std::copy_n(Access::raw(indices), Lanes(), at.begin());
	for (size_t k = 0; k < Lanes(); ++k) {
		to[at[k]] = lanes_[k];
	}
}

template <typename T>
val<int32_t> val<vec<T>>::CompressStore(val<T*> dst, const val& mask) const {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		const auto on = Access::maskOf(mask.state);
		Access::emit(simd::VOp::StorePacked, nir::TypeId::Void, {Access::ref(dst), state, on});
		return static_cast<val<int32_t>>(
		    Access::template scalar<int64_t>(Access::emit(simd::VOp::Count, nir::TypeId::I64, {on})));
	}
#endif
	T* to = Access::raw(dst);
	int32_t count = 0;
	for (size_t k = 0; k < Lanes(); ++k) {
		if (bitsOf(mask.lanes_[k]) != 0) {
			to[count++] = lanes_[k];
		}
	}
	return count;
}

template <typename T>
val<vec<T>> val<vec<T>>::Shuffle(const val& a, const val& b, const int32_t* idx) {
	std::vector<uint32_t> which;
	for (size_t k = 0; k < Lanes(); ++k) {
		if (idx[k] < 0 || static_cast<size_t>(idx[k]) >= 2 * Lanes()) {
			throw std::out_of_range("Shuffle: lane " + std::to_string(idx[k]) + " of two vectors with " +
			                        std::to_string(Lanes()) + " lanes each");
		}
		which.push_back(static_cast<uint32_t>(idx[k]));
	}
	NAUTILUS_IF_TRACING(return val(Access::emit(simd::VOp::Shuffle, Access::vector(), {a.state, b.state}, which)))
	return Access::lanes(
	    [&](size_t k) { return which[k] < Lanes() ? a.lanes_[which[k]] : b.lanes_[which[k] - Lanes()]; });
}

template <typename T>
uint32_t val<vec<T>>::checkedLane(int64_t idx) {
	if (idx < 0 || static_cast<size_t>(idx) >= Lanes()) {
		throw std::out_of_range("a vector of " + std::to_string(Lanes()) + " lanes has no lane " + std::to_string(idx));
	}
	return static_cast<uint32_t>(idx);
}

template <typename T>
val<T> val<vec<T>>::get(uint32_t lane) const {
	NAUTILUS_IF_TRACING(
	    return Access::template scalar<T>(Access::emit(simd::VOp::Extract, Access::ELEM, {state}, {lane})))
	return lanes_[lane];
}

template <typename T>
val<vec<T>> val<vec<T>>::set(uint32_t lane, val<T> value) const {
	NAUTILUS_IF_TRACING(
	    return val(Access::emit(simd::VOp::Insert, Access::vector(), {state, Access::ref(value)}, {lane})))
	Lane result = lanes_;
	result[lane] = Access::raw(value);
	return val(result);
}

template <typename T>
val<T> val<vec<T>>::Get(val<int32_t> idx) const {
	NAUTILUS_IF_TRACING(return *(Access::spilled(state) + Access::wrapped(idx)))
	return lanes_[static_cast<uint32_t>(Access::raw(idx)) % Lanes()];
}

template <typename T>
val<vec<T>> val<vec<T>>::Set(val<int32_t> idx, val<T> value) const {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		const auto slot = Access::spilled(state);
		*(slot + Access::wrapped(idx)) = value;
		return val(Access::emit(simd::VOp::Load, Access::vector(), {Access::ref(slot)}));
	}
#endif
	return set(static_cast<uint32_t>(Access::raw(idx)) % Lanes(), value);
}

template <typename T>
val<vec<T>> val<vec<T>>::Abs() const {
	if constexpr (std::is_unsigned_v<T>) {
		return *this;
	} else if constexpr (std::is_floating_point_v<T>) {
		constexpr auto magnitude = std::numeric_limits<Bits<T>>::max() >> 1;
		NAUTILUS_IF_TRACING(return val(Access::lanesOf(
		    Access::emit(simd::VOp::BAnd, Access::integers(), {Access::bits(state), Access::splat(magnitude)}))))
		return Access::lanes([&](size_t k) { return fromBits<T>(bitsOf(lanes_[k]) & magnitude); });
	} else {
		return Max(*this, negated());
	}
}

template <typename T>
val<vec<T>> val<vec<T>>::negated() const {
	if constexpr (std::is_floating_point_v<T>) {
		NAUTILUS_IF_TRACING(return val(Access::emit(simd::VOp::FNeg, Access::vector(), {state})))
		return Access::lanes([&](size_t k) { return -lanes_[k]; });
	} else {
		NAUTILUS_IF_TRACING(return val(Access::emit(simd::VOp::Sub, Access::vector(), {Access::splat(0), state})))
		return Access::lanes([&](size_t k) { return binaryLane(Binary::Sub, T {0}, lanes_[k]); });
	}
}

template <typename T>
val<T> val<vec<T>>::reduce(detail::VectorReduce how) const {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		constexpr auto MIN = std::is_unsigned_v<T> ? simd::Reduction::UMin : simd::Reduction::SMin;
		constexpr auto MAX = std::is_unsigned_v<T> ? simd::Reduction::UMax : simd::Reduction::SMax;
		const auto flags = how == detail::VectorReduce::Add   ? simd::Reduction::Add
		                   : how == detail::VectorReduce::Min ? MIN
		                                                      : MAX;
		return Access::template scalar<T>(
		    Access::emit(simd::VOp::Reduce, Access::ELEM, {state}, {}, static_cast<uint8_t>(flags)));
	}
#endif
	const auto op = how == detail::VectorReduce::Add   ? Binary::Add
	                : how == detail::VectorReduce::Min ? Binary::Min
	                                                   : Binary::Max;
	Lane left = lanes_;
	for (size_t half = Lanes() / 2; half != 0; half /= 2) {
		for (size_t k = 0; k < half; ++k) {
			left[k] = binaryLane(op, left[k], left[k + half]);
		}
	}
	return left[0];
}

template <typename T>
val<vec<T>> val<vec<T>>::binary(Binary op, const val& a, const val& b) {
	NAUTILUS_IF_TRACING(return val(Access::binary(op, a.state, b.state)))
	return Access::lanes([&](size_t k) { return binaryLane(op, a.lanes_[k], b.lanes_[k]); });
}

template <typename T>
val<vec<T>> val<vec<T>>::compare(Compare how, const val& a, const val& b) {
#ifdef ENABLE_TRACING
	if (tracing::inTracer()) {
		// (the predicates of `cmp` are in the order of VectorCompare; the unsigned order is a flag)
		const bool ordered = how != Compare::Eq && how != Compare::Ne;
		const auto flags = static_cast<uint8_t>(static_cast<uint8_t>(how) | (ordered && Access::isUnsigned ? 8 : 0));
		const auto on = Access::emit(simd::VOp::Cmp, Access::mask(), {a.state, b.state}, {}, flags);
		return val(Access::lanesOf(Access::emit(simd::VOp::Cast, Access::integers(), {on})));
	}
#endif
	return Access::lanes(
	    [&](size_t k) { return fromBits<T>(compareLane(how, a.lanes_[k], b.lanes_[k]) ? ~Bits<T> {0} : Bits<T> {0}); });
}

template <typename T>
val<vec<T>> val<vec<T>>::fma(const val& a, const val& b, const val& c) {
	if constexpr (std::is_floating_point_v<T>) {
		NAUTILUS_IF_TRACING(return val(Access::emit(simd::VOp::Fma, Access::vector(), {a.state, b.state, c.state})))
		return Access::lanes([&](size_t k) { return std::fma(a.lanes_[k], b.lanes_[k], c.lanes_[k]); });
	} else {
		return a; // (`Fma` exists for floats only)
	}
}

template <typename T>
val<vec<T>> val<vec<T>>::Blend(const val& mask, const val& a, const val& b) {
	NAUTILUS_IF_TRACING(
	    return val(Access::emit(simd::VOp::Select, Access::vector(), {Access::maskOf(mask.state), a.state, b.state})))
	return Access::lanes([&](size_t k) { return bitsOf(mask.lanes_[k]) != 0 ? a.lanes_[k] : b.lanes_[k]; });
}

#undef NAUTILUS_IF_TRACING

template class val<vec<float>>;
template class val<vec<double>>;
template class val<vec<int32_t>>;
template class val<vec<int64_t>>;
template class val<vec<uint32_t>>;
template class val<vec<uint64_t>>;

} // namespace nautilus
