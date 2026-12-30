#pragma once

// A reference evaluator for SSA-level NIR, for tests only: it follows 13-nir-spec.md §5 operation by operation
// (wrapping integers, checked division that throws, IEEE floats, saturating float to integer casts, masked shifts) and
// runs external calls on the host. It is slow and simple on purpose; it is the oracle against which the conversion, and
// later the backends, are compared.

#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include "nautilus/nir/Module.hpp"
#include "nautilus/nir/Semantics.hpp"
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <exception>
#include <functional>
#include <limits>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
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

	/// A value of an extension type: up to 16 parts of 64 bits, whose meaning is up to the plugin.
	using Parts = std::array<uint64_t, 16>;

	/// What the evaluation of an extension operation gets: its operands by reference, and where its result goes.
	struct ExtensionCall {
		const Module& module;
		const Inst& inst;
		TypeId type;                         ///< of the result
		std::function<uint64_t(Ref)> scalar; ///< the bits of a core value
		std::function<Parts(Ref)> parts;     ///< the value of an extension type
		std::function<TypeId(Ref)> typeOf;   ///< the type of an operand
		uint64_t result = 0;                 ///< of a core type
		Parts resultParts {};                ///< of an extension type
	};
	/// Evaluates the extension operations; returns false for one it does not know. The tests of a plugin set it.
	using ExtensionEvaluator = std::function<bool(ExtensionCall&)>;
	static ExtensionEvaluator& extensions() {
		static ExtensionEvaluator evaluator;
		return evaluator;
	}

	static uint64_t readMemory(uint64_t address, TypeId t) {
		uint64_t v = 0;
		std::memcpy(&v, reinterpret_cast<const void*>(address), t == TypeId::Bool ? 1 : widthOf(t) / 8);
		return v;
	}
	static void writeMemory(uint64_t address, uint64_t v, TypeId t) {
		std::memcpy(reinterpret_cast<void*>(address), &v, t == TypeId::Bool ? 1 : widthOf(t) / 8);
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

	struct Frame {
		const FunctionRecord* fn;
		uint32_t index;
		std::vector<uint64_t> value;
		std::vector<TypeId> type;
		std::vector<Parts> parts; ///< the values of extension types; empty in a function without any
		std::vector<std::vector<std::byte>> slots;
		std::vector<uint64_t> slotAddress; ///< of the first aligned byte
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
	uint64_t callNative(const void* fn, const std::vector<uint64_t>& args, const SignatureRecord& signature) const;
	uint64_t cast(uint8_t kind, uint64_t v, TypeId from, TypeId to) const;
	uint64_t compare(const Inst& inst, uint64_t a, uint64_t b, TypeId t) const;

	bool extensionOp(Frame& fr, uint32_t id, const Inst& inst) const;

	const Module& m_;
	/// A function that does not finish within this many instructions is reported, not waited for.
	uint64_t budget_ = 50'000'000;
};

inline uint64_t Evaluator::callNative(const void* fn, const std::vector<uint64_t>& args,
                                      const SignatureRecord& signature) const {
	// Integers and floats are passed in registers of their own, each kind in the order of the parameters, by both ABIs
	// that Nautilus runs on (System V x86-64 and AAPCS64), so one function type stands for every callee with up to six
	// integers and eight floats. Further integers are the last parameters of the type: x86-64 passes them on the stack,
	// AAPCS64 the first two in registers and the rest on the stack, and that is where a callee looks for them.
	constexpr size_t integerRegisters = 6, floatRegisters = 8, stackArguments = 8;
	uint64_t n[integerRegisters + stackArguments] = {};
	double d[floatRegisters] = {};
	size_t integers = 0, floats = 0;
	for (size_t i = 0; i < args.size(); ++i) {
		const auto word = m_.paramType(signature, static_cast<uint32_t>(i));
		if (isFloat(nir::typeOf(word))) {
			if (floats == floatRegisters) {
				throw std::runtime_error("the evaluator calls natives with at most eight float arguments");
			}
			// a float is the lower half of its register
			d[floats++] = std::bit_cast<double>(args[i]);
		} else {
			if (integers == integerRegisters + stackArguments) {
				throw std::runtime_error("the evaluator calls natives with at most 14 integer arguments");
			}
			// the caller extends a narrow argument the way its type says
			n[integers++] =
			    extKindOf(word) == ExtKind::Sext ? static_cast<uint64_t>(sext(args[i], nir::typeOf(word))) : args[i];
		}
	}
#if defined(__APPLE__) && defined(__aarch64__)
	// Apple does not give an argument on the stack eight bytes, but its size and alignment.
	constexpr size_t used = 8; // registers
	uint8_t stack[(integerRegisters + stackArguments - used) * sizeof(uint64_t)] = {};
	size_t offset = 0, integer = 0;
	for (size_t i = 0; i < args.size(); ++i) {
		const auto type = nir::typeOf(m_.paramType(signature, static_cast<uint32_t>(i)));
		if (isFloat(type) || integer++ < used) {
			continue;
		}
		const size_t size = (semantics::widthOf(type) + 7) / 8;
		offset = (offset + size - 1) / size * size;
		std::memcpy(stack + offset, &n[integer - 1], size);
		offset += size;
	}
	std::memcpy(&n[used], stack, sizeof(stack));
#endif
#ifdef __EMSCRIPTEN__
	// WebAssembly checks the type of a function that is called through its address: the tests that run there call
	// functions of two 64-bit integers.
	const auto is64Bits = [](TypeId t) {
		return t == TypeId::I64 || t == TypeId::Ptr;
	};
	if (args.size() != 2 || !is64Bits(nir::typeOf(m_.paramType(signature, 0))) ||
	    !is64Bits(nir::typeOf(m_.paramType(signature, 1)))) {
		throw std::runtime_error("the evaluator cannot call a native of this type in WebAssembly");
	}
	if (nir::typeOf(signature.result) == TypeId::Void) {
		reinterpret_cast<void (*)(uint64_t, uint64_t)>(const_cast<void*>(fn))(n[0], n[1]);
		return 0;
	}
	if (!is64Bits(nir::typeOf(signature.result))) {
		throw std::runtime_error("the evaluator cannot call a native of this type in WebAssembly");
	}
	return reinterpret_cast<uint64_t (*)(uint64_t, uint64_t)>(const_cast<void*>(fn))(n[0], n[1]);
#else
	const auto call = [&]<typename R>(std::type_identity<R>) {
		using I = uint64_t;
		using F = R (*)(I, I, I, I, I, I, double, double, double, double, double, double, double, double, I, I, I, I, I,
		                I, I, I);
		return reinterpret_cast<F>(const_cast<void*>(fn))(n[0], n[1], n[2], n[3], n[4], n[5], d[0], d[1], d[2], d[3],
		                                                  d[4], d[5], d[6], d[7], n[6], n[7], n[8], n[9], n[10], n[11],
		                                                  n[12], n[13]);
	};
	const auto result = nir::typeOf(signature.result);
	if (isFloat(result)) {
		return canon(std::bit_cast<uint64_t>(call(std::type_identity<double> {})), result);
	}
	const uint64_t r = call(std::type_identity<uint64_t> {});
	return result == TypeId::Void ? 0 : canon(r, result);
#endif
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

inline bool Evaluator::extensionOp(Frame& fr, uint32_t id, const Inst& inst) const {
	if (!extensions()) {
		return false;
	}
	if (fr.parts.empty()) {
		fr.parts.resize(fr.value.size());
	}
	ExtensionCall call {m_,
	                    inst,
	                    fr.type[id],
	                    [&](Ref r) { return get(fr, r); },
	                    [&](Ref r) { return isValueRef(r) ? fr.parts[r] : Parts {}; },
	                    [&](Ref r) { return typeOf(fr, r); }};
	if (!extensions()(call)) {
		return false;
	}
	fr.value[id] = call.result;
	fr.parts[id] = call.resultParts;
	return true;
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
		const uint64_t align = std::max<uint64_t>(a.align, 1);
		const auto& slot = fr.slots.emplace_back(a.size + align);
		fr.slotAddress.push_back((reinterpret_cast<uint64_t>(slot.data()) + align - 1) / align * align);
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
		if (!fr.parts.empty()) {
			std::vector<Parts> vectors(argc);
			for (uint32_t i = 0; i < argc; ++i) {
				vectors[i] = isValueRef(argList[i]) ? fr.parts[argList[i]] : Parts {};
			}
			for (uint32_t i = 0; i < argc; ++i) {
				fr.parts[tb.first + i] = vectors[i];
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
					fr.value[id] = cast(inst.flags & nir::CAST_KIND_MASK, A(), typeOf(fr, inst.a), type);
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
					fr.value[id] = fr.slotAddress[inst.a];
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
							fr.value[id] =
							    callNative(reinterpret_cast<const void*>(A()), callArgs, m_.signatures[inst.b]);
						} else {
							const auto& callee = m_.callees[inst.a];
							switch (static_cast<CalleeKind>(callee.kind)) {
							case CalleeKind::Internal:
								fr.value[id] = run(callee.target, callArgs);
								break;
							case CalleeKind::External:
								fr.value[id] =
								    callNative(reinterpret_cast<const void*>(m_.pointers[callee.target].address),
								               callArgs, m_.signatures[callee.signature]);
								break;
							case CalleeKind::Intrinsic:
								fr.value[id] = callNative(intrinsicOf(m_, callee)->fallback, callArgs,
								                          m_.signatures[callee.signature]);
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
					if (extensionOp(fr, id, inst)) {
						break;
					}
					throw std::runtime_error("the evaluator does not run opcode " + std::to_string(inst.op));
				}
			} catch (const ArithmeticError&) {
				// a checked division that throws unwinds like a call
				const bool checked =
				    (inst.op == static_cast<uint16_t>(Op::Div) || inst.op == static_cast<uint16_t>(Op::Rem)) &&
				    nir::isChecked(inst.flags);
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
