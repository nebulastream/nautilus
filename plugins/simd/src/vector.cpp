#include "nautilus/exceptions/ArithmeticException.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include "vector_impl.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <limits>
#include <nautilus/function.hpp>
#include <nautilus/vector.hpp>
#include <string>
#include <type_traits>

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__) || defined(_M_IX86)
#include <cpuid.h>
#define NAUTILUS_X86 1
#else
#define NAUTILUS_X86 0
#endif

namespace nautilus {

// ============================================================================
// Runtime SIMD width detection.
// Detects the widest SIMD register supported by the current CPU at runtime.
// Result is cached after first call.
// ============================================================================

static size_t detect_simd_width() {
#if NAUTILUS_X86
	// Check for AVX-512F support (CPUID leaf 7, ECX=0, bit 16 of EBX)
	unsigned int eax, ebx, ecx, edx;
	if (__get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx)) {
		if (ebx & (1u << 16)) { // AVX-512F
			return 64;
		}
	}
	// Check for AVX2 (CPUID leaf 7, ECX=0, bit 5 of EBX) or AVX (leaf 1, bit 28 of ECX)
	if (__get_cpuid_count(7, 0, &eax, &ebx, &ecx, &edx)) {
		if (ebx & (1u << 5)) { // AVX2
			return 32;
		}
	}
	if (__get_cpuid(1, &eax, &ebx, &ecx, &edx)) {
		if (ecx & (1u << 28)) { // AVX
			return 32;
		}
	}
	return 16; // SSE2 (baseline for x86-64)
#elif defined(__aarch64__) || defined(_M_ARM64)
	return 16; // NEON is always 128-bit on AArch64
#else
	return 16; // conservative fallback
#endif
}

static size_t hardwareSimdWidth() {
	static const size_t width = detect_simd_width();
	return width;
}

static size_t simd_width_override = 0;

size_t RuntimeSimdWidth() {
	if (simd_width_override != 0) {
		return simd_width_override;
	}
	return hardwareSimdWidth();
}

void SetSimdWidth(size_t widthInBytes) {
	simd_width_override = widthInBytes;
}

void ResetSimdWidth() {
	simd_width_override = 0;
}

// ---- the fallbacks that are not in the header
// --------------------------------------------------------------------------

namespace simd {

template <class T, size_t N>
void Fallbacks<T, N>::div(V* out, const V* a, const V* b) {
	eachLane(out, [&](size_t i) {
		if constexpr (std::is_integral_v<T>) {
			if (b->data[i] == 0 || (b->data[i] == T(-1) && a->data[i] == std::numeric_limits<T>::min())) {
				throw ArithmeticException("integer division or remainder by zero, or the minimum divided by -1");
			}
		}
		return static_cast<T>(a->data[i] / b->data[i]);
	});
}

// ---- registration ---------------------------------------------------------------------------------------------------

namespace {

using NirType = nir::TypeId;

template <class T>
constexpr NirType laneType() {
	if constexpr (std::is_same_v<T, float>) {
		return NirType::F32;
	} else if constexpr (std::is_same_v<T, double>) {
		return NirType::F64;
	} else if constexpr (std::is_same_v<T, int32_t>) {
		return NirType::I32;
	} else {
		static_assert(std::is_same_v<T, int64_t>);
		return NirType::I64;
	}
}
template <class T>
std::string laneName() {
	return (std::is_integral_v<T> ? "i" : "f") + std::to_string(sizeof(T) * 8);
}
/// The suffix of the operations of an instance, `f32x4`.
template <class T, size_t N>
std::string suffix() {
	return laneName<T>() + "x" + std::to_string(N);
}

/// The C type of a vector of `bytes` bytes, for a native signature (13 §4.5).
template <class T, size_t N>
std::string cabiType() {
#if NAUTILUS_X86
	const auto kind = std::is_same_v<T, float> ? "" : std::is_same_v<T, double> ? "d" : "i";
	return "__m" + std::to_string(sizeof(T) * N * 8) + kind;
#elif defined(__aarch64__) || defined(_M_ARM64)
	return std::string(std::is_integral_v<T> ? "int" : "float") + std::to_string(sizeof(T) * 8) + "x" +
	       std::to_string(N) + "_t";
#else
	return "";
#endif
}

template <size_t Bytes>
uint32_t copyIntrinsic() {
	static const uint32_t id = ext::registerIntrinsicFor("simd.copy" + std::to_string(Bytes), &copyVector<Bytes>,
	                                                     ext::AttrNoOtherRead | ext::AttrNoOtherWrite |
	                                                         ext::AttrNoUnwind | ext::AttrWillReturn);
	return id;
}

/// The type `simd.vec<T,N>`. Every instance is registered on every host; one that is wider than the registers of this
/// CPU is marked unavailable and has no C type: a value of it lives in memory or, in MLIR, in several registers (04
/// §3.2).
template <class T, size_t N>
NirType vectorType() {
	static const NirType type = [] {
		ext::TypeInfo info;
		info.name = "simd.vec<" + laneName<T>() + "," + std::to_string(N) + ">";
		info.size = info.align = sizeof(vector_data<T, N>);
		info.regClass = ext::RegClass::Vector;
		info.available = info.size <= hardwareSimdWidth();
		if (info.available) {
			info.cabi = cabiType<T, N>();
		}
		info.copyIntrinsic = copyIntrinsic<sizeof(vector_data<T, N>)>();
		return static_cast<NirType>(ext::ExtensionRegistry::instance().registerType(std::move(info)));
	}();
	return type;
}

template <class T, size_t N>
struct Registration {
	/// Registers `simd.<name>_<suffix>` with the fallback `fn`; each operand takes a field of the instruction.
	template <class R, class... P>
	static ext::Operation<R, P...> add(const char* name, R (*fn)(P...), NirType result, std::vector<NirType> operands,
	                                   uint8_t traits = ext::TraitPure,
	                                   ext::EffectClass effects = ext::EffectClass::None) {
		ext::ExtOpInfo info;
		info.name = std::string("simd.") + name + "_" + suffix<T, N>();
		ext::FieldKind* fields[] = {&info.shape.a, &info.shape.b, &info.shape.c};
		for (size_t i = 0; i < operands.size(); ++i) {
			*fields[i] = ext::FieldKind::Value;
		}
		info.sig.operands = static_cast<uint8_t>(operands.size());
		info.sig.result = result;
		info.sig.operandTypes = std::move(operands);
		info.traits = traits;
		info.effects = effects;
		info.nativeFallback = reinterpret_cast<void*>(fn);
		return {ext::ExtensionRegistry::instance().registerOp(std::move(info)), fn};
	}

