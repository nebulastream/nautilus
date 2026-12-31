#include "Ast.hpp"
#include "Types.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <limits>
#include <string>
#include <vector>

// Seed corpus generator for the differential AST fuzzer (issue #359).
//
// The fuzzer's generator (Ast.hpp's generateNode/generatePtrNode, driven by
// ByteReader.hpp) decodes every AST/argument/buffer value straight out of
// raw fuzzer-buffer bytes, so libFuzzer's mutator starts from nothing:
// semantically interesting constants (INT_MIN, NaN, +-0.0, ...) are only
// ever reached by chance. This tool builds a small corpus of hand-picked
// byte streams that decode -- via the *exact same* ByteReader consumption
// order the harness uses -- to programs that exercise boundary constants and
// the specific bug shapes documented in fuzz/README.md's "Known findings"
// (signed-zero negation, narrow-integer wraparound, cast range clamping).
//
// This is an encode-only mirror of the decode-only ByteReader/generateNode
// pair: it never calls generate<T>() itself (that would consume bytes it
// hasn't produced yet), it instead builds the byte stream a *given* small
// AST would decode from, by replaying generateNode's own control-flow
// decisions (which byte ranges pick "leaf vs internal", which table index
// picks a Kind, ...) in reverse. Kind indices are looked up by scanning the
// real INT_KINDS/FLOAT_KINDS/BOOL_KINDS/ALL_TYPES/ROOT_TYPES tables from
// Ast.hpp/Types.hpp directly (never hand-copied), so a reordering or
// resizing of those tables in the generator is automatically picked up here
// too -- see the "Regenerating" section in README.md.
//
// Usage: nautilus-fuzz-seedgen <output-dir>
// Writes one file per seed, named seed-<NNN>-<description>.bin.

namespace nautilus::fuzz::seedgen {

/// Encode-only counterpart of ByteReader: appends bytes chosen so that
/// feeding the resulting buffer through ByteReader (as generateNode does)
/// reproduces the intended decision at each step.
class Writer {
public:
	std::vector<uint8_t> buf;

	void byte(uint8_t b) {
		buf.push_back(b);
	}

	/// Raw little-endian encoding of a trivially-copyable value, matching
	/// ByteReader::consume<T>().
	template <typename T>
	void raw(T v) {
		uint8_t bytes[sizeof(T)];
		std::memcpy(bytes, &v, sizeof(T));
		for (uint8_t b : bytes) {
			buf.push_back(b);
		}
	}

	/// Every table index this generator needs (Kind-table / TypeId-table
	/// selection) is decoded by the generator as a single `reader.byte() % n`
	/// -- NOT the (separate, currently unused by generateNode/checkOne)
	/// multi-byte ByteReader::pick() helper. Picking the raw byte == idx
	/// (idx < n <= 256, true for every table indexed here) makes
	/// `byte % n == idx`.
	void selectIndex(uint32_t idx) {
		byte(static_cast<uint8_t>(idx));
	}

	/// generateNode's leading `sel` byte, forced down the Const-leaf path:
	/// `(sel & 0x3) == 0` selects "leaf", `sel & 0x4` clear selects Const
	/// (not Param), and (for the loop leaves) `sel & 0x6 != 0x6` avoids the
	/// LoopIndex/LoopAcc branch -- moot here since every seed AST is built at
	/// loopDepth == 0, but keeping the byte fully explicit either way.
	void constLeafSelector() {
		byte(0x00);
	}

	/// generateNode's leading `sel` byte, forced down the "internal node"
	/// path: any value with `sel & 0x3 != 0` clears the leaf bias, and
	/// `sel & 0x18 != 0x18` avoids the (breakDepth > 0 only, so moot at
	/// breakDepth == 0) LoopBreak/LoopContinue branch.
	void internalSelector() {
		byte(0x01);
	}

	/// Index of `k` within a Kind table (INT_KINDS/FLOAT_KINDS/BOOL_KINDS),
	/// looked up by value so a reordering of the table in Ast.hpp can never
	/// silently desync this generator from it.
	template <typename Table>
	static uint32_t indexOf(Kind k, const Table& table) {
		for (uint32_t i = 0; i < table.size(); ++i) {
			if (table[i] == k) {
				return i;
			}
		}
		std::fprintf(stderr, "SeedGen: Kind not found in table (Ast.hpp table changed?)\n");
		std::abort();
	}

