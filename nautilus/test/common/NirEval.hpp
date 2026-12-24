#pragma once

// A reference evaluator for SSA-level NIR, for tests only: it follows 13-nir-spec.md §5 operation by operation
// (wrapping integers, checked division that throws, IEEE floats, saturating float to integer casts, masked shifts) and
// runs external calls on the host. It is slow and simple on purpose; it is the oracle against which the conversion, and
// later the backends, are compared.

#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/extensions/VectorOps.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Semantics.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace nautilus::nir::test {

/// What a checked division throws (D10).
class ArithmeticError : public std::runtime_error {
public:
	using std::runtime_error::runtime_error;
};

class Evaluator {
public:
	explicit Evaluator(const Module& m) : m_(m) {
	}

	/// Calls the function `name` with raw argument bits (floats as their bit patterns, pointers as addresses) and
	/// returns the raw bits of the result, zero-extended; 0 for a void function. Throws what the function throws.
	uint64_t call(std::string_view name, std::span<const uint64_t> args) {
		for (uint32_t f = 0; f < m_.functions.size(); ++f) {
			if (m_.name(m_.functions[f].nameId) == name) {
				return run(f, args);
			}
		}
		throw std::runtime_error("no function named " + std::string(name));
	}

	static uint64_t bitsOf(float v) {
		return std::bit_cast<uint32_t>(v);
	}
	static uint64_t bitsOf(double v) {
		return std::bit_cast<uint64_t>(v);
	}

private:
	static uint32_t widthOf(TypeId t) {
		return semantics::widthOf(t);
	}
	static uint64_t mask(TypeId t) {
		return semantics::mask(t);
	}
	static uint64_t canon(uint64_t v, TypeId t) {
		return semantics::canon(v, t);
	}
	static int64_t sext(uint64_t v, TypeId t) {
		return semantics::sext(v, t);
	}
	static bool isFloat(TypeId t) {
		return semantics::isFloatType(t);
	}

	using Lanes = std::array<uint64_t, ext::vec::MAX_LANES>;
	struct Frame {
		const FunctionRecord* fn;
		uint32_t index;
		std::vector<uint64_t> value;
		std::vector<TypeId> type;
		std::vector<Lanes> lanes; ///< the vector values, one entry per lane; empty in a function without any
		std::vector<std::vector<std::max_align_t>> slots;
	};

	uint64_t get(const Frame& fr, Ref r) const {
		if (r == NONE) {
			return 0;
		}
		if (isConstRef(r)) {
			return m_.consts.record(r).bits;
		}
		return fr.value[r];
	}
	TypeId typeOf(const Frame& fr, Ref r) const {
		if (isConstRef(r)) {
			return static_cast<TypeId>(m_.consts.record(r).type);
		}
		return fr.type[r];
	}

	uint64_t run(uint32_t f, std::span<const uint64_t> args);
	uint64_t callNative(const void* fn, const std::vector<uint64_t>& args, TypeId result) const;
	uint64_t cast(uint8_t kind, uint64_t v, TypeId from, TypeId to) const;
	uint64_t compare(const Inst& inst, uint64_t a, uint64_t b, TypeId t) const;

	void vectorOp(Frame& fr, uint32_t id, const Inst& inst) const;
	static uint64_t readMemory(uint64_t address, TypeId t) {
		uint64_t v = 0;
		std::memcpy(&v, reinterpret_cast<const void*>(address), t == TypeId::Bool ? 1 : widthOf(t) / 8);
		return v;
	}
	static void writeMemory(uint64_t address, uint64_t v, TypeId t) {
		std::memcpy(reinterpret_cast<void*>(address), &v, t == TypeId::Bool ? 1 : widthOf(t) / 8);
	}

	const Module& m_;
	/// A function that does not finish within this many instructions is reported, not waited for.
	uint64_t budget_ = 50'000'000;
};

inline uint64_t Evaluator::callNative(const void* fn, const std::vector<uint64_t>& args, TypeId result) const {
	if (args.size() > 6) {
		throw std::runtime_error("the evaluator calls natives with at most six arguments");
	}
	uint64_t a[6] = {};
	for (size_t i = 0; i < args.size(); ++i) {
		a[i] = args[i];
	}
	auto f = reinterpret_cast<uint64_t (*)(uint64_t, uint64_t, uint64_t, uint64_t, uint64_t, uint64_t)>(
	    const_cast<void*>(fn));
	uint64_t r = f(a[0], a[1], a[2], a[3], a[4], a[5]);
	return result == TypeId::Void ? 0 : canon(r, result);
}

