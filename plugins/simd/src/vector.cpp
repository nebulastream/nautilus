// `val<vec<T>>`: in a trace, each method records operations of vector/VectorOps.hpp, the same that the loop vectorizer
// writes; `simd.legalize` and the lowerings of the backends do the rest. Outside of a trace, and in one of the 0.3
// tracer, a method is a call of its fallback.

#include "VectorFallbacks.hpp"
#include "nautilus/static.hpp"
#include "vector/VectorOps.hpp"
#include "vector/VectorTarget.hpp"
#include <initializer_list>
#include <limits>
#include <nautilus/vector.hpp>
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

template <typename F>
auto fallbackOf(detail::VectorBinary op) {
	switch (op) {
	case detail::VectorBinary::Add:
		return &F::add;
	case detail::VectorBinary::Sub:
		return &F::sub;
	case detail::VectorBinary::Mul:
		return &F::mul;
	case detail::VectorBinary::Div:
		return &F::div;
	case detail::VectorBinary::Min:
		return &F::min;
	case detail::VectorBinary::Max:
		return &F::max;
	case detail::VectorBinary::And:
		return &F::bitAnd;
	case detail::VectorBinary::Or:
		return &F::bitOr;
	case detail::VectorBinary::Xor:
		return &F::bitXor;
	case detail::VectorBinary::Shl:
		return &F::shl;
	case detail::VectorBinary::Shr:
		return &F::shr;
	case detail::VectorBinary::ShrLogical:
		break;
	}
	return &F::lshr;
}

template <typename F>
auto fallbackOf(detail::VectorCompare how) {
	switch (how) {
	case detail::VectorCompare::Eq:
		return &F::eq;
	case detail::VectorCompare::Ne:
		return &F::ne;
	case detail::VectorCompare::Lt:
		return &F::lt;
	case detail::VectorCompare::Le:
		return &F::le;
	case detail::VectorCompare::Gt:
		return &F::gt;
	case detail::VectorCompare::Ge:
		break;
	}
	return &F::ge;
}

template <typename F>
auto fallbackOf(detail::VectorReduce how) {
	return how == detail::VectorReduce::Add   ? &F::reduceAdd
	       : how == detail::VectorReduce::Min ? &F::reduceMin
	                                          : &F::reduceMax;
}

} // namespace

/// Writes the operations of a trace for lanes of T, and calls the fallbacks where there is none.
template <typename T>
struct val<vec<T>>::Access {
	/// An operand of a fallback: the value of a vector, a scalar as it is.
	static const Value& operand(const val& v) {
		return v.value_;
	}
	template <typename V>
	static const val<V>& operand(const val<V>& v) {
		return v;
	}
	/// Calls `f` with the fallbacks for the number of lanes at hand.
	template <typename F>
	static auto withFallbacks(F&& f) {
		const size_t bytes = Lanes() * sizeof(T);
		if (bytes == 64) {
			return f(simd::Fallbacks<T, 64 / sizeof(T)> {});
		}
		if (bytes == 32) {
			return f(simd::Fallbacks<T, 32 / sizeof(T)> {});
		}
		return f(simd::Fallbacks<T, 16 / sizeof(T)> {});
	}
	/// The vector that the fallback which `pick` takes from the fallbacks computes (outside of NIR traces).
	template <typename Pick, typename... Operands>
	static val vector(Pick&& pick, const Operands&... operands) {
		return withFallbacks([&](auto fallbacks) {
			return val(ext::extensionValue<typename Value::data_type>(0, ext::Operation {uint16_t {0}, pick(fallbacks)},
			                                                          operand(operands)...));
		});
	}
	/// The same for a scalar result, or none.
	template <typename Pick, typename... Operands>
	static auto call(Pick&& pick, const Operands&... operands) {
		return withFallbacks([&](auto fallbacks) {
			return ext::extensionCall(ext::Operation {uint16_t {0}, pick(fallbacks)}, operand(operands)...);
		});
	}

#ifdef ENABLE_TRACING
	using VOp = simd::VOp;
	using Ref = tracing::TypedValueRef;
	using Bits = simd::LaneBits<T>;

