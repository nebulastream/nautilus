
#include "nautilus/compiler/backends/tbc/TBCVm.hpp"
#include "nautilus/common/FiberState.hpp"
#include "nautilus/compiler/backends/tbc/TBCHandlers.hpp"
#include <algorithm>
#include <cstring>
#include <dyncall.h>
#include <memory>

namespace nautilus::compiler::tbc {

VMContext& tlsContext() {
	if (auto* fiber = FiberState::current()) {
		if (fiber->interpreterContext == nullptr) {
			fiber->interpreterContext = std::make_shared<VMContext>();
		}
		return *static_cast<VMContext*>(fiber->interpreterContext.get());
	}
	static thread_local VMContext ctx;
	return ctx;
}

void throwStackOverflow() {
	throw RuntimeException("tbc: VM stack overflow (increase tbc.stackSizeKb)");
}

void growStack(VMContext& ctx, const TBCProgram& program) {
	constexpr size_t kDefaultStackSlots = 128 * 1024; // 1 MiB
	// a block of GPU threads is hundreds of fibers, each with a kernel's shallow call depth
	const size_t defaultSlots = FiberState::current() != nullptr ? kDefaultStackSlots / 16 : kDefaultStackSlots;
	const size_t wantSlots = std::max<size_t>(static_cast<size_t>(program.minStackSlots), defaultSlots);
	const bool idle = ctx.storage.empty() || ctx.sp == ctx.storage.data();
	if (idle && ctx.storage.size() < wantSlots) {
		ctx.storage.assign(wantSlots, 0);
		ctx.sp = ctx.storage.data();
		ctx.stackEnd = ctx.storage.data() + ctx.storage.size();
	}
}

namespace {
DCCallVM* tlsDyncallVM() {
	struct Holder {
		DCCallVM* vm = dcNewCallVM(4096);
		~Holder() {
			dcFree(vm);
		}
	};
	static thread_local Holder holder;
	return holder.vm;
}
} // namespace

// The direct call relies on the C calling conventions of System V x86-64 and AAPCS64 (Linux and Apple): integers and
// floats are assigned to their registers independently of each other, a callee ignores argument registers and stack
// slots it has no parameter for, and the caller extends narrow integers to 32 bits.
#if (defined(__x86_64__) || defined(__aarch64__)) && !defined(_WIN32)
#define TBC_DIRECT_NATIVE_CALLS 1
#endif

#ifdef TBC_DIRECT_NATIVE_CALLS
namespace {
#if defined(__aarch64__)
constexpr size_t kIntegerRegisters = 8;
#else
constexpr size_t kIntegerRegisters = 6;
#endif
constexpr size_t kFloatRegisters = 8;
#if defined(__APPLE__)
constexpr size_t kStackSlots = 0; // stack arguments are packed by their size
#else
constexpr size_t kStackSlots = 8;
#endif

uint64_t maskOf(Type type) {
	switch (type) {
	case Type::b:
	case Type::i8:
	case Type::ui8:
		return 0xFF;
	case Type::i16:
	case Type::ui16:
		return 0xFFFF;
	case Type::i32:
	case Type::ui32:
	case Type::f32:
		return 0xFFFFFFFF;
	default:
		return ~uint64_t {0};
	}
}

/// An argument slot as the caller has to pass it: extended to 32 bits if it is narrower.
uint64_t argumentBits(Type type, uint64_t slot) {
	switch (type) {
	case Type::i8:
		return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int8_t>(slot)));
	case Type::i16:
		return static_cast<uint32_t>(static_cast<int32_t>(static_cast<int16_t>(slot)));
	default:
		return slot & maskOf(type);
	}
}

struct NativeArguments {
	uint64_t integers[kIntegerRegisters] = {};
	double floats[kFloatRegisters] = {};
	uint64_t stack[kStackSlots + 1] = {};
	bool onStack = false;
};

template <class R>
NAUTILUS_NO_SANITIZE_FUNCTION R callWithRegisters(void* target, const NativeArguments& a) {
	using V = uint64_t;
	using D = double;
	const auto& i = a.integers;
	const auto& d = a.floats;
#if defined(__aarch64__)
	if constexpr (kStackSlots != 0) {
		if (a.onStack) {
			const auto& s = a.stack;
			return reinterpret_cast<R (*)(V, V, V, V, V, V, V, V, D, D, D, D, D, D, D, D, V, V, V, V, V, V, V, V)>(
			    target)(i[0], i[1], i[2], i[3], i[4], i[5], i[6], i[7], d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7],
			            s[0], s[1], s[2], s[3], s[4], s[5], s[6], s[7]);
		}
	}
	return reinterpret_cast<R (*)(V, V, V, V, V, V, V, V, D, D, D, D, D, D, D, D)>(target)(
	    i[0], i[1], i[2], i[3], i[4], i[5], i[6], i[7], d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]);