	template <typename Table>
	static uint32_t indexOf(TypeId t, const Table& table) {
		for (uint32_t i = 0; i < table.size(); ++i) {
			if (table[i] == t) {
				return i;
			}
		}
		std::fprintf(stderr, "SeedGen: TypeId not found in table (Types.hpp table changed?)\n");
		std::abort();
	}
};

// The Kind tables live in Ast.hpp's `detail` namespace as C-array
// `inline constexpr Kind[]`. Wrap them as std::array views once here so
// Writer::indexOf's generic lookup works uniformly (and so a future resize
// of a C array is still picked up automatically via sizeof).
template <typename T, size_t N>
constexpr std::array<T, N> toArray(const T (&src)[N]) {
	std::array<T, N> out {};
	for (size_t i = 0; i < N; ++i) {
		out[i] = src[i];
	}
	return out;
}

inline const auto kIntKinds = toArray(detail::INT_KINDS);
inline const auto kFloatKinds = toArray(detail::FLOAT_KINDS);
inline const auto kBoolKinds = toArray(detail::BOOL_KINDS);
inline const auto kExtIntKinds = toArray(detail::EXT_INT_KINDS);
inline const auto kExtFloatKinds = toArray(detail::EXT_FLOAT_KINDS);
inline const auto kExtBoolKinds = toArray(detail::EXT_BOOL_KINDS);
inline const auto kExtPtrKinds = toArray(detail::EXT_PTR_KINDS);
inline const auto kExtEnumKinds = toArray(detail::EXT_ENUM_KINDS);
inline const auto kIntAssignOps = toArray(detail::INT_ASSIGN_OPS);
inline const auto kFloatAssignOps = toArray(detail::FLOAT_ASSIGN_OPS);
inline const auto kBoolAssignOps = toArray(detail::BOOL_ASSIGN_OPS);
inline const auto kIntTypes = toArray(INT_TYPE_IDS);
inline const auto kAllTypes = toArray(ALL_TYPES);
inline const auto kRootTypes = toArray(ROOT_TYPES);

/// Which Kind table generateNode<T> consults, mirroring its own
/// if-constexpr dispatch (Ast.hpp).
template <typename T>
const auto& kindTableFor() {
	if constexpr (std::is_same_v<T, bool>) {
		return kBoolKinds;
	} else if constexpr (std::is_floating_point_v<T>) {
		return kFloatKinds;
	} else {
		return kIntKinds;
	}
}

/// Append a LoopIndex or LoopAcc leaf; legal only inside a loop body (generateNode's bias-chosen leaf branch).
void writeLoopLeaf(Writer& w, Kind kind) {
	w.byte(kind == Kind::LoopAcc ? 0x38 : 0x18);
}

/// Append the pointer-domain node `mem + LoopIndex` (generatePtrNode: PtrAdd over a PtrBase leaf).
void writeElementPtr(Writer& w) {
	w.byte(0x03);
	w.byte(0x00);
	writeLoopLeaf(w, Kind::LoopIndex);
}

/// Append a Kind::Const leaf holding `v` (generateNode's leaf branch).
template <typename T>
void writeConst(Writer& w, T v) {
	w.constLeafSelector();
	w.raw<T>(v);
}

/// Append an internal node of `kind` with `arity` already-encoded children,
/// where `childWriter(i)` appends child `i`'s own bytes. Mirrors
/// generateNode's non-leaf branch for every Kind this file uses (Neg, Add,
/// Sub, Mul, Div, Eq, Cast): none of them hit the Load/Store/Call/Loop/
/// isPtrCompare special-cased kid layouts, so the shared "childCount kids in
/// order" path applies uniformly.
template <typename T, typename ChildFn>
void writeNode(Writer& w, Kind kind, int arity, ChildFn&& childWriter) {
	w.internalSelector();
	w.selectIndex(Writer::indexOf(kind, kindTableFor<T>()));
	for (int i = 0; i < arity; ++i) {
		childWriter(i);
	}
}

template <typename T>
void writeNeg(Writer& w, T v) {
	writeNode<T>(w, Kind::Neg, 1, [&](int) { writeConst<T>(w, v); });
}

template <typename T>
void writeBinary(Writer& w, Kind kind, T a, T b) {
	writeNode<T>(w, kind, 2, [&](int i) { writeConst<T>(w, i == 0 ? a : b); });
}

/// Cast(Const(v)) with an explicit target TypeId -- generateNode's Cast case
/// consumes the target-type byte right after the kind-selection byte, before
/// any children.
template <typename T>
void writeCast(Writer& w, T v, TypeId target) {
	w.internalSelector();
	w.selectIndex(Writer::indexOf(Kind::Cast, kindTableFor<T>()));
	w.selectIndex(Writer::indexOf(target, kAllTypes));
	writeConst<T>(w, v);
}

/// Full input: root-type byte, shape byte (arity3, the historically default
/// shape -- shape index 2 lands on "arity3" in both the bool 5-shape menu and
/// the 7-shape menu every other domain uses, see checkOneTyped in
/// Harness.hpp), then the AST bytes `body` produces. Args/initial-buffer
/// bytes are deliberately omitted: every seed AST here is Const-only (no
/// Kind::Param, no Load/Store), so ByteReader's past-end zero-padding makes
/// omitting them exactly equivalent to writing explicit zeros, and omitting
/// them keeps every seed file minimal.
template <typename T, typename BodyFn>
std::vector<uint8_t> buildInput(TypeId rootType, BodyFn&& body) {
	Writer w;
	w.selectIndex(Writer::indexOf(rootType, kRootTypes));
	constexpr uint8_t arity3ShapeByte = 2;
	w.byte(arity3ShapeByte);
	body(w);
	return w.buf;
}

struct Seed {
	std::string name;
	std::vector<uint8_t> bytes;
};

template <typename T>
TypeId typeIdOf();
template <>
TypeId typeIdOf<int8_t>() {
	return TypeId::I8;
}
template <>
TypeId typeIdOf<int16_t>() {
	return TypeId::I16;
}
template <>
TypeId typeIdOf<int32_t>() {
	return TypeId::I32;
}
template <>
TypeId typeIdOf<int64_t>() {
	return TypeId::I64;
}
template <>
TypeId typeIdOf<uint8_t>() {
	return TypeId::U8;
}
template <>
TypeId typeIdOf<uint16_t>() {
	return TypeId::U16;
}
template <>
TypeId typeIdOf<uint32_t>() {
	return TypeId::U32;
}
template <>
TypeId typeIdOf<uint64_t>() {
	return TypeId::U64;
}
template <>
TypeId typeIdOf<float>() {
	return TypeId::F32;
}
template <>
TypeId typeIdOf<double>() {
	return TypeId::F64;
}

/// Per-integer-width boundary constants: 0, 1, -1 (signed only), min, max,
/// and the smallest/largest power of two that fits.
template <typename T>
std::vector<T> intBoundaryValues() {
	std::vector<T> vals {T(0), T(1)};
	if constexpr (std::is_signed_v<T>) {
		vals.push_back(T(-1));
	}
	vals.push_back(std::numeric_limits<T>::min());
	vals.push_back(std::numeric_limits<T>::max());
	// Highest power of two representable in T (sign bit boundary for signed
	// types, top bit for unsigned).
	using U = std::make_unsigned_t<T>;
	constexpr int bits = sizeof(T) * 8;
	const U hiBit = U(1) << (bits - (std::is_signed_v<T> ? 2 : 1));
	vals.push_back(static_cast<T>(hiBit));
	return vals;
}

template <typename T>
std::vector<T> floatBoundaryValues() {
	return {
	    T(0.0),
	    -T(0.0),
	    T(1.0),
	    -T(1.0),
	    std::numeric_limits<T>::quiet_NaN(),
	    std::numeric_limits<T>::infinity(),
	    -std::numeric_limits<T>::infinity(),
	    std::numeric_limits<T>::denorm_min(), // smallest subnormal
	    std::numeric_limits<T>::epsilon(),
	    std::numeric_limits<T>::min(), // smallest positive normal
	    std::numeric_limits<T>::max(),
	    -std::numeric_limits<T>::max(),
	};
}

template <typename T>
void addLeafSeeds(std::vector<Seed>& seeds) {
	const TypeId ty = typeIdOf<T>();
	std::vector<T> values;
	if constexpr (std::is_floating_point_v<T>) {
		values = floatBoundaryValues<T>();
	} else {
		values = intBoundaryValues<T>();
	}
	for (T v : values) {
		auto bytes = buildInput<T>(ty, [&](Writer& w) { writeConst<T>(w, v); });
		seeds.push_back({std::string("const-") + typeSuffix<T>() + "-" + formatValue<T>(v), std::move(bytes)});
	}
}

/// Bool domain has no width/sign boundary values, just its two states -- a
/// small seed pair so the mutator has a starting point for the bool domain
/// too, mirroring addLeafSeeds<T> above for the other ten types.
void addBoolLeafSeeds(std::vector<Seed>& seeds) {
	for (bool v : {false, true}) {
		auto bytes = buildInput<bool>(TypeId::Bool, [&](Writer& w) { writeConst<bool>(w, v); });
		seeds.push_back({std::string("const-bool-") + (v ? "true" : "false"), std::move(bytes)});
	}
}

/// Signed-only: Neg(MIN) -- wrappingNeg(MIN) == MIN (two's-complement
/// negation overflow), the integer-domain twin of the float signed-zero
/// negation bug documented in README.md "Known findings".
template <typename T>
void addNegMinSeed(std::vector<Seed>& seeds) {
	if constexpr (std::is_signed_v<T> && !std::is_floating_point_v<T>) {
		const TypeId ty = typeIdOf<T>();
		auto bytes = buildInput<T>(ty, [&](Writer& w) { writeNeg<T>(w, std::numeric_limits<T>::min()); });
		seeds.push_back({std::string("neg-min-") + typeSuffix<T>(), std::move(bytes)});
	}
}

/// Signed-only: Div(MIN, -1). EvalNative.hpp's safeDivisor forces divisors
/// away from both 0 and -1 (the one divisor for which MIN/divisor traps), so
/// this decodes to (native and traced) MIN / 1 == MIN -- exercising that
/// exact steer-away-from-(-1) branch instead of undefined behavior.
template <typename T>
void addDivMinByMinusOneSeed(std::vector<Seed>& seeds) {
	if constexpr (std::is_signed_v<T> && !std::is_floating_point_v<T>) {
		const TypeId ty = typeIdOf<T>();
		auto bytes =
		    buildInput<T>(ty, [&](Writer& w) { writeBinary<T>(w, Kind::Div, std::numeric_limits<T>::min(), T(-1)); });
		seeds.push_back({std::string("div-min-by-neg1-") + typeSuffix<T>(), std::move(bytes)});
	}
}

/// Integer domain: Add(MAX, 1) -- one-past-max wraparound (defined modulo
/// 2^n, see README.md "Soundness model"), the narrow-int
/// wrap-then-compare shape from the issue: wrapping straight into the type's
/// own MIN for signed types, or 0 for unsigned.
template <typename T>
void addAddOverflowSeed(std::vector<Seed>& seeds) {
	if constexpr (!std::is_floating_point_v<T>) {
		const TypeId ty = typeIdOf<T>();
		auto bytes =
		    buildInput<T>(ty, [&](Writer& w) { writeBinary<T>(w, Kind::Add, std::numeric_limits<T>::max(), T(1)); });
		seeds.push_back({std::string("add-overflow-") + typeSuffix<T>(), std::move(bytes)});
	}
}

/// Integer domain: Eq(Add(MAX, 1), 0) -- wrap-then-compare, forcing the
/// wrapped result through a comparison instead of just a return value.
template <typename T>
void addWrapThenCompareSeed(std::vector<Seed>& seeds) {
	if constexpr (!std::is_floating_point_v<T>) {
		const TypeId ty = typeIdOf<T>();
		auto bytes = buildInput<T>(ty, [&](Writer& w) {
			writeNode<T>(w, Kind::Eq, 2, [&](int i) {
				if (i == 0) {
					writeBinary<T>(w, Kind::Add, std::numeric_limits<T>::max(), T(1));
				} else {
					writeConst<T>(w, T(0));
				}
			});
		});
		seeds.push_back({std::string("wrap-then-compare-") + typeSuffix<T>(), std::move(bytes)});
	}
}

/// Float domain: Div(0.0, 0.0) == NaN, Div(1.0, 0.0) == +inf,
/// Div(-1.0, 0.0) == -inf -- IEEE-754-defined division-by-zero results,
/// distinct enough (payload/sign) that byte-for-byte parity across every
/// backend is worth its own seed each.
template <typename T>
void addFloatDivSeeds(std::vector<Seed>& seeds) {
	if constexpr (std::is_floating_point_v<T>) {
		const TypeId ty = typeIdOf<T>();
		auto zeroByZero = buildInput<T>(ty, [&](Writer& w) { writeBinary<T>(w, Kind::Div, T(0.0), T(0.0)); });
		seeds.push_back({std::string("div-0-by-0-") + typeSuffix<T>(), std::move(zeroByZero)});

		auto oneByZero = buildInput<T>(ty, [&](Writer& w) { writeBinary<T>(w, Kind::Div, T(1.0), T(0.0)); });
		seeds.push_back({std::string("div-1-by-0-") + typeSuffix<T>(), std::move(oneByZero)});

		auto negOneByZero = buildInput<T>(ty, [&](Writer& w) { writeBinary<T>(w, Kind::Div, T(-1.0), T(0.0)); });
		seeds.push_back({std::string("div-neg1-by-0-") + typeSuffix<T>(), std::move(negOneByZero)});
	}
}

/// Float domain: Neg(0.0) -- the exact signed-zero-negation shape documented
/// in README.md "Known findings" (`val<T>::operator-()`'s cancellation bug):
/// a correct IEEE-754 negation must flip +0.0 to -0.0, which a
/// subtraction-based implementation gets wrong.
template <typename T>
void addNegZeroSeed(std::vector<Seed>& seeds) {
	if constexpr (std::is_floating_point_v<T>) {
		const TypeId ty = typeIdOf<T>();
		auto bytes = buildInput<T>(ty, [&](Writer& w) { writeNeg<T>(w, T(0.0)); });
		seeds.push_back({std::string("neg-zero-") + typeSuffix<T>(), std::move(bytes)});
	}
}

/// f32 only: Ne(Mul(a, b), 0) where a * b underflows to 0 in f32 but not in
/// f64, and Mul(Mul(a, b), c) where a * b overflows to -inf in f32 but not in
/// f64 -- the constant-folding f32 rounding bug (issue #542, README.md
/// "Known findings"). Every operand is a constant, so the whole tree folds.
void addF32FoldRoundingSeeds(std::vector<Seed>& seeds) {
	const TypeId ty = typeIdOf<float>();
	auto underflow = buildInput<float>(ty, [&](Writer& w) {
		writeNode<float>(w, Kind::Ne, 2, [&](int i) {
			if (i == 0) {
				writeBinary<float>(w, Kind::Mul, 9.1834094859526887e-41f, 2.9427267750821158e-44f);
			} else {
				writeConst<float>(w, 0.0f);
			}
		});
	});
	seeds.push_back({"mul-underflow-then-compare-f32", std::move(underflow)});

	auto overflow = buildInput<float>(ty, [&](Writer& w) {
		writeNode<float>(w, Kind::Mul, 2, [&](int i) {
			if (i == 0) {
				writeBinary<float>(w, Kind::Mul, -2.5353030138451882e+30f, 7.5557863725914323e+22f);
			} else {
				writeConst<float>(w, 9.0033426332869497e-41f);
			}
		});
	});
	seeds.push_back({"mul-overflow-then-scale-f32", std::move(overflow)});
}

/// Cast at range limits: (To)(From)MAX and (To)(From)MIN for a narrowing
/// integer cast, and float->int casts of the boundary/NaN/inf values that
/// hiLimitExclusive/loLimitInclusive (Types.hpp) specifically clamp.
template <typename From, typename To>
void addCastBoundarySeeds(std::vector<Seed>& seeds) {
	const TypeId fromTy = typeIdOf<From>();
	const TypeId toTy = typeIdOf<To>();
	const std::string suffix = std::string(typeSuffix<From>()) + "-to-" + typeSuffix<To>();

	auto castMax =
	    buildInput<From>(fromTy, [&](Writer& w) { writeCast<From>(w, std::numeric_limits<From>::max(), toTy); });
	seeds.push_back({"cast-max-" + suffix, std::move(castMax)});

	auto castMin =
	    buildInput<From>(fromTy, [&](Writer& w) { writeCast<From>(w, std::numeric_limits<From>::lowest(), toTy); });
	seeds.push_back({"cast-min-" + suffix, std::move(castMin)});

	if constexpr (std::is_floating_point_v<From> && !std::is_floating_point_v<To>) {
		auto castNan = buildInput<From>(
		    fromTy, [&](Writer& w) { writeCast<From>(w, std::numeric_limits<From>::quiet_NaN(), toTy); });
		seeds.push_back({"cast-nan-" + suffix, std::move(castNan)});

		auto castInf = buildInput<From>(
		    fromTy, [&](Writer& w) { writeCast<From>(w, std::numeric_limits<From>::infinity(), toTy); });
		seeds.push_back({"cast-inf-" + suffix, std::move(castInf)});
	}
}

/// Counted loops over the shared buffer: a sum, a sum weighted by the index, and a weighted prefix sum written back in
/// place. Random programs rarely address memory by a loop counter, and the loop optimizations (counter widening,
/// `ir.enableLICM`, `ir.enableStrengthReduction`) are about little else. The first one counts in 32 bits, the other two
/// in 64 (TracedEvalContext::wideCounter in EvalNautilus.hpp, which goes by the index of the Loop node).
template <typename T>
void addArrayLoopSeeds(std::vector<Seed>& seeds) {
	const auto element = [](Writer& w) {
		w.internalSelector();
		w.selectIndex(Writer::indexOf(Kind::Load, kindTableFor<T>()));
		writeElementPtr(w);
	};
	const auto weighted = [&](Writer& w) {
		writeNode<T>(w, Kind::Mul, 2, [&](int i) { i == 0 ? element(w) : writeLoopLeaf(w, Kind::LoopIndex); });
	};
	const auto addToAcc = [&](Writer& w, const auto& term) {
		writeNode<T>(w, Kind::Add, 2, [&](int i) { i == 0 ? writeLoopLeaf(w, Kind::LoopAcc) : term(w); });
	};
	const auto add = [&](const std::string& name, const auto& body) {
		auto bytes = buildInput<T>(typeIdOf<T>(), [&](Writer& w) {
			writeNode<T>(w, Kind::Loop, 3, [&](int i) {
				if (i == 2) {
					body(w);
				} else {
					writeConst<T>(w, i == 0 ? T(LOOP_MAX_TRIPS) : T(0));
				}
			});
			// the arguments, which the program does not use, and the buffer
			for (int i = 0; i < 3; ++i) {
				w.raw<T>(T(0));
			}
			for (int i = 0; i < BUFFER_ELEMS; ++i) {
				w.raw<T>(static_cast<T>(3 * i + 1));
			}
		});
		seeds.push_back({name + "-" + typeSuffix<T>(), std::move(bytes)});
	};
	add("array-sum", [&](Writer& w) { addToAcc(w, element); });
	add("array-weighted-sum", [&](Writer& w) { addToAcc(w, weighted); });
	add("array-prefix-sum", [&](Writer& w) {
		w.internalSelector();
		w.selectIndex(Writer::indexOf(Kind::Store, kindTableFor<T>()));
		writeElementPtr(w);
		addToAcc(w, weighted);
	});
}

/// The encoder of the extended grammar (Kind::Seq.. in Ast.hpp) for programs over T. A node is written as its selector,
/// its kind, the bytes extendedImm reads, and then its kids, which are written by the calls that follow.
template <typename T>
struct Extended {
	Writer w;

