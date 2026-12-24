#include "int128_ops.hpp"
#include "nautilus/exceptions/ArithmeticException.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include <array>
#include <cstring>
#include <span>

namespace nautilus::builtin::detail {
namespace {
__extension__ typedef __int128 native_int;
__extension__ typedef unsigned __int128 native_uint;

native_int load(const int128_data* p) {
	return static_cast<native_int>((static_cast<native_uint>(static_cast<uint64_t>(p->high)) << 64) | p->low);
}
native_uint loadUnsigned(const int128_data* p) {
	return static_cast<native_uint>(load(p));
}
void save(int128_data* out, native_int value) {
	*out = {static_cast<uint64_t>(value), static_cast<int64_t>(value >> 64)};
}
void saveUnsigned(int128_data* out, native_uint value) {
	save(out, static_cast<native_int>(value));
}
} // namespace

void int128_make_impl(int128_data* out, uint64_t low, int64_t high) {
	*out = {low, high};
}
void int128_add_impl(int128_data* out, const int128_data* a, const int128_data* b) {
	saveUnsigned(out, loadUnsigned(a) + loadUnsigned(b));
}
void int128_sub_impl(int128_data* out, const int128_data* a, const int128_data* b) {
	saveUnsigned(out, loadUnsigned(a) - loadUnsigned(b));
}
void int128_mul_impl(int128_data* out, const int128_data* a, const int128_data* b) {
	saveUnsigned(out, loadUnsigned(a) * loadUnsigned(b));
}
// D10 (06 §4): a division or remainder by zero, and the minimum divided by -1, throw ArithmeticException like the
// checked `div`/`rem` of the core, instead of the trap or the undefined behavior of the C++ operator.
namespace {
void checkDivision(native_int dividend, native_int divisor) {
	constexpr native_int minimum = static_cast<native_int>(static_cast<native_uint>(1) << 127);
	if (divisor == 0 || (divisor == -1 && dividend == minimum)) {
		throw ArithmeticException("integer division or remainder by zero, or the minimum divided by -1");
	}
}
} // namespace
void int128_div_impl(int128_data* out, const int128_data* a, const int128_data* b) {
	const auto dividend = load(a), divisor = load(b);
	checkDivision(dividend, divisor);
	save(out, dividend / divisor);
}
void int128_rem_impl(int128_data* out, const int128_data* a, const int128_data* b) {
	const auto dividend = load(a), divisor = load(b);
	checkDivision(dividend, divisor);
	save(out, dividend % divisor);
}
void int128_and_impl(int128_data* out, const int128_data* a, const int128_data* b) {
	*out = {a->low & b->low, a->high & b->high};
}
void int128_or_impl(int128_data* out, const int128_data* a, const int128_data* b) {
	*out = {a->low | b->low, a->high | b->high};
}
void int128_xor_impl(int128_data* out, const int128_data* a, const int128_data* b) {
	*out = {a->low ^ b->low, a->high ^ b->high};
}
void int128_neg_impl(int128_data* out, const int128_data* a) {
	saveUnsigned(out, -loadUnsigned(a));
}
void int128_not_impl(int128_data* out, const int128_data* a) {
	*out = {~a->low, ~a->high};
}
void int128_shl_impl(int128_data* out, const int128_data* a, uint32_t n) {
	saveUnsigned(out, loadUnsigned(a) << (n & 127));
}
void int128_shr_impl(int128_data* out, const int128_data* a, uint32_t n) {
	save(out, load(a) >> (n & 127));
}
bool int128_eq_impl(const int128_data* a, const int128_data* b) {
	return load(a) == load(b);
}
bool int128_lt_impl(const int128_data* a, const int128_data* b) {
	return load(a) < load(b);
}
bool int128_add_overflows_impl(const int128_data* a, const int128_data* b) {
	native_int ignored;
	return __builtin_add_overflow(load(a), load(b), &ignored);
}
bool int128_sub_overflows_impl(const int128_data* a, const int128_data* b) {
	native_int ignored;
	return __builtin_sub_overflow(load(a), load(b), &ignored);
}
bool int128_mul_overflows_impl(const int128_data* a, const int128_data* b) {
	native_int ignored;
	return __builtin_mul_overflow(load(a), load(b), &ignored);
}
uint64_t int128_low_impl(const int128_data* a) {
	return a->low;
}
int64_t int128_high_impl(const int128_data* a) {
	return a->high;
}
void int128_load_impl(int128_data* out, const void* ptr) {
	std::memcpy(out, ptr, sizeof(*out));
}
void int128_store_impl(void* ptr, const int128_data* value) {
	std::memcpy(ptr, value, sizeof(*value));
}

// ---- registration ---------------------------------------------------------------------------------------------------

namespace {

using nir::Op;
using nir::Ref;
using NirType = nir::TypeId;

constexpr uint8_t kLessSigned = 2, kLessUnsigned = 2 | 8;
constexpr uint8_t kUnaligned = 1; // the alignment code of `load` and `store` for 1 byte

std::optional<int128_data> constantOf(const ext::SimplifyContext& context, Ref value) {
	const auto bytes = context.constantBytes(value);
	if (bytes.size() != sizeof(int128_data)) {
		return std::nullopt;
	}
	int128_data data;
	std::memcpy(&data, bytes.data(), sizeof(data));
	return data;
}

struct Registration {
	NirType type;
	uint16_t makeOpcode = 0;