	static Operations<T, N> all() {
		using F = Fallbacks<T, N>;
		using enum NirType;
		using ext::EffectClass;
		constexpr uint8_t pure = ext::TraitPure, commutative = ext::TraitPure | ext::TraitCommutative;
		const auto vec = vectorType<T, N>();
		const auto lane = laneType<T>();
		const auto lanes = vectorType<LaneIndex<T>, N>();

		Operations<T, N> ops;
		ops.type = static_cast<uint8_t>(vec);
		ops.load = add("load", &F::load, vec, {Ptr}, pure, EffectClass::Read);
		ops.store = add("store", &F::store, Void, {Ptr, vec}, 0, EffectClass::Write);
		ops.add = add("add", &F::add, vec, {vec, vec}, commutative);
		ops.sub = add("sub", &F::sub, vec, {vec, vec});
		ops.mul = add("mul", &F::mul, vec, {vec, vec}, commutative);
		// not commutative: for a NaN, and for zeros of both signs, the result is the first operand or the second
		ops.min = add("min", &F::min, vec, {vec, vec}, std::is_integral_v<T> ? commutative : pure);
		ops.max = add("max", &F::max, vec, {vec, vec}, std::is_integral_v<T> ? commutative : pure);
		ops.abs = add("abs", &F::abs, vec, {vec});
		ops.neg = add("neg", &F::neg, vec, {vec});
		ops.reduceAdd = add("reduce_add", &F::reduceAdd, lane, {vec});
		ops.reduceMin = add("reduce_min", &F::reduceMin, lane, {vec});
		ops.reduceMax = add("reduce_max", &F::reduceMax, lane, {vec});
		ops.eq = add("eq", &F::eq, vec, {vec, vec}, commutative);
		ops.ne = add("ne", &F::ne, vec, {vec, vec}, commutative);
		ops.lt = add("lt", &F::lt, vec, {vec, vec});
		ops.le = add("le", &F::le, vec, {vec, vec});
		ops.gt = add("gt", &F::gt, vec, {vec, vec});
		ops.ge = add("ge", &F::ge, vec, {vec, vec});
		ops.blend = add("blend", &F::blend, vec, {vec, vec, vec});
		ops.bitAnd = add("and", &F::bitAnd, vec, {vec, vec}, commutative);
		ops.bitOr = add("or", &F::bitOr, vec, {vec, vec}, commutative);
		ops.bitXor = add("xor", &F::bitXor, vec, {vec, vec}, commutative);
		ops.broadcast = add("broadcast", &F::broadcast, vec, {lane});
		ops.extract = add("extract", &F::extract, lane, {vec, I32});
		ops.insert = add("insert", &F::insert, vec, {vec, lane, I32});
		ops.shuffle = add("shuffle", &F::shuffle, vec, {vec, vec, lanes});
		ops.gather = add("gather", &F::gather, vec, {Ptr, Ptr}, pure, EffectClass::Read);
		ops.scatter = add("scatter", &F::scatter, Void, {Ptr, Ptr, vec}, 0, EffectClass::ReadWrite);
		ops.compressStore = add("compress_store", &F::compressStore, I32, {Ptr, vec, vec}, 0, EffectClass::Write);
		if constexpr (std::is_integral_v<T>) {
			ops.shl = add("shl", &F::shl, vec, {vec, vec});
			ops.shr = add("shr", &F::shr, vec, {vec, vec});
			ops.lshr = add("lshr", &F::lshr, vec, {vec, vec});
			// D10: it throws, which an extension operation must not (13 §5.11)
			const auto word = nir::makeTypeWord(vec);
			ext::registerIntrinsicFor("simd.div_" + suffix<T, N>(), &F::div, {word, word, word});
		} else {
			ops.div = add("div", &F::div, vec, {vec, vec});
			ops.fma = add("fma", &F::fma, vec, {vec, vec, vec});
		}
		return ops;
	}
};

} // namespace

template <class T, size_t N>
const Operations<T, N>& operations() {
	static const auto ops = Registration<T, N>::all();
	return ops;
}
// for the MLIR lowerings, a translation unit of their own
template const Operations<float, 4>& operations();
template const Operations<float, 8>& operations();
template const Operations<float, 16>& operations();
template const Operations<double, 2>& operations();
template const Operations<double, 4>& operations();
template const Operations<double, 8>& operations();
template const Operations<int32_t, 4>& operations();
template const Operations<int32_t, 8>& operations();
template const Operations<int32_t, 16>& operations();
template const Operations<int64_t, 2>& operations();
template const Operations<int64_t, 4>& operations();
template const Operations<int64_t, 8>& operations();

namespace {

/// Calls `f` with the instances of a lane type.
template <class T, class F>
void forEachWidth(F&& f) {
	f.template operator()<T, 16 / sizeof(T)>();
	f.template operator()<T, 32 / sizeof(T)>();
	f.template operator()<T, 64 / sizeof(T)>();
}

struct Registrar {
	Registrar() {
		const auto registerInstance = []<class T, size_t N>() {
			operations<T, N>();
		};
		forEachWidth<float>(registerInstance);
		forEachWidth<double>(registerInstance);
		forEachWidth<int32_t>(registerInstance);
		forEachWidth<int64_t>(registerInstance);
	}
};
const Registrar registrar_;

} // namespace
} // namespace simd