	/// A node of the kinds only the extended grammar has, or listed in its tables.
	Extended& node(Kind kind, std::initializer_list<int> imm = {}) {
		w.byte(0x21);
		if constexpr (std::is_enum_v<T>) {
			w.selectIndex(Writer::indexOf(kind, kExtEnumKinds));
		} else if constexpr (std::is_same_v<T, bool>) {
			w.selectIndex(Writer::indexOf(kind, kExtBoolKinds));
		} else if constexpr (std::is_floating_point_v<T>) {
			w.selectIndex(Writer::indexOf(kind, kExtFloatKinds));
		} else {
			w.selectIndex(Writer::indexOf(kind, kExtIntKinds));
		}
		return bytes(imm);
	}
	/// A node of the original grammar.
	Extended& plain(Kind kind) {
		w.internalSelector();
		w.selectIndex(Writer::indexOf(kind, kindTableFor<T>()));
		return *this;
	}
	/// A pointer-domain node.
	Extended& ptr(Kind kind, std::initializer_list<int> imm = {}) {
		w.byte(static_cast<uint8_t>(0x05 | (Writer::indexOf(kind, kExtPtrKinds) << 3)));
		return bytes(imm);
	}
	Extended& ptrVar(int q) {
		w.byte(static_cast<uint8_t>(0x04 | (q << 3)));
		return *this;
	}
	Extended& mem() {
		w.byte(0x00);
		return *this;
	}
	Extended& var(int v) {
		w.byte(0x40);
		w.byte(static_cast<uint8_t>(v));
		return *this;
	}
	Extended& constant(T v) {
		writeConst<T>(w, v);
		return *this;
	}
	Extended& leaf(Kind loopLeaf) {
		writeLoopLeaf(w, loopLeaf);
		return *this;
	}
	Extended& bytes(std::initializer_list<int> imm) {
		for (int b : imm) {
			w.byte(static_cast<uint8_t>(b));
		}
		return *this;
	}
	static int op(Kind kind) {
		if constexpr (std::is_same_v<T, bool>) {
			return static_cast<int>(Writer::indexOf(kind, kBoolAssignOps));
		} else if constexpr (std::is_floating_point_v<T>) {
			return static_cast<int>(Writer::indexOf(kind, kFloatAssignOps));
		} else {
			return static_cast<int>(Writer::indexOf(kind, kIntAssignOps));
		}
	}
};

/// One input per production of the extended grammar that has an own implementation in the library: what a moved,
/// swapped or cast val shares with its source, ++ and --, compound assignments and binary operators with elements,
/// truth values of numbers, and the comparisons of enums. @p shape is the signature shape, or for an enum which one.
template <typename T, typename Body>
void addExtendedSeed(std::vector<Seed>& seeds, const std::string& name, TypeId root, int shape, int params,
                     Body&& body) {
	Extended<T> e;
	e.w.byte(static_cast<uint8_t>(EXTENDED_GRAMMAR + Writer::indexOf(root, kRootTypes)));
	e.w.byte(static_cast<uint8_t>(shape));
	body(e);
	// arguments and elements that all differ (as far as they can), with the sign bit set in some
	for (int i = 0; i < params + BUFFER_ELEMS; ++i) {
		if constexpr (std::is_same_v<T, bool>) {
			e.w.byte(static_cast<uint8_t>(0b11101001110 >> i & 1));
		} else {
			e.w.template raw<T>(static_cast<T>(i % 3 == 0 ? 7 * i + 1 : -7 * i - 1));
		}
	}
	seeds.push_back({"ext-" + name + "-" + typeSuffix<T>(), std::move(e.w.buf)});
}

template <typename T>
void addExtendedSeeds(std::vector<Seed>& seeds, TypeId root) {
	using X = Extended<T>;
	const auto add = [&](const std::string& name, const auto& body) {
		constexpr int arity3ShapeByte = 2;
		addExtendedSeed<T>(seeds, name, root, arity3ShapeByte, 3, body);
	};
	constexpr bool isBool = std::is_same_v<T, bool>;
	constexpr bool isInteger = std::is_integral_v<T> && !isBool;
	const Kind op = isBool ? Kind::Xor : Kind::Add;
	add("swap", [](X& e) { e.node(Kind::VarSwap, {0}); });
	add("move", [](X& e) { e.node(Kind::VarMove, {0}).var(1); });
	add("assign-element", [&](X& e) { e.node(Kind::VarAssignMem, {0, X::op(op)}).ptrVar(1); });
	add("element-assign-element", [&](X& e) { e.node(Kind::MemAssignMem, {X::op(op)}).ptrVar(1).mem(); });
	add("element-left", [&](X& e) { e.node(Kind::MemBinary, {0, X::op(op)}).ptrVar(1).var(2); });
	add("ptr-swap-move", [](X& e) {
		e.plain(Kind::Store).ptr(Kind::PtrVarSwap).plain(Kind::Load).ptr(Kind::PtrVarMove, {1}).ptrVar(0);
	});
	add("branch-assign", [](X& e) { e.node(Kind::TruthIf).var(0).node(Kind::VarSet, {1}).var(2).var(1); });
	if constexpr (!isBool) {
		add("var-steps", [](X& e) {
			e.plain(Kind::Add).node(Kind::VarStep, {0, 1}).plain(Kind::Add).node(Kind::VarStep, {1, 2});
			e.plain(Kind::Add).node(Kind::VarStep, {2, 0}).node(Kind::VarStep, {0, 3});
		});
		add("element-steps",
		    [](X& e) { e.plain(Kind::Add).node(Kind::MemStep, {1}).mem().node(Kind::MemStep, {2}).ptrVar(1); });
		add("ptr-cast-advance", [](X& e) {
			e.plain(Kind::Sub).plain(Kind::Load).ptr(Kind::PtrVarCast, {0}).constant(T(3));
			e.plain(Kind::Load).ptr(Kind::PtrVarCast, {2}).constant(T(2));
		});
		add("ptr-difference", [](X& e) {
			e.node(Kind::PtrDiff).ptr(Kind::PtrVarMoveBy, {3}).constant(T(2)).ptr(Kind::PtrVarMoveBy, {0});
			e.constant(T(1));
		});
		add("ptr-walk", [&](X& e) { // v0 += *q0++ for every element
			e.plain(Kind::Loop).constant(T(LOOP_MAX_TRIPS)).constant(T(0));
			e.node(Kind::VarAssignMem, {0, X::op(op)}).ptr(Kind::PtrVarStep, {2});
		});
		add("truth",
		    [](X& e) { e.node(Kind::TruthOr).node(Kind::TruthNot).var(0).node(Kind::TruthAnd).var(1).constant(T(0)); });
		for (const TypeId other : {TypeId::I64, TypeId::F32}) {
			add(std::string("select-") + typeName(other), [&](X& e) {
				const int type = static_cast<int>(Writer::indexOf(other, kAllTypes));
				e.node(Kind::SelectMixed, {type << 1}).constant(T(0)).var(0).var(1);
			});
		}
	}
	if constexpr (isInteger) {
		for (const Kind assign : {Kind::Mod, Kind::Shl, Kind::Shr}) {
			add(std::string("indexed-") + (assign == Kind::Mod   ? "mod"
			                               : assign == Kind::Shl ? "shl"
			                                                     : "shr"),
			    [&](X& e) { e.node(Kind::IndexedAssign, {X::op(assign)}).ptrVar(0).constant(T(5)).var(1); });
		}
		add("indexed-load", [](X& e) { e.node(Kind::IndexedLoad).ptrVar(1).constant(T(4)); });
	}
	// memory as bytes, calls and objects on the stack
	const int noexceptCall = 0, throwingCall = 1;
	add("memcpy", [](X& e) { e.node(Kind::MemMove, {1}).ptrVar(1).mem().constant(T(1)); });
	add("memmove", [](X& e) { e.node(Kind::MemMove, {0}).ptrVar(1).mem().constant(T(1)); });
	add("memset", [](X& e) { e.node(Kind::MemFill, {1}).ptrVar(1).constant(T(1)); });
	add("call-indirect", [&](X& e) { e.node(Kind::CallIndirect, {noexceptCall}).var(0).var(1).var(2); });
	add("call-indirect-throwing", [&](X& e) { e.node(Kind::CallIndirect, {throwingCall}).var(0).var(1).var(2); });
	add("scoped", [](X& e) { e.node(Kind::Scoped).mem().var(0).plain(Kind::Load).mem(); });
	for (int form = 0; form < static_cast<int>(NUM_LOCAL_STRUCT_OPS); ++form) {
		add("struct-" + std::to_string(form), [&](X& e) { e.node(Kind::LocalStruct, {form}).var(0).var(1); });
	}
	if constexpr (!isBool) {
		// the guard has to store on the way out of the kernel, and nothing after the call may run
		add("scoped-throw", [](X& e) {
			e.node(Kind::Seq)
			    .node(Kind::Scoped)
			    .mem()
			    .var(0)
			    .node(Kind::CallMayThrow)
			    .constant(isInteger ? T(5) : T(3));
			e.plain(Kind::Store).ptrVar(1).constant(T(7));
		});
		add("may-throw", [](X& e) { e.node(Kind::CallMayThrow).var(0); });
		for (const int access : {0, 3, 9}) { // the type of the access, and which one of the element
			add("load-as-" + std::to_string(access), [&](X& e) { e.node(Kind::LoadAs, {access}).mem(); });
			add("store-as-" + std::to_string(access),
			    [&](X& e) { e.node(Kind::Seq).node(Kind::StoreAs, {access}).mem().var(0).plain(Kind::Load).mem(); });
		}
		for (int form = 0; form < static_cast<int>(NUM_COLUMN_LOOP_OPS); ++form) {
			add("column-" + std::to_string(form),
			    [&](X& e) { e.node(Kind::ColumnLoop, {form, X::op(op)}).mem().mem().var(0); });
		}
		constexpr int unary = static_cast<int>(isInteger ? std::size(INT_LIB_UNARY) : std::size(FLOAT_LIB_UNARY));
		constexpr int binary = static_cast<int>(isInteger ? std::size(INT_LIB_BINARY) : std::size(FLOAT_LIB_BINARY));
		for (int f = 0; f < unary; ++f) {
			add(std::string("lib-") + libraryName(pickLibUnary<T>(static_cast<uint8_t>(f))),
			    [&](X& e) { e.node(Kind::LibUnary, {f}).var(0); });
		}
		for (int f = 0; f < binary; ++f) {
			add(std::string("lib-") + libraryName(pickLibBinary<T>(static_cast<uint8_t>(f))),
			    [&](X& e) { e.node(Kind::LibBinary, {f}).var(0).var(1); });
		}
	}
	if constexpr (isInteger) {
		add("memcmp", [](X& e) { e.node(Kind::MemCompare).mem().ptrVar(1).constant(T(4)); });
		add("shift-rotate", [](X& e) { e.node(Kind::ShiftRotate, {2}).var(0); });
		for (int f = 0; f < static_cast<int>(NUM_OVERFLOW_OPS); ++f) {
			add(std::string("lib-") + libraryName(static_cast<OverflowOp>(f)),
			    [&](X& e) { e.node(Kind::Overflow, {f}).var(0).constant(std::numeric_limits<T>::max()); });
		}
	} else if constexpr (!isBool) {
		add("lib-fma", [](X& e) { e.node(Kind::LibTernary).var(0).var(1).var(2); });
	}
}

/// An enum of the underlying type of E, where shape byte @p which selects E.
template <typename E>
void addExtendedEnumSeeds(std::vector<Seed>& seeds, int which) {
	using X = Extended<E>;
	const auto add = [&](const std::string& name, const auto& body) {
		addExtendedSeed<E>(seeds, name, TypeId::Enum, which, ENUM_NUM_PARAMS, body);
	};
	add("order", [](X& e) { e.node(Kind::Lt).var(0).var(1); });
	add("element-order", [](X& e) { // the choice byte: the element on the left, and Kind::Eq + 5
		e.node(Kind::MemBinary, {(static_cast<int>(Kind::Ge) - static_cast<int>(Kind::Eq)) << 1}).var(1);
	});
	add("select", [](X& e) { e.node(Kind::Select).node(Kind::Gt).var(0).var(1).var(1).var(2); });
	add("cast-i8",
	    [](X& e) { e.node(Kind::EnumCast, {static_cast<int>(Writer::indexOf(TypeId::I8, kIntTypes))}).var(1); });
	add("move", [](X& e) { e.node(Kind::VarMove, {0}).var(1); });
	add("swap", [](X& e) { e.node(Kind::Seq).node(Kind::VarSwap, {0}).node(Kind::Store).var(1); });
}

std::vector<Seed> buildAllSeeds() {
	std::vector<Seed> seeds;

	addLeafSeeds<int8_t>(seeds);
	addLeafSeeds<int16_t>(seeds);
	addLeafSeeds<int32_t>(seeds);
	addLeafSeeds<int64_t>(seeds);
	addLeafSeeds<uint8_t>(seeds);
	addLeafSeeds<uint16_t>(seeds);
	addLeafSeeds<uint32_t>(seeds);
	addLeafSeeds<uint64_t>(seeds);
	addLeafSeeds<float>(seeds);
	addLeafSeeds<double>(seeds);
	addBoolLeafSeeds(seeds);

	addNegMinSeed<int8_t>(seeds);
	addNegMinSeed<int16_t>(seeds);
	addNegMinSeed<int32_t>(seeds);
	addNegMinSeed<int64_t>(seeds);

	addDivMinByMinusOneSeed<int8_t>(seeds);
	addDivMinByMinusOneSeed<int16_t>(seeds);
	addDivMinByMinusOneSeed<int32_t>(seeds);
	addDivMinByMinusOneSeed<int64_t>(seeds);

	addAddOverflowSeed<int8_t>(seeds);
	addAddOverflowSeed<int16_t>(seeds);
	addAddOverflowSeed<int32_t>(seeds);
	addAddOverflowSeed<int64_t>(seeds);
	addAddOverflowSeed<uint8_t>(seeds);
	addAddOverflowSeed<uint16_t>(seeds);
	addAddOverflowSeed<uint32_t>(seeds);
	addAddOverflowSeed<uint64_t>(seeds);

	addWrapThenCompareSeed<int8_t>(seeds);
	addWrapThenCompareSeed<uint32_t>(seeds);

	addFloatDivSeeds<float>(seeds);
	addFloatDivSeeds<double>(seeds);

	addNegZeroSeed<float>(seeds);
	addNegZeroSeed<double>(seeds);

	addCastBoundarySeeds<int64_t, int8_t>(seeds);
	addCastBoundarySeeds<int32_t, uint8_t>(seeds);
	addCastBoundarySeeds<double, int32_t>(seeds);
	addCastBoundarySeeds<float, int64_t>(seeds);
	addCastBoundarySeeds<double, uint64_t>(seeds);

	addF32FoldRoundingSeeds(seeds);

	addArrayLoopSeeds<int8_t>(seeds);
	addArrayLoopSeeds<uint16_t>(seeds);
	addArrayLoopSeeds<int32_t>(seeds);
	addArrayLoopSeeds<int64_t>(seeds);
	addArrayLoopSeeds<double>(seeds);

	addExtendedSeeds<int8_t>(seeds, TypeId::I8);
	addExtendedSeeds<uint16_t>(seeds, TypeId::U16);
	addExtendedSeeds<int32_t>(seeds, TypeId::I32);
	addExtendedSeeds<uint64_t>(seeds, TypeId::U64);
	addExtendedSeeds<double>(seeds, TypeId::F64);
	addExtendedSeeds<bool>(seeds, TypeId::Bool);
	addExtendedEnumSeeds<FuzzEnum>(seeds, 0);
	addExtendedEnumSeeds<FuzzEnumU8>(seeds, 1);
	addExtendedEnumSeeds<FuzzEnumI64>(seeds, 2);

	return seeds;
}

} // namespace nautilus::fuzz::seedgen