	static constexpr bool isFloat = std::is_floating_point_v<T>;
	static constexpr uint8_t isUnsigned = std::is_unsigned_v<T> ? 1 : 0;
	static constexpr nir::TypeId INT = sizeof(T) == 4 ? nir::TypeId::I32 : nir::TypeId::I64;
	static constexpr nir::TypeId ELEM = !isFloat ? INT : sizeof(T) == 4 ? nir::TypeId::F32 : nir::TypeId::F64;

	/// The types with the lanes of the vector: of the elements, of integers of their size, and the mask.
	static nir::TypeId vectorType() {
		return simd::typeOf(ELEM, static_cast<uint32_t>(Lanes()));
	}
	static nir::TypeId integers() {
		return simd::typeOf(INT, static_cast<uint32_t>(Lanes()));
	}
	static nir::TypeId mask() {
		return simd::maskOf(static_cast<uint32_t>(Lanes()));
	}

	static Ref emit(VOp op, nir::TypeId type, std::initializer_list<Ref> inputs,
	                std::initializer_list<uint32_t> immediates = {}, uint8_t flags = 0) {
		return tracing::traceExtOp(simd::opcodeOf(op), static_cast<uint8_t>(type), inputs, immediates, flags);
	}
	template <typename V>
	static Ref ref(const val<V>& value) {
		return details::StateResolver<const val<V>&>::getState(value);
	}
	static Ref ref(const val& value) {
		return value.value_.state;
	}
	static val vectorOf(const Ref& r) {
		return val(Value(r));
	}
	/// A scalar of the result type (the type id of a trace does not say whether it is signed).
	template <typename V>
	static val<V> scalar(Ref r) {
		r.type = tracing::TypeResolver<V>::to_type();
		return val<V>(r);
	}
	static Ref constant(Bits bits) {
		return tracing::traceConstant(bits);
	}
	static Ref splat(Bits bits) {
		return emit(VOp::Splat, integers(), {constant(bits)});
	}
	/// The bits of the lanes as integers, and back.
	static Ref bits(const Ref& v) {
		return isFloat ? emit(VOp::Cast, integers(), {v}, {}, 9) : v;
	}
	static Ref lanesOf(const Ref& v) {
		return isFloat ? emit(VOp::Cast, vectorType(), {v}, {}, 9) : v;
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
			return emit(VOp::Add, vectorType(), {a, b});
		case Binary::Sub:
			return emit(VOp::Sub, vectorType(), {a, b});
		case Binary::Mul:
			return emit(VOp::Mul, vectorType(), {a, b});
		case Binary::Div:
			return isFloat ? emit(VOp::Div, vectorType(), {a, b}) : divided(a, b);
		case Binary::Min:
			return emit(VOp::Min, vectorType(), {a, b}, {}, isUnsigned);
		case Binary::Max:
			return emit(VOp::Max, vectorType(), {a, b}, {}, isUnsigned);
		case Binary::And:
			return lanesOf(emit(VOp::BAnd, integers(), {bits(a), bits(b)}));
		case Binary::Or:
			return lanesOf(emit(VOp::BOr, integers(), {bits(a), bits(b)}));
		case Binary::Xor:
			return lanesOf(emit(VOp::BXor, integers(), {bits(a), bits(b)}));
		case Binary::Shl:
			return emit(VOp::Shl, vectorType(), {a, b});
		case Binary::Shr:
			return emit(VOp::Shr, vectorType(), {a, b}, {}, isUnsigned);
		case Binary::ShrLogical:
			break;
		}
		return emit(VOp::Shr, vectorType(), {a, b}, {}, 1);
	}
	/// No CPU divides integers lane by lane: the division of the core does, with its checks.
	static Ref divided(const Ref& a, const Ref& b) {
		Ref result = a;
		for (static_val<uint32_t> k = 0; k < static_cast<uint32_t>(Lanes()); k++) {
			const uint32_t lane = k;
			const val<T> quotient =
			    scalar<T>(emit(VOp::Extract, ELEM, {a}, {lane})) / scalar<T>(emit(VOp::Extract, ELEM, {b}, {lane}));
			result = emit(VOp::Insert, vectorType(), {result, ref(quotient)}, {lane});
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

/// In a NIR trace a method records its operations, otherwise it goes on to the call of its fallback.
#ifdef ENABLE_TRACING
#define NAUTILUS_IF_TRACING(...)                                                                                       \
	if (ext::detail::tracesOperations()) {                                                                             \
		__VA_ARGS__;                                                                                                   \
	}
#else
#define NAUTILUS_IF_TRACING(...)
#endif
/// The function of the fallbacks with this name.
#define NAUTILUS_FALLBACK(name)                                                                                        \
	[](auto fallbacks) {                                                                                               \
		return &decltype(fallbacks)::name;                                                                             \
	}

template <typename T>
val<vec<T>>::val(ptr_type ptr) : val(Load(static_cast<val<T*>>(ptr))) {
}

template <typename T>
typename val<vec<T>>::ptr_type val<vec<T>>::Data() const {
#ifdef ENABLE_TRACING
	if (ext::detail::tracesOperations()) {
		const auto slot = ext::detail::newSlot<typename Value::data_type>();
		Access::emit(simd::VOp::Store, nir::TypeId::Void, {slot, value_.state});
		return ptr_type(slot);
	}
#endif
	return value_.address();
}

template <typename T>
val<vec<T>> val<vec<T>>::Load(val<const T*> ptr) {
	NAUTILUS_IF_TRACING(
	    return Access::vectorOf(Access::emit(simd::VOp::Load, Access::vectorType(), {Access::ref(ptr)})))
	return Access::vector(NAUTILUS_FALLBACK(load), ptr);
}

template <typename T>
void val<vec<T>>::Store(val<T*> ptr) const {
	NAUTILUS_IF_TRACING(Access::emit(simd::VOp::Store, nir::TypeId::Void, {Access::ref(ptr), value_.state}); return)
	Access::call(NAUTILUS_FALLBACK(store), ptr, *this);
}

template <typename T>
val<vec<T>> val<vec<T>>::Broadcast(val<T> scalar) {
	NAUTILUS_IF_TRACING(
	    return Access::vectorOf(Access::emit(simd::VOp::Splat, Access::vectorType(), {Access::ref(scalar)})))
	return Access::vector(NAUTILUS_FALLBACK(broadcast), scalar);
}

template <typename T>
val<vec<T>> val<vec<T>>::gather(val<const T*> base, val<const int32_t*> indices) {
	NAUTILUS_IF_TRACING(return Access::vectorOf(Access::emit(
	    simd::VOp::Gather, Access::vectorType(), {Access::ref(base), Access::indices(indices), Access::all()})))
	return Access::vector(NAUTILUS_FALLBACK(gather), base, indices);
}

template <typename T>
void val<vec<T>>::scatter(val<T*> base, val<const int32_t*> indices) const {
	NAUTILUS_IF_TRACING(Access::emit(simd::VOp::Scatter, nir::TypeId::Void,
	                                 {Access::ref(base), Access::indices(indices), value_.state, Access::all()});
	                    return)
	Access::call(NAUTILUS_FALLBACK(scatter), base, indices, *this);
}

template <typename T>
val<int32_t> val<vec<T>>::CompressStore(val<T*> dst, const val& mask) const {
#ifdef ENABLE_TRACING
	if (ext::detail::tracesOperations()) {
		const auto on = Access::maskOf(mask.value_.state);
		Access::emit(simd::VOp::StorePacked, nir::TypeId::Void, {Access::ref(dst), value_.state, on});
		return static_cast<val<int32_t>>(
		    Access::template scalar<int64_t>(Access::emit(simd::VOp::Count, nir::TypeId::I64, {on})));
	}
#endif
	return Access::call(NAUTILUS_FALLBACK(compressStore), dst, mask, *this);
}

template <typename T>
val<vec<T>> val<vec<T>>::Shuffle(const val& a, const val& b, const int32_t* idx) {
#ifdef ENABLE_TRACING
	if (ext::detail::tracesOperations()) {
		std::vector<uint32_t> lanes;
		for (size_t k = 0; k < Lanes(); ++k) {
			lanes.push_back(static_cast<uint32_t>(idx[k]) & static_cast<uint32_t>(2 * Lanes() - 1));
		}
		const typename Access::Ref vectors[] = {a.value_.state, b.value_.state};
		return Access::vectorOf(tracing::traceExtOp(simd::opcodeOf(simd::VOp::Shuffle),
		                                            static_cast<uint8_t>(Access::vectorType()), vectors, lanes, 0));
	}
#endif
	return Access::vector(NAUTILUS_FALLBACK(shuffle), a, b, val<const int32_t*>(idx));
}

template <typename T>
val<T> val<vec<T>>::get(uint32_t lane) const {
	NAUTILUS_IF_TRACING(
	    return Access::template scalar<T>(Access::emit(simd::VOp::Extract, Access::ELEM, {value_.state}, {lane})))
	return Access::call(NAUTILUS_FALLBACK(extract), *this, val<int32_t>(static_cast<int32_t>(lane)));
}

template <typename T>
val<vec<T>> val<vec<T>>::set(uint32_t lane, val<T> value) const {
	NAUTILUS_IF_TRACING(return Access::vectorOf(
	    Access::emit(simd::VOp::Insert, Access::vectorType(), {value_.state, Access::ref(value)}, {lane})))
	return Access::vector(NAUTILUS_FALLBACK(insert), *this, value, val<int32_t>(static_cast<int32_t>(lane)));
}

template <typename T>
val<T> val<vec<T>>::Get(val<int32_t> idx) const {
	NAUTILUS_IF_TRACING(return *(Access::spilled(value_.state) + Access::wrapped(idx)))
	return Access::call(NAUTILUS_FALLBACK(extract), *this, idx);
}

template <typename T>
val<vec<T>> val<vec<T>>::Set(val<int32_t> idx, val<T> value) const {
#ifdef ENABLE_TRACING
	if (ext::detail::tracesOperations()) {
		const auto slot = Access::spilled(value_.state);
		*(slot + Access::wrapped(idx)) = value;
		return Access::vectorOf(Access::emit(simd::VOp::Load, Access::vectorType(), {Access::ref(slot)}));
	}
#endif
	return Access::vector(NAUTILUS_FALLBACK(insert), *this, value, idx);
}

template <typename T>
val<vec<T>> val<vec<T>>::Abs() const {
#ifdef ENABLE_TRACING
	if (ext::detail::tracesOperations()) {
		if constexpr (std::is_unsigned_v<T>) {
			return *this;
		} else if constexpr (std::is_floating_point_v<T>) {
			constexpr auto magnitude = std::numeric_limits<simd::LaneBits<T>>::max() >> 1;
			return Access::vectorOf(Access::lanesOf(Access::emit(
			    simd::VOp::BAnd, Access::integers(), {Access::bits(value_.state), Access::splat(magnitude)})));
		} else {
			return Max(*this, negated());
		}
	}
#endif
	return Access::vector(NAUTILUS_FALLBACK(abs), *this);
}

template <typename T>
val<vec<T>> val<vec<T>>::negated() const {
#ifdef ENABLE_TRACING
	if (ext::detail::tracesOperations()) {
		return Access::vectorOf(
		    std::is_floating_point_v<T>
		        ? Access::emit(simd::VOp::FNeg, Access::vectorType(), {value_.state})
		        : Access::emit(simd::VOp::Sub, Access::vectorType(), {Access::splat(0), value_.state}));
	}
#endif
	return Access::vector(NAUTILUS_FALLBACK(neg), *this);
}

template <typename T>
val<T> val<vec<T>>::reduce(detail::VectorReduce how) const {
#ifdef ENABLE_TRACING
	if (ext::detail::tracesOperations()) {
		constexpr auto MIN = std::is_unsigned_v<T> ? simd::Reduction::UMin : simd::Reduction::SMin;
		constexpr auto MAX = std::is_unsigned_v<T> ? simd::Reduction::UMax : simd::Reduction::SMax;
		const auto flags = how == detail::VectorReduce::Add   ? simd::Reduction::Add
		                   : how == detail::VectorReduce::Min ? MIN
		                                                      : MAX;
		return Access::template scalar<T>(
		    Access::emit(simd::VOp::Reduce, Access::ELEM, {value_.state}, {}, static_cast<uint8_t>(flags)));
	}
#endif
	return Access::call([how](auto fallbacks) { return fallbackOf<decltype(fallbacks)>(how); }, *this);
}

template <typename T>
val<vec<T>> val<vec<T>>::binary(Binary op, const val& a, const val& b) {
	NAUTILUS_IF_TRACING(return Access::vectorOf(Access::binary(op, a.value_.state, b.value_.state)))
	if (std::is_integral_v<T> && op == Binary::Div) {
		// it may throw, and reads and writes nothing but its operands and result
		return Access::withFallbacks([&](auto fallbacks) {
			constexpr FunctionAttributes attributes {ModRefInfo::ModRef, false, false, true};
			return val(ext::extensionInvoke<typename Value::data_type>(0, attributes, &decltype(fallbacks)::div,
			                                                           a.value_, b.value_));
		});
	}
	return Access::vector([op](auto fallbacks) { return fallbackOf<decltype(fallbacks)>(op); }, a, b);
}

template <typename T>
val<vec<T>> val<vec<T>>::compare(Compare how, const val& a, const val& b) {
#ifdef ENABLE_TRACING
	if (ext::detail::tracesOperations()) {
		// (the predicates of `cmp` are in the order of VectorCompare; the unsigned order is a flag)
		const bool ordered = how != Compare::Eq && how != Compare::Ne;
		const auto flags = static_cast<uint8_t>(static_cast<uint8_t>(how) | (ordered && Access::isUnsigned ? 8 : 0));
		const auto on = Access::emit(simd::VOp::Cmp, Access::mask(), {a.value_.state, b.value_.state}, {}, flags);
		return Access::vectorOf(Access::lanesOf(Access::emit(simd::VOp::Cast, Access::integers(), {on})));
	}
#endif
	return Access::vector([how](auto fallbacks) { return fallbackOf<decltype(fallbacks)>(how); }, a, b);
}

template <typename T>
val<vec<T>> val<vec<T>>::fma(const val& a, const val& b, const val& c) {
	NAUTILUS_IF_TRACING(return Access::vectorOf(
	    Access::emit(simd::VOp::Fma, Access::vectorType(), {a.value_.state, b.value_.state, c.value_.state})))
	return Access::vector(NAUTILUS_FALLBACK(fma), a, b, c);
}

template <typename T>
val<vec<T>> val<vec<T>>::Blend(const val& mask, const val& a, const val& b) {
	NAUTILUS_IF_TRACING(return Access::vectorOf(Access::emit(
	    simd::VOp::Select, Access::vectorType(), {Access::maskOf(mask.value_.state), a.value_.state, b.value_.state})))
	return Access::vector(NAUTILUS_FALLBACK(blend), mask, a, b);
}

#undef NAUTILUS_IF_TRACING
#undef NAUTILUS_FALLBACK

template class val<vec<float>>;
template class val<vec<double>>;
template class val<vec<int32_t>>;
template class val<vec<int64_t>>;
template class val<vec<uint32_t>>;
template class val<vec<uint64_t>>;

} // namespace nautilus