// ---- the operations of `val<vec<T>>` --------------------------------------------------------------------------------

namespace detail {
namespace {

/// Calls `f` with the operations of the instance that this CPU's lane count, or the override of `SetSimdWidth`, picks:
/// once per traced operation, so the compiled code names one instance.
template <class T, class F>
auto withInstance(F&& f) {
	const size_t lanes = vec<T>::Lanes();
	if (lanes == 64 / sizeof(T)) {
		return f(simd::operations<T, 64 / sizeof(T)>());
	}
	if (lanes == 32 / sizeof(T)) {
		return f(simd::operations<T, 32 / sizeof(T)>());
	}
	return f(simd::operations<T, 16 / sizeof(T)>());
}

/// An operation with a vector result.
template <class T, class Member, class... Operands>
VecValue<T> vectorOf(Member&& member, const Operands&... operands) {
	return withInstance<T>([&](const auto& ops) {
		return ext::extensionValue<typename VecValue<T>::data_type>(ops.type, member(ops), operands...);
	});
}

} // namespace

template <class T>
VecValue<T> vec_add(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.add; }, a, b);
}
template <class T>
VecValue<T> vec_sub(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.sub; }, a, b);
}
template <class T>
VecValue<T> vec_mul(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.mul; }, a, b);
}
template <class T>
VecValue<T> vec_min(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.min; }, a, b);
}
template <class T>
VecValue<T> vec_max(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.max; }, a, b);
}
template <class T>
VecValue<T> vec_eq(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.eq; }, a, b);
}
template <class T>
VecValue<T> vec_ne(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.ne; }, a, b);
}
template <class T>
VecValue<T> vec_lt(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.lt; }, a, b);
}
template <class T>
VecValue<T> vec_le(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.le; }, a, b);
}
template <class T>
VecValue<T> vec_gt(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.gt; }, a, b);
}
template <class T>
VecValue<T> vec_ge(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.ge; }, a, b);
}
template <class T>
VecValue<T> vec_and(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.bitAnd; }, a, b);
}
template <class T>
VecValue<T> vec_or(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.bitOr; }, a, b);
}
template <class T>
VecValue<T> vec_xor(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.bitXor; }, a, b);
}
template <class T>
VecValue<T> vec_shl(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.shl; }, a, b);
}
template <class T>
VecValue<T> vec_shr(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.shr; }, a, b);
}
template <class T>
VecValue<T> vec_lshr(const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.lshr; }, a, b);
}
template <class T>
VecValue<T> vec_abs(const VecValue<T>& a) {
	return vectorOf<T>([](const auto& ops) { return ops.abs; }, a);
}
template <class T>
VecValue<T> vec_neg(const VecValue<T>& a) {
	return vectorOf<T>([](const auto& ops) { return ops.neg; }, a);
}
template <class T>
VecValue<T> vec_fma(const VecValue<T>& a, const VecValue<T>& b, const VecValue<T>& c) {
	return vectorOf<T>([](const auto& ops) { return ops.fma; }, a, b, c);
}
template <class T>
VecValue<T> vec_blend(const VecValue<T>& mask, const VecValue<T>& a, const VecValue<T>& b) {
	return vectorOf<T>([](const auto& ops) { return ops.blend; }, mask, a, b);
}
template <class T>
VecValue<T> vec_load(const val<const T*>& ptr) {
	return vectorOf<T>([](const auto& ops) { return ops.load; }, ptr);
}
template <class T>
VecValue<T> vec_broadcast(const val<T>& scalar) {
	return vectorOf<T>([](const auto& ops) { return ops.broadcast; }, scalar);
}
template <class T>
VecValue<T> vec_gather(const val<const T*>& base, const val<const int32_t*>& indices) {
	return vectorOf<T>([](const auto& ops) { return ops.gather; }, base, indices);
}
template <class T>
VecValue<T> vec_insert(const VecValue<T>& v, const val<T>& value, const val<int32_t>& lane) {
	return vectorOf<T>([](const auto& ops) { return ops.insert; }, v, value, lane);
}
template <class T>
val<T> vec_reduce_add(const VecValue<T>& a) {
	return withInstance<T>([&](const auto& ops) { return ext::extensionCall(ops.reduceAdd, a); });
}
template <class T>
val<T> vec_reduce_min(const VecValue<T>& a) {
	return withInstance<T>([&](const auto& ops) { return ext::extensionCall(ops.reduceMin, a); });
}
template <class T>
val<T> vec_reduce_max(const VecValue<T>& a) {
	return withInstance<T>([&](const auto& ops) { return ext::extensionCall(ops.reduceMax, a); });
}
template <class T>
val<T> vec_extract(const VecValue<T>& v, const val<int32_t>& lane) {
	return withInstance<T>([&](const auto& ops) { return ext::extensionCall(ops.extract, v, lane); });
}
template <class T>
void vec_store(const val<T*>& ptr, const VecValue<T>& v) {
	return withInstance<T>([&](const auto& ops) { return ext::extensionCall(ops.store, ptr, v); });
}
template <class T>
void vec_scatter(const val<T*>& base, const val<const int32_t*>& indices, const VecValue<T>& data) {
	return withInstance<T>([&](const auto& ops) { return ext::extensionCall(ops.scatter, base, indices, data); });
}
template <class T>
val<int32_t> vec_compress_store(const val<T*>& dst, const VecValue<T>& mask, const VecValue<T>& data) {
	return withInstance<T>([&](const auto& ops) { return ext::extensionCall(ops.compressStore, dst, mask, data); });
}
template <class T>
VecValue<T> vec_div(const VecValue<T>& a, const VecValue<T>& b) {
	if constexpr (std::is_integral_v<T>) {
		// it may throw (D10), and it reads and writes nothing but its operands and result
		constexpr FunctionAttributes attributes {ModRefInfo::ModRef, false, false, true};
		return withInstance<T>([&]<size_t N>(const simd::Operations<T, N>& ops) {
			return ext::extensionInvoke<typename VecValue<T>::data_type>(ops.type, attributes,
			                                                             &simd::Fallbacks<T, N>::div, a, b);
		});
	} else {
		return vectorOf<T>([](const auto& ops) { return ops.div; }, a, b);
	}
}
template <class T>
VecValue<T> vec_shuffle(const VecValue<T>& a, const VecValue<T>& b, const int32_t* lanes) {
	using Data = typename VecValue<T>::data_type;
	using Index = simd::LaneIndex<T>;
	return withInstance<T>([&]<size_t N>([[maybe_unused]] const simd::Operations<T, N>& ops) {
		vector_data<Index, N> table;
		for (size_t i = 0; i < N; ++i) {
			table.data[i] = static_cast<Index>(static_cast<uint32_t>(lanes[i]) & (2 * N - 1));
		}
#ifdef ENABLE_TRACING
		if (ext::detail::tracesOperations()) {
			const auto indices = tracing::extensionConstant(static_cast<uint8_t>(simd::vectorType<Index, N>()),
			                                                std::as_bytes(std::span(&table, 1)));
			return VecValue<T>(tracing::traceExtOp(ops.shuffle.opcode, ops.type, {a.state, b.state, indices}));
		}
		if (tracing::inTracer()) {
			return ext::extensionInvoke<Data>(ops.type, ops.shuffle.attributes, &simd::Fallbacks<T, N>::shuffleTable, a,
			                                  b, val<const int32_t*>(lanes));
		}
#endif
		Data result;
		simd::Fallbacks<T, N>::shuffle(reinterpret_cast<vector_data<T, N>*>(&result),
		                               reinterpret_cast<const vector_data<T, N>*>(&a.value),
		                               reinterpret_cast<const vector_data<T, N>*>(&b.value), &table);
		return VecValue<T>(result);
	});
}
template <class T>
VecValue<T> vec_at(const val<typename VecValue<T>::data_type*>& ptr) {
	return withInstance<T>([&](const auto& ops) { return VecValue<T>::at(ops.type, ptr); });
}