#else
	if constexpr (kStackSlots != 0) {
		if (a.onStack) {
			const auto& s = a.stack;
			return reinterpret_cast<R (*)(V, V, V, V, V, V, D, D, D, D, D, D, D, D, V, V, V, V, V, V, V, V)>(target)(
			    i[0], i[1], i[2], i[3], i[4], i[5], d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7], s[0], s[1], s[2],
			    s[3], s[4], s[5], s[6], s[7]);
		}
	}
	return reinterpret_cast<R (*)(V, V, V, V, V, V, D, D, D, D, D, D, D, D)>(target)(
	    i[0], i[1], i[2], i[3], i[4], i[5], d[0], d[1], d[2], d[3], d[4], d[5], d[6], d[7]);
#endif
}

void directCall(const CallSite& site, void* target, uint64_t* fp, uint16_t dstReg) {
	NativeArguments args;
	size_t integers = 0, floats = 0, stack = 0;
	for (size_t k = 0; k < site.argRegs.size(); ++k) {
		const Type type = site.argTypes[k];
		const uint64_t slot = fp[site.argRegs[k]];
		if (isFloat(type)) {
			if (floats < kFloatRegisters) {
				std::memcpy(&args.floats[floats++], &slot, sizeof(slot));
				continue;
			}
		} else if (integers < kIntegerRegisters) {
			args.integers[integers++] = argumentBits(type, slot);
			continue;
		}
		args.stack[stack++] = isFloat(type) ? slot : argumentBits(type, slot);
	}
	args.onStack = stack != 0;
	uint64_t raw;
	if (isFloat(site.returnType)) {
		const double result = callWithRegisters<double>(target, args);
		std::memcpy(&raw, &result, sizeof(raw));
	} else {
		raw = callWithRegisters<uint64_t>(target, args);
	}
	if (dstReg != kNoReg && site.returnType != Type::v) {
		raw &= site.resultMask;
		fp[dstReg] = site.returnType == Type::b ? static_cast<uint64_t>(raw != 0) : raw;
	}
}
} // namespace
#endif

void classifyCallSite(CallSite& site) {
#ifdef TBC_DIRECT_NATIVE_CALLS
	bool wideIntegers = !isFloat(site.returnType) && site.returnType != Type::b;
	size_t integers = 0, floats = 0;
	for (const auto type : site.argTypes) {
		if (type == Type::v) {
			return;
		}
		if (isFloat(type)) {
			++floats;
		} else {
			++integers;
		}
		wideIntegers = wideIntegers && (type == Type::i32 || type == Type::ui32 || type == Type::i64 ||
		                                type == Type::ui64 || type == Type::ptr);
	}
	const size_t stack = (integers > kIntegerRegisters ? integers - kIntegerRegisters : 0) +
	                     (floats > kFloatRegisters ? floats - kFloatRegisters : 0);
	if (stack > kStackSlots || site.argRegs.size() != site.argTypes.size()) {
		return;
	}
	site.resultMask = maskOf(site.returnType);
	if (wideIntegers && integers <= site.integerRegs.size()) {
		site.native = NativeCall::Integers;
		std::copy(site.argRegs.begin(), site.argRegs.end(), site.integerRegs.begin());
	} else {
		site.native = NativeCall::Registers;
	}
#else
	static_cast<void>(site);
#endif
}