	Registration() {
		ext::TypeInfo info;
		info.name = "builtin.i128";
		info.size = sizeof(int128_data);
		info.align = alignof(int128_data);
		info.regClass = ext::RegClass::MultiPart;
		info.parts = 2;
		type = static_cast<NirType>(ext::ExtensionRegistry::instance().registerType(std::move(info)));
	}

	Ref constant(ext::SimplifyContext& context, const int128_data& data) const {
		return context.makeConstant(type, std::as_bytes(std::span(&data, 1)));
	}

	/// Registers `builtin.i128_<name>` with the fallback `fn`: the operation has one operand per entry of `operands`,
	/// each in a field.
	template <class R, class... P>
	ext::Operation<R, P...> add(const char* name, R (*fn)(P...), NirType result, std::vector<NirType> operands,
	                            std::function<void(ext::ExpandContext&)> expand,
	                            std::function<Ref(ext::SimplifyContext&)> simplify, uint8_t traits = ext::TraitPure,
	                            ext::EffectClass effects = ext::EffectClass::None) const {
		ext::ExtOpInfo info;
		info.name = std::string("builtin.i128_") + name;
		info.shape.a = ext::FieldKind::Value;
		info.shape.b = operands.size() > 1 ? ext::FieldKind::Value : ext::FieldKind::Unused;
		info.sig.operands = static_cast<uint8_t>(operands.size());
		info.sig.result = result;
		info.sig.operandTypes = std::move(operands);
		info.traits = traits;
		info.effects = effects;
		info.nativeFallback = reinterpret_cast<void*>(fn);
		info.expand = std::move(expand);
		info.simplify = std::move(simplify);
		return {ext::ExtensionRegistry::instance().registerOp(std::move(info)), fn};
	}