inline uint64_t Evaluator::cast(uint8_t kind, uint64_t v, TypeId from, TypeId to) const {
	auto r = semantics::evalCast(kind, v, from, to);
	if (!r) {
		throw std::runtime_error("invalid cast kind");
	}
	return *r;
}

inline uint64_t Evaluator::compare(const Inst& inst, uint64_t a, uint64_t b, TypeId t) const {
	return semantics::evalCompare(inst.flags, a, b, t);
}

/// The vector operations of 13-nir-spec.md §5.12, lane by lane.
inline void Evaluator::vectorOp(Frame& fr, uint32_t id, const Inst& inst) const {
	using ext::vec::VOp;
	if (fr.lanes.empty()) {
		fr.lanes.resize(fr.value.size());
	}
	const auto shapeOf = [&](Ref r) {
		return ext::vec::shapeOf(typeOf(fr, r)).value_or(ext::vec::Shape {});
	};
	const auto op = ext::vec::vopOf(inst.op);
	const auto result = ext::vec::shapeOf(fr.type[id]).value_or(ext::vec::Shape {});
	const uint32_t* list = m_.extra.data() + inst.c + 1; // scatter
	const auto operand = [&](Ref r) {
		return isValueRef(r) && r < fr.lanes.size() ? fr.lanes[r] : Lanes {};
	};
	const Lanes a = operand(inst.a), b = operand(inst.b), c = operand(inst.c);
	Lanes& out = fr.lanes[id];
	const auto each = [&](auto&& f) {
		for (uint32_t k = 0; k < result.lanes; ++k) {
			out[k] = canon(f(k), result.elem);
		}
	};
	const auto binary = [&](Op core, uint8_t flags = 0) {
		each([&](uint32_t k) { return *semantics::evalBinary(core, flags, result.elem, a[k], b[k]); });
	};
	const uint64_t size = result.lanes != 0 && !result.isMask() ? sizeOf(result.elem) : 0;
	switch (op) {
	case VOp::Splat:
		return each([&](uint32_t) { return get(fr, inst.a); });
	case VOp::Step:
		return each([&](uint32_t k) { return get(fr, inst.a) + uint64_t(int64_t(int32_t(inst.b))) * k; });
	case VOp::Add:
		return binary(Op::Add);
	case VOp::Sub:
		return binary(Op::Sub);
	case VOp::Mul:
		return binary(Op::Mul);
	case VOp::Div:
		return binary(Op::Div);
	case VOp::BAnd:
		return binary(Op::BAnd);
	case VOp::BOr:
		return binary(Op::BOr);
	case VOp::BXor:
		return binary(Op::BXor);
	case VOp::Shl:
		return binary(Op::Shl);
	case VOp::Shr:
		return binary(Op::Shr, inst.flags);
	case VOp::FNeg:
		return each([&](uint32_t k) { return *semantics::evalUnary(Op::FNeg, result.elem, a[k]); });
	case VOp::BNot:
		return each([&](uint32_t k) { return ~a[k]; });
	case VOp::Cmp:
		return each([&](uint32_t k) { return compare(inst, a[k], b[k], shapeOf(inst.a).elem); });
	case VOp::Select:
		return each([&](uint32_t k) { return a[k] != 0 ? b[k] : c[k]; });
	case VOp::Cast:
		return each([&](uint32_t k) { return cast(inst.flags, a[k], shapeOf(inst.a).elem, result.elem); });
	case VOp::Load:
		return each([&](uint32_t k) { return readMemory(get(fr, inst.a) + k * size, result.elem); });
	case VOp::LoadMasked:
		return each([&](uint32_t k) { return b[k] ? readMemory(get(fr, inst.a) + k * size, result.elem) : 0; });
	case VOp::Gather:
		return each([&](uint32_t k) { return c[k] ? readMemory(get(fr, inst.a) + b[k], result.elem) : 0; });
	case VOp::Store:
	case VOp::StoreMasked:
	case VOp::StorePacked: {
		const auto v = shapeOf(inst.b);
		uint64_t next = get(fr, inst.a);
		for (uint32_t k = 0; k < v.lanes; ++k) {
			const bool on = op == VOp::Store || c[k] != 0;
			if (on) {
				writeMemory(next, b[k], v.elem);
			}
			next += on || op != VOp::StorePacked ? sizeOf(v.elem) : 0;
		}
		if (op == VOp::StorePacked && inst.flags == ext::vec::PACKED_SPARE) {
			// what is behind is undefined: something that a sum or a compare notices
			for (const uint64_t end = get(fr, inst.a) + v.bytes(); next < end; next += sizeOf(v.elem)) {
				writeMemory(next, 0x4142434445464748, v.elem);
			}
		}
		return;
	}
	case VOp::Scatter: {
		const Lanes offset = operand(list[1]), v = operand(list[2]), on = operand(list[3]);
		const auto elem = shapeOf(list[2]).elem;
		for (uint32_t k = 0; k < shapeOf(list[2]).lanes; ++k) {
			if (on[k] != 0) {
				const uint64_t at = get(fr, list[0]) + offset[k];
				writeMemory(
				    at, inst.flags == 0 ? v[k] : *semantics::evalBinary(Op::Add, 0, elem, readMemory(at, elem), v[k]),
				    elem);
			}
		}
		return;
	}
	case VOp::Count:
	case VOp::Any: {
		uint64_t n = 0;
		for (uint32_t k = 0; k < shapeOf(inst.a).lanes; ++k) {
			n += a[k];
		}
		fr.value[id] = op == VOp::Any ? n != 0 : n;
		return;
	}
	case VOp::Reduce: {
		const auto v = shapeOf(inst.a);
		constexpr std::array<uint8_t, 5> KEEPS {0, 2, 4, 2 | 8, 4 | 8};
		uint64_t r = a[0];
		for (uint32_t k = 1; k < v.lanes; ++k) {
			r = inst.flags == 0                                              ? canon(r + a[k], v.elem)
			    : semantics::evalCompare(KEEPS[inst.flags], r, a[k], v.elem) ? r
			                                                                 : a[k];
		}
		fr.value[id] = r;
		return;
	}
	case VOp::Extract:
		fr.value[id] = a[inst.b];
		return;
	case VOp::Insert:
		return each([&](uint32_t k) { return k == inst.c ? get(fr, inst.b) : a[k]; });
	default:
		return; // End
	}
}