void doExtCall(const CallSite& site, void* target, uint64_t* fp, uint16_t dstReg) {
#ifdef TBC_DIRECT_NATIVE_CALLS
	if (site.native != NativeCall::Dynamic) {
		directCall(site, target, fp, dstReg);
		return;
	}
#endif
	DCCallVM* vm = tlsDyncallVM();
	dcReset(vm);
#if defined(__APPLE__) && defined(__aarch64__)
	size_t integerArgs = 0; // the integer and pointer arguments so far: the first 8 are in registers
#endif
	for (size_t i = 0; i < site.argRegs.size(); ++i) {
		const uint16_t r = site.argRegs[i];
#if defined(__APPLE__) && defined(__aarch64__)
		const bool inRegister = integerArgs < 8;
		integerArgs += site.argTypes[i] != Type::f32 && site.argTypes[i] != Type::f64;
#else
		constexpr bool inRegister = true;
#endif
		switch (site.argTypes[i]) {
		case Type::b:
			// dyncall's bool is an int, which takes four bytes of a packed stack instead of one
			if (inRegister) {
				dcArgBool(vm, readReg<bool>(fp, r));
			} else {
				dcArgChar(vm, readReg<bool>(fp, r) ? 1 : 0);
			}
			break;
		case Type::i8:
			dcArgChar(vm, readReg<int8_t>(fp, r));
			break;
		case Type::i16:
			dcArgShort(vm, readReg<int16_t>(fp, r));
			break;
		// dyncall widens DCchar/DCshort arguments with sign extension, so a
		// uint8_t 255 would reach the callee as -1. Where every argument takes
		// a full register or 8-byte stack slot, passing the zero-extended value
		// as an int is the same call. Apple arm64 packs stack arguments by
		// size, so those keep the narrow form; the callee reads only their own
		// bytes. In a register it relies on the extension by the caller.
		case Type::ui8:
			if (inRegister) {
				dcArgInt(vm, static_cast<DCint>(readReg<uint8_t>(fp, r)));
			} else {
				dcArgChar(vm, static_cast<DCchar>(readReg<uint8_t>(fp, r)));
			}
			break;
		case Type::ui16:
			if (inRegister) {
				dcArgInt(vm, static_cast<DCint>(readReg<uint16_t>(fp, r)));
			} else {
				dcArgShort(vm, static_cast<DCshort>(readReg<uint16_t>(fp, r)));
			}
			break;
		case Type::i32:
		case Type::ui32:
			dcArgInt(vm, readReg<int32_t>(fp, r));
			break;
		case Type::i64:
		case Type::ui64:
			dcArgLongLong(vm, readReg<int64_t>(fp, r));
			break;
		case Type::f32:
			dcArgFloat(vm, readReg<float>(fp, r));
			break;
		case Type::f64:
			dcArgDouble(vm, readReg<double>(fp, r));
			break;
		case Type::ptr:
			dcArgPointer(vm, reinterpret_cast<void*>(fp[r]));
			break;
		default:
			throw RuntimeException("tbc: unsupported external call argument type");
		}
	}
	switch (site.returnType) {
	case Type::v:
		dcCallVoid(vm, target);
		return;
	case Type::b:
		// Mask to the low byte: callees are only required to set the low byte
		// of a bool return register (the native entry points zero-extend bools).
		writeReg<bool>(fp, dstReg, (dcCallBool(vm, target) & 0xFF) != 0);
		return;
	case Type::i8:
		writeReg<int8_t>(fp, dstReg, dcCallChar(vm, target));
		return;
	case Type::ui8:
		writeReg<uint8_t>(fp, dstReg, static_cast<uint8_t>(dcCallChar(vm, target)));
		return;
	case Type::i16:
		writeReg<int16_t>(fp, dstReg, dcCallShort(vm, target));
		return;
	case Type::ui16:
		writeReg<uint16_t>(fp, dstReg, static_cast<uint16_t>(dcCallShort(vm, target)));
		return;
	case Type::i32:
		writeReg<int32_t>(fp, dstReg, dcCallInt(vm, target));
		return;
	case Type::ui32:
		writeReg<uint32_t>(fp, dstReg, static_cast<uint32_t>(dcCallInt(vm, target)));
		return;
	case Type::i64:
		writeReg<int64_t>(fp, dstReg, dcCallLongLong(vm, target));
		return;
	case Type::ui64:
		writeReg<uint64_t>(fp, dstReg, static_cast<uint64_t>(dcCallLongLong(vm, target)));
		return;
	case Type::f32:
		writeReg<float>(fp, dstReg, dcCallFloat(vm, target));
		return;
	case Type::f64:
		writeReg<double>(fp, dstReg, dcCallDouble(vm, target));
		return;
	case Type::ptr:
		writeReg<uint64_t>(fp, dstReg, reinterpret_cast<uint64_t>(dcCallPointer(vm, target)));
		return;
	}
	throw RuntimeException("tbc: unsupported external call return type");
}

void doIndirectCall(const Instr& inst, uint64_t* fp, VMContext* ctx) {
	const CallSite& site = ctx->prog->callsites[inst.c];
	doExtCall(site, reinterpret_cast<void*>(fp[inst.b]), fp, inst.a);
}

} // namespace nautilus::compiler::tbc