	/// The folding of a binary operation: of two constants with its fallback, or with an operand that is `neutral` on
	/// the right.
	std::function<Ref(ext::SimplifyContext&)> folding(void (*fn)(int128_data*, const int128_data*, const int128_data*),
	                                                  std::optional<int128_data> neutral = std::nullopt) const {
		return [self = *this, fn, neutral](ext::SimplifyContext& c) -> Ref {
			const auto b = constantOf(c, c.operands[1]);
			if (!b.has_value()) {
				return nir::NONE;
			}
			if (neutral.has_value() && neutral->low == b->low && neutral->high == b->high) {
				return c.operands[0];
			}
			const auto a = constantOf(c, c.operands[0]);
			if (!a.has_value()) {
				return nir::NONE;
			}
			int128_data result;
			fn(&result, &*a, &*b);
			return self.constant(c, result);
		};
	}
	std::function<Ref(ext::SimplifyContext&)> folding(void (*fn)(int128_data*, const int128_data*)) const {
		return [self = *this, fn](ext::SimplifyContext& c) -> Ref {
			const auto a = constantOf(c, c.operands[0]);
			if (!a.has_value()) {
				return nir::NONE;
			}
			int128_data result;
			fn(&result, &*a);
			return self.constant(c, result);
		};
	}
	std::function<Ref(ext::SimplifyContext&)> folding(void (*fn)(int128_data*, const int128_data*, uint32_t)) const {
		return [self = *this, fn](ext::SimplifyContext& c) -> Ref {
			const auto n = c.constant(c.operands[1]);
			if (!n.has_value()) {
				return nir::NONE;
			}
			if ((*n & 127) == 0) {
				return c.operands[0];
			}
			const auto a = constantOf(c, c.operands[0]);
			if (!a.has_value()) {
				return nir::NONE;
			}
			int128_data result;
			fn(&result, &*a, static_cast<uint32_t>(*n));
			return self.constant(c, result);
		};
	}
	static std::function<Ref(ext::SimplifyContext&)> folding(bool (*fn)(const int128_data*, const int128_data*)) {
		return [fn](ext::SimplifyContext& c) -> Ref {
			const auto a = constantOf(c, c.operands[0]), b = constantOf(c, c.operands[1]);
			return a.has_value() && b.has_value() ? c.makeConstant(NirType::Bool, fn(&*a, &*b)) : nir::NONE;
		};
	}
	/// `low` and `high`: of a constant, or of the operand of the `make` that built the value.
	std::function<Ref(ext::SimplifyContext&)> halfOf(uint32_t part) const {
		return [make = makeOpcode, part](ext::SimplifyContext& c) -> Ref {
			if (const auto a = constantOf(c, c.operands[0])) {
				return c.makeConstant(NirType::I64, part == 0 ? a->low : static_cast<uint64_t>(a->high));
			}
			const auto* definition = c.definition(c.operands[0]);
			return definition != nullptr && definition->op == make ? c.extensionOperands(c.operands[0])[part]
			                                                       : nir::NONE;
		};
	}
};

/// The two halves of `a op b` for an operation without a carry.
std::function<void(ext::ExpandContext&)> partwise(Op op) {
	return [op](ext::ExpandContext& c) {
		for (uint32_t part = 0; part < 2; ++part) {
			c.setResult(part, c.emit(op, NirType::I64, 0, c.operand(0, part), c.operand(1, part)));
		}
	};
}

struct Halves {
	Ref low, high;
};
Halves emitAdd(ext::ExpandContext& c, Halves a, Halves b) {
	const auto low = c.emit(Op::Add, NirType::I64, 0, a.low, b.low);
	const auto carry = c.emit(Op::Cast, NirType::I64, static_cast<uint8_t>(nir::CastKind::Zext),
	                          c.emit(Op::Cmp, NirType::Bool, kLessUnsigned, low, a.low));
	const auto high = c.emit(Op::Add, NirType::I64, 0, a.high, b.high);
	return {low, c.emit(Op::Add, NirType::I64, 0, high, carry)};
}
Halves emitSub(ext::ExpandContext& c, Halves a, Halves b) {
	const auto low = c.emit(Op::Sub, NirType::I64, 0, a.low, b.low);
	const auto borrow = c.emit(Op::Cast, NirType::I64, static_cast<uint8_t>(nir::CastKind::Zext),
	                           c.emit(Op::Cmp, NirType::Bool, kLessUnsigned, a.low, b.low));
	const auto high = c.emit(Op::Sub, NirType::I64, 0, a.high, b.high);
	return {low, c.emit(Op::Sub, NirType::I64, 0, high, borrow)};
}
Halves operandHalves(const ext::ExpandContext& c, uint32_t index) {
	return {c.operand(index, 0), c.operand(index, 1)};
}
void setHalves(ext::ExpandContext& c, Halves value) {
	c.setResult(0, value.low);
	c.setResult(1, value.high);
}
/// Whether `x & y` is negative: the overflow of an addition or subtraction from the signs of its operands and result.
void setSignOfAnd(ext::ExpandContext& c, Ref x, Ref y) {
	const auto both = c.emit(Op::BAnd, NirType::I64, 0, x, y);
	c.setResult(0, c.emit(Op::Cmp, NirType::Bool, kLessSigned, both, c.constant(NirType::I64, 0)));
}

Int128Operations registerOperations() {
	Registration r;
	const auto I128 = r.type;
	const auto I64 = NirType::I64;
	const auto Bool = NirType::Bool;
	constexpr uint8_t commutative = ext::TraitPure | ext::TraitCommutative;

	const auto make = r.add(
	    "make", &int128_make_impl, I128, {I64, I64},
	    [](ext::ExpandContext& c) { setHalves(c, {c.operand(0), c.operand(1)}); },
	    [r](ext::SimplifyContext& c) -> Ref {
		    const auto low = c.constant(c.operands[0]), high = c.constant(c.operands[1]);
		    return low.has_value() && high.has_value() ? r.constant(c, {*low, static_cast<int64_t>(*high)}) : nir::NONE;
	    });
	r.makeOpcode = make.opcode;

	return Int128Operations {
	    .type = static_cast<uint8_t>(I128),
	    .make = make,
	    .add = r.add(
	        "add", &int128_add_impl, I128, {I128, I128},
	        [](ext::ExpandContext& c) { setHalves(c, emitAdd(c, operandHalves(c, 0), operandHalves(c, 1))); },
	        r.folding(&int128_add_impl, int128_data {0, 0}), commutative),
	    .sub = r.add(
	        "sub", &int128_sub_impl, I128, {I128, I128},
	        [](ext::ExpandContext& c) { setHalves(c, emitSub(c, operandHalves(c, 0), operandHalves(c, 1))); },
	        r.folding(&int128_sub_impl, int128_data {0, 0})),
	    // no expansion: the core has no 64 x 64 -> 128 multiplication
	    .mul = r.add("mul", &int128_mul_impl, I128, {I128, I128}, nullptr,
	                 r.folding(&int128_mul_impl, int128_data {1, 0}), commutative),
	    .bitAnd = r.add("and", &int128_and_impl, I128, {I128, I128}, partwise(Op::BAnd),
	                    r.folding(&int128_and_impl, int128_data {~uint64_t {0}, -1}), commutative),
	    .bitOr = r.add("or", &int128_or_impl, I128, {I128, I128}, partwise(Op::BOr),
	                   r.folding(&int128_or_impl, int128_data {0, 0}), commutative),
	    .bitXor = r.add("xor", &int128_xor_impl, I128, {I128, I128}, partwise(Op::BXor),
	                    r.folding(&int128_xor_impl, int128_data {0, 0}), commutative),
	    .neg = r.add(
	        "neg", &int128_neg_impl, I128, {I128},
	        [](ext::ExpandContext& c) {
		        const auto zero = c.constant(NirType::I64, 0);
		        setHalves(c, emitSub(c, {zero, zero}, operandHalves(c, 0)));
	        },
	        r.folding(&int128_neg_impl)),
	    .bitNot = r.add(
	        "not", &int128_not_impl, I128, {I128},
	        [](ext::ExpandContext& c) {
		        const auto ones = c.constant(NirType::I64, ~uint64_t {0});
		        for (uint32_t part = 0; part < 2; ++part) {
			        c.setResult(part, c.emit(Op::BXor, NirType::I64, 0, c.operand(0, part), ones));
		        }
	        },
	        r.folding(&int128_not_impl)),
	    .shl = r.add("shl", &int128_shl_impl, I128, {I128, NirType::I32}, nullptr, r.folding(&int128_shl_impl)),
	    .shr = r.add("shr", &int128_shr_impl, I128, {I128, NirType::I32}, nullptr, r.folding(&int128_shr_impl)),
	    .eq = r.add(
	        "eq", &int128_eq_impl, Bool, {I128, I128},
	        [](ext::ExpandContext& c) {
		        const auto low = c.emit(Op::BXor, NirType::I64, 0, c.operand(0, 0), c.operand(1, 0));
		        const auto high = c.emit(Op::BXor, NirType::I64, 0, c.operand(0, 1), c.operand(1, 1));
		        const auto either = c.emit(Op::BOr, NirType::I64, 0, low, high);
		        c.setResult(0, c.emit(Op::Cmp, NirType::Bool, 0, either, c.constant(NirType::I64, 0)));
	        },
	        r.folding(&int128_eq_impl), commutative),
	    .lt = r.add(
	        "lt", &int128_lt_impl, Bool, {I128, I128},
	        [](ext::ExpandContext& c) {
		        const auto low = c.emit(Op::Cmp, NirType::Bool, kLessUnsigned, c.operand(0, 0), c.operand(1, 0));
		        const auto high = c.emit(Op::Cmp, NirType::Bool, kLessSigned, c.operand(0, 1), c.operand(1, 1));
		        const auto same = c.emit(Op::Cmp, NirType::Bool, 0, c.operand(0, 1), c.operand(1, 1));
		        c.setResult(0, c.emit(Op::Select, NirType::Bool, 0, same, low, high));
	        },
	        r.folding(&int128_lt_impl)),
	    .addOverflows = r.add(
	        "add_overflows", &int128_add_overflows_impl, Bool, {I128, I128},
	        [](ext::ExpandContext& c) {
		        const auto a = operandHalves(c, 0), b = operandHalves(c, 1);
		        const auto sum = emitAdd(c, a, b);
		        setSignOfAnd(c, c.emit(Op::BXor, NirType::I64, 0, a.high, sum.high),
		                     c.emit(Op::BXor, NirType::I64, 0, b.high, sum.high));
	        },
	        r.folding(&int128_add_overflows_impl), commutative),
	    .subOverflows = r.add(
	        "sub_overflows", &int128_sub_overflows_impl, Bool, {I128, I128},
	        [](ext::ExpandContext& c) {
		        const auto a = operandHalves(c, 0), b = operandHalves(c, 1);
		        const auto difference = emitSub(c, a, b);
		        setSignOfAnd(c, c.emit(Op::BXor, NirType::I64, 0, a.high, b.high),
		                     c.emit(Op::BXor, NirType::I64, 0, a.high, difference.high));
	        },
	        r.folding(&int128_sub_overflows_impl)),
	    .mulOverflows = r.add("mul_overflows", &int128_mul_overflows_impl, Bool, {I128, I128}, nullptr,
	                          r.folding(&int128_mul_overflows_impl), commutative),
	    .low = r.add(
	        "low", &int128_low_impl, I64, {I128}, [](ext::ExpandContext& c) { c.setResult(0, c.operand(0, 0)); },
	        r.halfOf(0)),
	    .high = r.add(
	        "high", &int128_high_impl, I64, {I128}, [](ext::ExpandContext& c) { c.setResult(0, c.operand(0, 1)); },
	        r.halfOf(1)),
	    .load = r.add(
	        "load", &int128_load_impl, I128, {NirType::Ptr},
	        [](ext::ExpandContext& c) {
		        const auto high = c.emit(Op::Add, NirType::Ptr, 0, c.operand(0), c.constant(NirType::I64, 8));
		        setHalves(c, {c.emit(Op::Load, NirType::I64, kUnaligned, c.operand(0)),
		                      c.emit(Op::Load, NirType::I64, kUnaligned, high)});
	        },
	        nullptr, ext::TraitPure, ext::EffectClass::Read),
	    .store = r.add(
	        "store", &int128_store_impl, NirType::Void, {NirType::Ptr, I128},
	        [](ext::ExpandContext& c) {
		        const auto high = c.emit(Op::Add, NirType::Ptr, 0, c.operand(0), c.constant(NirType::I64, 8));
		        c.emit(Op::Store, NirType::Void, kUnaligned, c.operand(0), c.operand(1, 0));
		        c.emit(Op::Store, NirType::Void, kUnaligned, high, c.operand(1, 1));
	        },
	        nullptr, 0, ext::EffectClass::Write),
	};
}

/// The static registration: the operations, and the two that may throw, which an extension operation must not
/// (13 §5.11): they are intrinsics, called with the addresses of the slots and with an unwind edge.
struct Registrar {
	Registrar() {
		int128Operations();
		using nir::makeTypeWord;
		const auto type = makeTypeWord(static_cast<NirType>(int128Operations().type));
		ext::registerIntrinsicFor("builtin.i128_div", &int128_div_impl, {type, type, type});
		ext::registerIntrinsicFor("builtin.i128_rem", &int128_rem_impl, {type, type, type});
	}
};
const Registrar registrar_;

} // namespace

const Int128Operations& int128Operations() {
	static const Int128Operations operations = registerOperations();
	return operations;
}

// ---- the operations of `val<__int128>` ----------------------------------------------------------------------------

namespace {
/// A division: it may throw, and it reads and writes nothing but its operands and result.
constexpr FunctionAttributes kDivision {ModRefInfo::ModRef, false, false, true};
} // namespace

uint8_t int128_type() {
	return int128Operations().type;
}
Int128Value int128_make(const val<uint64_t>& low, const val<int64_t>& high) {
	return ext::extensionValue<int128_data>(int128Operations().type, int128Operations().make, low, high);
}
Int128Value int128_box(const val<int128_data*>& pointer) {
	return Int128Value::at(int128Operations().type, pointer);
}
#define NAUTILUS_INT128_BINARY(NAME, OPERATION)                                                                        \
	Int128Value NAME(const Int128Value& a, const Int128Value& b) {                                                     \
		return ext::extensionValue<int128_data>(int128Operations().type, int128Operations().OPERATION, a, b);          \
	}
NAUTILUS_INT128_BINARY(int128_add, add)
NAUTILUS_INT128_BINARY(int128_sub, sub)
NAUTILUS_INT128_BINARY(int128_mul, mul)
NAUTILUS_INT128_BINARY(int128_and, bitAnd)
NAUTILUS_INT128_BINARY(int128_or, bitOr)
NAUTILUS_INT128_BINARY(int128_xor, bitXor)
#undef NAUTILUS_INT128_BINARY
Int128Value int128_div(const Int128Value& a, const Int128Value& b) {
	return ext::extensionInvoke<int128_data>(int128Operations().type, kDivision, &int128_div_impl, a, b);
}
Int128Value int128_rem(const Int128Value& a, const Int128Value& b) {
	return ext::extensionInvoke<int128_data>(int128Operations().type, kDivision, &int128_rem_impl, a, b);
}
Int128Value int128_neg(const Int128Value& a) {
	return ext::extensionValue<int128_data>(int128Operations().type, int128Operations().neg, a);
}
Int128Value int128_not(const Int128Value& a) {
	return ext::extensionValue<int128_data>(int128Operations().type, int128Operations().bitNot, a);
}
Int128Value int128_shl(const Int128Value& a, const val<uint32_t>& amount) {
	return ext::extensionValue<int128_data>(int128Operations().type, int128Operations().shl, a, amount);
}
Int128Value int128_shr(const Int128Value& a, const val<uint32_t>& amount) {
	return ext::extensionValue<int128_data>(int128Operations().type, int128Operations().shr, a, amount);
}
#define NAUTILUS_INT128_PREDICATE(NAME, OPERATION)                                                                     \
	val<bool> NAME(const Int128Value& a, const Int128Value& b) {                                                       \
		return ext::extensionCall(int128Operations().OPERATION, a, b);                                                 \
	}
NAUTILUS_INT128_PREDICATE(int128_eq, eq)
NAUTILUS_INT128_PREDICATE(int128_lt, lt)
NAUTILUS_INT128_PREDICATE(int128_add_overflows, addOverflows)
NAUTILUS_INT128_PREDICATE(int128_sub_overflows, subOverflows)
NAUTILUS_INT128_PREDICATE(int128_mul_overflows, mulOverflows)
#undef NAUTILUS_INT128_PREDICATE
val<uint64_t> int128_low(const Int128Value& a) {
	return ext::extensionCall(int128Operations().low, a);
}
val<int64_t> int128_high(const Int128Value& a) {
	return ext::extensionCall(int128Operations().high, a);
}
Int128Value int128_load(const val<const void*>& pointer) {
	return ext::extensionValue<int128_data>(int128Operations().type, int128Operations().load, pointer);
}
void int128_store(const val<void*>& pointer, const Int128Value& value) {
	ext::extensionCall(int128Operations().store, pointer, value);
}

} // namespace nautilus::builtin::detail