namespace {

std::string seedFileName(int index, const std::string& name) {
	// Sized for any int, so GCC's -Wformat-truncation (an error under the
	// project's -Werror flags) can prove the write fits.
	char prefix[32];
	std::snprintf(prefix, sizeof(prefix), "seed-%03d-", index);
	return prefix + name + ".bin";
}

std::vector<uint8_t> readFile(const std::filesystem::path& path) {
	std::ifstream in(path, std::ios::binary);
	return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

/// --check: verifies that `dir` holds exactly the seeds this generator would
/// write -- same seed-*.bin names, same bytes, nothing missing, nothing extra.
/// CI runs this so a change to Ast.hpp's generator that shifts byte offsets
/// cannot silently leave the committed corpus decoding to different programs
/// than the ones it was designed to exercise.
int checkCorpus(const std::filesystem::path& dir) {
	const auto seeds = nautilus::fuzz::seedgen::buildAllSeeds();
	int problems = 0;
	std::vector<std::string> expectedNames;
	int index = 0;
	for (const auto& seed : seeds) {
		const std::string fileName = seedFileName(index++, seed.name);
		expectedNames.push_back(fileName);
		const std::filesystem::path path = dir / fileName;
		if (!std::filesystem::is_regular_file(path)) {
			std::fprintf(stderr, "missing: %s\n", fileName.c_str());
			++problems;
		} else if (readFile(path) != seed.bytes) {
			std::fprintf(stderr, "differs: %s\n", fileName.c_str());
			++problems;
		}
	}
	if (std::filesystem::is_directory(dir)) {
		for (const auto& entry : std::filesystem::directory_iterator(dir)) {
			const std::string fileName = entry.path().filename().string();
			if (fileName.starts_with("seed-") &&
			    std::find(expectedNames.begin(), expectedNames.end(), fileName) == expectedNames.end()) {
				std::fprintf(stderr, "stale: %s\n", fileName.c_str());
				++problems;
			}
		}
	}
	if (problems > 0) {
		std::fprintf(stderr,
		             "%d seed file(s) out of date in %s; regenerate with: nautilus-fuzz-seedgen <corpus-dir> "
		             "(after deleting the old seed-*.bin files)\n",
		             problems, dir.string().c_str());
		return 1;
	}
	std::printf("corpus %s is up to date (%zu seeds)\n", dir.string().c_str(), seeds.size());
	return 0;
}

} // namespace

int main(int argc, char** argv) {
	if (argc == 3 && std::strcmp(argv[1], "--check") == 0) {
		return checkCorpus(argv[2]);
	}
	if (argc != 2) {
		std::fprintf(stderr, "usage: %s <output-dir>\n       %s --check <corpus-dir>\n", argv[0], argv[0]);
		return 1;
	}
	const std::filesystem::path outDir(argv[1]);
	std::filesystem::create_directories(outDir);

	const auto seeds = nautilus::fuzz::seedgen::buildAllSeeds();
	int index = 0;
	for (const auto& seed : seeds) {
		const std::filesystem::path path = outDir / seedFileName(index++, seed.name);
		std::ofstream out(path, std::ios::binary);
		out.write(reinterpret_cast<const char*>(seed.bytes.data()), static_cast<std::streamsize>(seed.bytes.size()));
	}
	std::printf("wrote %zu seed files to %s\n", seeds.size(), outDir.string().c_str());
	return 0;
}