inline uint64_t Evaluator::run(uint32_t f, std::span<const uint64_t> args) {
	Frame fr;
	fr.fn = &m_.functions[f];
	fr.index = f;
	auto insts = m_.functionInsts(f);
	auto blocks = m_.functionBlocks(f);
	fr.value.assign(insts.size(), 0);
	// the types of the block arguments too: a compare or a cast asks for the type of its operand
	fr.type.resize(insts.size());
	for (size_t i = 0; i < insts.size(); ++i) {
		fr.type[i] = static_cast<TypeId>(insts[i].type);
	}
	for (const auto& a : m_.functionAllocas(f)) {
		fr.slots.emplace_back((a.size + sizeof(std::max_align_t) - 1) / sizeof(std::max_align_t) + 1);
	}

	uint32_t block = 0;
	// the parameters are the entry block's arguments
	for (uint32_t i = 0; i < blocks[0].argCount; ++i) {
		fr.value[i] = canon(args[i], fr.type[i]);
	}
	std::exception_ptr pending;

	auto jump = [&](uint32_t target, const uint32_t* argList, uint32_t argc) {
		std::vector<uint64_t> values(argc);
		for (uint32_t i = 0; i < argc; ++i) {
			values[i] = get(fr, argList[i]);
		}
		const auto& tb = blocks[target];
		for (uint32_t i = 0; i < argc; ++i) {
			fr.value[tb.first + i] = values[i];
		}
		if (!fr.lanes.empty()) {
			std::vector<Lanes> vectors(argc);
			for (uint32_t i = 0; i < argc; ++i) {
				vectors[i] = isValueRef(argList[i]) ? fr.lanes[argList[i]] : Lanes {};
			}
			for (uint32_t i = 0; i < argc; ++i) {
				fr.lanes[tb.first + i] = vectors[i];
			}
		}
		block = target;
	};

	for (;;) {
		const auto& blk = blocks[block];
		for (uint32_t k = blk.argCount; k < blk.count; ++k) {
			const uint32_t id = blk.first + k;
			const Inst& inst = insts[id];
			if (budget_-- == 0) {
				throw std::runtime_error("the evaluator ran out of its instruction budget");
			}
			const auto type = fr.type[id];
			auto A = [&] {
				return get(fr, inst.a);
			};
			auto B = [&] {
				return get(fr, inst.b);
			};
			auto C = [&] {
				return get(fr, inst.c);
			};
			auto unwindTo = [&](uint32_t unwind) -> bool {
				// an exception reached an instruction: continue in its landing pad, or propagate
				if (unwind == NO_UNWIND || unwind == NO_CLEANUP) {
					return false;
				}
				pending = std::current_exception();
				block = unwind;
				return true;
			};
			bool jumped = false;
			try {
				switch (static_cast<Op>(inst.op)) {
				case Op::Add:
				case Op::Sub:
				case Op::Mul:
				case Op::And:
				case Op::Or:
				case Op::BAnd:
				case Op::BOr:
				case Op::BXor:
				case Op::Shl:
				case Op::Shr:
				case Op::Div:
				case Op::Rem: {
					auto r = semantics::evalBinary(static_cast<Op>(inst.op), inst.flags, type, A(), B());
					if (!r) {
						throw ArithmeticError("a division that throws");
					}
					fr.value[id] = *r;
					break;
				}
				case Op::FNeg:
				case Op::Not:
				case Op::BNot:
					fr.value[id] = *semantics::evalUnary(static_cast<Op>(inst.op), type, A());
					break;
				case Op::Cmp:
					fr.value[id] = compare(inst, A(), B(), typeOf(fr, inst.a));
					break;
				case Op::Select:
					fr.value[id] = (A() & 1) ? B() : C();
					break;
				case Op::Cast:
					fr.value[id] = cast(inst.flags & 15, A(), typeOf(fr, inst.a), type);
					break;
				case Op::Load: {
					const auto* p = reinterpret_cast<const unsigned char*>(A());
					uint64_t v = 0;
					std::memcpy(&v, p, type == TypeId::Bool ? 1 : widthOf(type) / 8);
					fr.value[id] = type == TypeId::Bool ? (v != 0) : v;
					break;
				}
				case Op::Store: {
					auto* p = reinterpret_cast<unsigned char*>(A());
					auto t = typeOf(fr, inst.b);
					uint64_t v = B();
					std::memcpy(p, &v, t == TypeId::Bool ? 1 : widthOf(t) / 8);
					break;
				}
				case Op::Alloca:
					fr.value[id] = reinterpret_cast<uint64_t>(fr.slots[inst.a].data());
					break;
				case Op::PtrConst:
					fr.value[id] = inst.a == NONE ? 0 : m_.pointers[inst.a].address;
					break;
				case Op::DataAddr:
					fr.value[id] = reinterpret_cast<uint64_t>(m_.dataBytes.data() + m_.data[inst.a].byteOffset);
					break;
				case Op::Call:
				case Op::CallIndirect: {
					const uint32_t* list = m_.extra.data() + inst.c;
					const uint32_t argc = list[0];
					std::vector<uint64_t> callArgs(argc);
					for (uint32_t i = 0; i < argc; ++i) {
						callArgs[i] = get(fr, list[1 + i]);
					}
					const uint32_t unwind = list[1 + argc];
					try {
						if (static_cast<Op>(inst.op) == Op::CallIndirect) {
							fr.value[id] = callNative(reinterpret_cast<const void*>(A()), callArgs, type);
						} else {
							const auto& callee = m_.callees[inst.a];
							switch (static_cast<CalleeKind>(callee.kind)) {
							case CalleeKind::Internal:
								fr.value[id] = run(callee.target, callArgs);
								break;
							case CalleeKind::External:
								fr.value[id] = callNative(
								    reinterpret_cast<const void*>(m_.pointers[callee.target].address), callArgs, type);
								break;
							case CalleeKind::Intrinsic:
								fr.value[id] = callNative(intrinsicOf(m_, callee)->fallback, callArgs, type);
								break;
							default:
								throw std::runtime_error("the evaluator does not run imported callees");
							}
						}
					} catch (...) {
						if (!unwindTo(unwind)) {
							throw;
						}
						jumped = true;
					}
					break;
				}
				case Op::Br: {
					const uint32_t* list = m_.extra.data() + inst.c;
					jump(inst.a, list + 1, list[0]);
					jumped = true;
					break;
				}
				case Op::CondBr: {
					const uint32_t* list = m_.extra.data() + inst.c;
					const uint32_t tc = list[1];
					if (A() & 1) {
						jump(inst.b, list + 2, tc);
					} else {
						jump(list[2 + tc], list + 4 + tc, list[3 + tc]);
					}
					jumped = true;
					break;
				}
				case Op::Ret:
					return inst.a == NONE ? 0 : get(fr, inst.a);
				case Op::Resume:
					std::rethrow_exception(pending);
				case Op::BlockArg:
					break;
				default:
					if (ext::vec::isVectorOp(inst.op)) {
						vectorOp(fr, id, inst);
						break;
					}
					throw std::runtime_error("the evaluator does not run opcode " + std::to_string(inst.op));
				}
			} catch (const ArithmeticError&) {
				// a checked division that throws unwinds like a call
				const bool checked =
				    (inst.op == static_cast<uint16_t>(Op::Div) || inst.op == static_cast<uint16_t>(Op::Rem)) &&
				    (inst.flags & 2);
				if (!checked || !unwindTo(inst.c)) {
					throw;
				}
				jumped = true;
			}
			if (jumped) {
				break;
			}
		}
	}
}

} // namespace nautilus::nir::test