// clang-format off
#define INSTANTIATE(T) \
	template VecValue<T> vec_add<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_sub<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_mul<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_min<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_max<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_eq<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_ne<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_lt<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_le<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_gt<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_ge<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_and<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_or<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_xor<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_abs<T>(const VecValue<T>& a); \
	template VecValue<T> vec_neg<T>(const VecValue<T>& a); \
	template VecValue<T> vec_blend<T>(const VecValue<T>& mask, const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_load<T>(const val<const T*>& ptr); \
	template VecValue<T> vec_broadcast<T>(const val<T>& scalar); \
	template VecValue<T> vec_gather<T>(const val<const T*>& base, const val<const int32_t*>& indices); \
	template VecValue<T> vec_insert<T>(const VecValue<T>& v, const val<T>& value, const val<int32_t>& lane); \
	template val<T> vec_reduce_add<T>(const VecValue<T>& a); \
	template val<T> vec_reduce_min<T>(const VecValue<T>& a); \
	template val<T> vec_reduce_max<T>(const VecValue<T>& a); \
	template val<T> vec_extract<T>(const VecValue<T>& v, const val<int32_t>& lane); \
	template void vec_store<T>(const val<T*>& ptr, const VecValue<T>& v); \
	template void vec_scatter<T>(const val<T*>& base, const val<const int32_t*>& indices, const VecValue<T>& data); \
	template val<int32_t> vec_compress_store<T>(const val<T*>& dst, const VecValue<T>& mask, const VecValue<T>& data); \
	template VecValue<T> vec_div<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_shuffle<T>(const VecValue<T>& a, const VecValue<T>& b, const int32_t* lanes); \
	template VecValue<T> vec_at<T>(const val<typename VecValue<T>::data_type*>& ptr);
#define INSTANTIATE_FLOAT(T) \
	template VecValue<T> vec_fma<T>(const VecValue<T>& a, const VecValue<T>& b, const VecValue<T>& c);
#define INSTANTIATE_INT(T) \
	template VecValue<T> vec_shl<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_shr<T>(const VecValue<T>& a, const VecValue<T>& b); \
	template VecValue<T> vec_lshr<T>(const VecValue<T>& a, const VecValue<T>& b);
// clang-format on
INSTANTIATE(float)
INSTANTIATE(double)
INSTANTIATE(int32_t)
INSTANTIATE(int64_t)
INSTANTIATE_FLOAT(float)
INSTANTIATE_FLOAT(double)
INSTANTIATE_INT(int32_t)
INSTANTIATE_INT(int64_t)
#undef INSTANTIATE
#undef INSTANTIATE_FLOAT
#undef INSTANTIATE_INT

} // namespace detail
} // namespace nautilus
