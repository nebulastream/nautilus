
#include "nautilus/compiler/backends/tbc/TBCInterpreter.hpp"
#include "nautilus/common/PendingException.hpp"
#include "nautilus/compiler/backends/tbc/TBCHandlers.hpp"
#include "nautilus/compiler/backends/tbc/TBCVm.hpp"
#include "nautilus/config.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#ifdef ENABLE_TBC_JIT
#include "nautilus/compiler/backends/tbc/jit/TBCJit.hpp"
#endif
#include <algorithm>
#include <vector>

// Dispatch capability detection. The tail-call skin needs Clang's guaranteed
// [[clang::musttail]]; the computed-goto skin needs the GNU labels-as-values
// extension (GCC and Clang). The switch skin always exists as the portable
// fallback (e.g. MSVC).
#if defined(__clang__) && defined(__has_cpp_attribute)
#if __has_cpp_attribute(clang::musttail)
#define TBC_HAS_MUSTTAIL 1
#endif
#endif
#if defined(__GNUC__) || defined(__clang__)
#define TBC_HAS_COMPUTED_GOTO 1
#endif

namespace nautilus::compiler::tbc {

namespace {

/// The single instruction an entry frame "returns" to; its handler terminates
/// the dispatch loop and yields the entry result slot.
constexpr Instr kHalt {opIndex(Op::HALT), 0, 0, 0};

/// Control transfer produced by call/return helpers, applied by each skin.
struct Transfer {
	const Instr* ip;
	uint64_t* fp;
};

inline Transfer doReturn(const Instr& inst, uint64_t* fp, VMContext* ctx) {
	uint64_t* base = fp - 3;
	auto* callerFp = reinterpret_cast<uint64_t*>(base[0]);
	const auto* returnIp = reinterpret_cast<const Instr*>(base[1]);
	const uint64_t dst = base[2];
	if (dst != ~uint64_t {0}) {
		callerFp[dst] = inst.a == kNoReg ? 0 : fp[inst.a];
	}
	ctx->sp = base;
	return {returnIp, callerFp};
}

inline Transfer enterFunction(const TBCFunction& fn, const CallSite& site, const Instr* ip, uint64_t* fp,
                              VMContext* ctx, uint16_t dstReg) {
	uint64_t* newFp = pushFrame(ctx, fn, fp, ip + 1, dstReg);
	const uint16_t* from = site.argRegs.data();
	const uint16_t* to = fn.argRegs.data();
	for (const uint16_t* end = from + site.argRegs.size(); from != end; ++from, ++to) {
		newFp[*to] = fp[*from];
	}
	return {fn.code.data(), newFp};
}

inline Transfer doCall(const Instr& inst, const Instr* ip, uint64_t* fp, VMContext* ctx) {
	const TBCProgram& prog = *ctx->prog;
	return enterFunction(prog.functions[inst.b], prog.callsites[inst.c], ip, fp, ctx, inst.a);
}

// The handler of an opcode list entry is parenthesized; this strips the parentheses where a type is needed.
#define TBC_UNPAREN(...) __VA_ARGS__

/// DIVC / MODC: divides and returns the next instruction, or the one of the cold path if the division has no result.
template <class O>
inline const Instr* divideChecked(const Instr* ip, uint64_t* fp) {
	using T = typename O::type;
	const T l = readReg<T>(fp, ip->b), r = readReg<T>(fp, ip->c);
	if (divisionFails(l, r)) [[unlikely]] {
		return ip + packedOffsetLoHi(ip[1]);
	}
	writeReg<T>(fp, ip->a, O::apply(l, r));
	return ip + 2;
}

/// CALLN_<N>: a call of a native function whose arguments are N integers or pointers.
template <int N>
inline void doNativeCall(const Instr& inst, uint64_t* fp, VMContext* ctx) {
	const CallSite& site = ctx->sites[inst.b];
	const uint64_t result = callWithIntegers<N>(site, fp);
	if (inst.a != kNoReg) {
		fp[inst.a] = result & site.resultMask;
	}
}

// ── Skin 1: portable for(;;) switch ─────────────────────────────────────────

uint64_t runSwitch(const Instr* ip, uint64_t* fp, VMContext* ctx) {
	for (;;) {
		const Instr& inst = *ip;
		switch (static_cast<Op>(inst.op)) {
#define TBC_CASE(name, fn)                                                                                             \
	case Op::name:                                                                                                     \
		(fn)(inst, fp);                                                                                                \
		++ip;                                                                                                          \
		break;
			TBC_VALUE_OPCODE_LIST(TBC_CASE)
#undef TBC_CASE
		case Op::SELECT:
			opSelect(ip, fp);
			ip += 2;
			break;
		case Op::MOV2:
			opMov2(ip, fp);
			ip += 2;
			break;
		case Op::JMP:
			ip += packedOffset(inst);
			break;
		case Op::CJMP:
			ip = readReg<bool>(fp, inst.a) ? ip + packedOffset(inst) : ip + 1;
			break;
		case Op::CJMPN:
			ip = !readReg<bool>(fp, inst.a) ? ip + packedOffset(inst) : ip + 1;
			break;
#define TBC_CASE_F(name, ctype, cmp)                                                                                   \
	case Op::name:                                                                                                     \
		ip +=                                                                                                          \
		    cmp(readReg<ctype>(fp, inst.a), readReg<ctype>(fp, inst.b)) ? packedOffsetLoHi(ip[1]) : elseOffset(ip[1]); \
		break;
			TBC_CJMP_FUSED_LIST(TBC_CASE_F)
#undef TBC_CASE_F
#define TBC_CASE_S(name, ctype, cmp)                                                                                   \
	case Op::name:                                                                                                     \
		fp[inst.a] = cmp(readReg<ctype>(fp, inst.b), readReg<ctype>(fp, inst.c)) ? fp[ip[1].a] : fp[ip[1].b];          \
		ip += 2;                                                                                                       \
		break;
			TBC_SELECT_FUSED_LIST(TBC_CASE_S)
#undef TBC_CASE_S
#define TBC_CASE_L(name, ctype, cmp)                                                                                   \
	case Op::name:                                                                                                     \
		ip +=                                                                                                          \
		    cmp(stepCounter<ctype>(ip, fp), readReg<ctype>(fp, inst.b)) ? packedOffsetLoHi(ip[1]) : elseOffset(ip[1]); \
		break;
			TBC_LOOP_LIST(TBC_CASE_L)
#undef TBC_CASE_L
#define TBC_CASE_D(name, fn)                                                                                           \
	case Op::name:                                                                                                     \
		ip = divideChecked<TBC_UNPAREN fn>(ip, fp);                                                                    \
		break;
			TBC_DIV_CHECKED_LIST(TBC_CASE_D)
#undef TBC_CASE_D
#define TBC_CASE_N(name, argc)                                                                                         \
	case Op::name:                                                                                                     \
		doNativeCall<argc>(inst, fp, ctx);                                                                             \
		++ip;                                                                                                          \
		break;
			TBC_CALL_NATIVE_LIST(TBC_CASE_N)
#undef TBC_CASE_N
		case Op::RET: {
			const auto t = doReturn(inst, fp, ctx);
			ip = t.ip;
			fp = t.fp;
			break;
		}
		case Op::CALL: {
			const auto t = doCall(inst, ip, fp, ctx);
			ip = t.ip;
			fp = t.fp;
			break;
		}
		case Op::CALL_EXT: {
			const CallSite& site = ctx->prog->callsites[inst.b];
			doExtCall(site, site.target, fp, inst.a);
			++ip;
			break;
		}
		case Op::CALL_IND:
			doIndirectCall(inst, fp, ctx);
			++ip;
			break;
		case Op::CHECK_PENDING:
			ip = exceptionPending() ? ip + packedOffset(inst) : ip + 1;
			break;
		case Op::HALT:
			return fp[0];
		default:
			throw RuntimeException("tbc: invalid opcode in instruction stream");
		}
	}
}

// ── Skin 2: token-threaded computed goto (GCC / Clang) ──────────────────────

#ifdef TBC_HAS_COMPUTED_GOTO
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wpedantic"
#ifdef __clang__
#pragma clang diagnostic ignored "-Wgnu-label-as-value"
#endif
uint64_t runGoto(const Instr* ip, uint64_t* fp, VMContext* ctx) {
	static const void* const labels[] = {
#define TBC_LADDR_V(name, fn) &&L_##name,
	    TBC_VALUE_OPCODE_LIST(TBC_LADDR_V)
#undef TBC_LADDR_V
#define TBC_LADDR_C(name) &&L_##name,
	            TBC_CONTROL_SIMPLE_LIST(TBC_LADDR_C)
#undef TBC_LADDR_C
#define TBC_LADDR_N(name, argc) &&L_##name,
	                TBC_CALL_NATIVE_LIST(TBC_LADDR_N)
#undef TBC_LADDR_N
	        && L_SELECT,
	    &&L_MOV2,
#define TBC_LADDR_F(name, ctype, cmp) &&L_##name,
	    TBC_CJMP_FUSED_LIST(TBC_LADDR_F) TBC_SELECT_FUSED_LIST(TBC_LADDR_F) TBC_LOOP_LIST(TBC_LADDR_F)
#undef TBC_LADDR_F
#define TBC_LADDR_V(name, fn) &&L_##name,
	        TBC_DIV_CHECKED_LIST(TBC_LADDR_V)
#undef TBC_LADDR_V
	};
	static_assert(sizeof(labels) / sizeof(labels[0]) == kOpCount);

#define TBC_NEXT() goto* labels[ip->op]
	TBC_NEXT();

#define TBC_LBL(name, fn)                                                                                              \
	L_##name : {                                                                                                       \
		(fn)(*ip, fp);                                                                                                 \
		++ip;                                                                                                          \
		TBC_NEXT();                                                                                                    \
	}
	TBC_VALUE_OPCODE_LIST(TBC_LBL)
#undef TBC_LBL

L_SELECT: {
	opSelect(ip, fp);
	ip += 2;
	TBC_NEXT();
}
L_MOV2: {
	opMov2(ip, fp);
	ip += 2;
	TBC_NEXT();
}
L_JMP: {
	ip += packedOffset(*ip);
	TBC_NEXT();
}
L_CJMP: {
	ip = readReg<bool>(fp, ip->a) ? ip + packedOffset(*ip) : ip + 1;
	TBC_NEXT();
}
L_CJMPN: {
	ip = !readReg<bool>(fp, ip->a) ? ip + packedOffset(*ip) : ip + 1;
	TBC_NEXT();
}
#define TBC_LBL_F(name, ctype, cmp)                                                                                    \
	L_##name : {                                                                                                       \
		ip += cmp(readReg<ctype>(fp, ip->a), readReg<ctype>(fp, ip->b)) ? packedOffsetLoHi(ip[1]) : elseOffset(ip[1]); \
		TBC_NEXT();                                                                                                    \
	}
	TBC_CJMP_FUSED_LIST(TBC_LBL_F)
#undef TBC_LBL_F
#define TBC_LBL_S(name, ctype, cmp)                                                                                    \
	L_##name : {                                                                                                       \
		fp[ip->a] = cmp(readReg<ctype>(fp, ip->b), readReg<ctype>(fp, ip->c)) ? fp[ip[1].a] : fp[ip[1].b];             \
		ip += 2;                                                                                                       \
		TBC_NEXT();                                                                                                    \
	}
	TBC_SELECT_FUSED_LIST(TBC_LBL_S)
#undef TBC_LBL_S
#define TBC_LBL_L(name, ctype, cmp)                                                                                    \
	L_##name : {                                                                                                       \
		ip +=                                                                                                          \
		    cmp(stepCounter<ctype>(ip, fp), readReg<ctype>(fp, ip->b)) ? packedOffsetLoHi(ip[1]) : elseOffset(ip[1]);  \
		TBC_NEXT();                                                                                                    \
	}
	TBC_LOOP_LIST(TBC_LBL_L)
#undef TBC_LBL_L
#define TBC_LBL_D(name, fn)                                                                                            \
	L_##name : {                                                                                                       \
		ip = divideChecked<TBC_UNPAREN fn>(ip, fp);                                                                    \
		TBC_NEXT();                                                                                                    \
	}
	TBC_DIV_CHECKED_LIST(TBC_LBL_D)
#undef TBC_LBL_D
#define TBC_LBL_N(name, argc)                                                                                          \
	L_##name : {                                                                                                       \
		doNativeCall<argc>(*ip, fp, ctx);                                                                              \
		++ip;                                                                                                          \
		TBC_NEXT();                                                                                                    \
	}
	TBC_CALL_NATIVE_LIST(TBC_LBL_N)
#undef TBC_LBL_N
L_RET: {
	const auto t = doReturn(*ip, fp, ctx);
	ip = t.ip;
	fp = t.fp;
	TBC_NEXT();
}
L_CALL: {
	const auto t = doCall(*ip, ip, fp, ctx);
	ip = t.ip;
	fp = t.fp;
	TBC_NEXT();
}
L_CALL_EXT: {
	const CallSite& site = ctx->prog->callsites[ip->b];
	doExtCall(site, site.target, fp, ip->a);
	++ip;
	TBC_NEXT();
}
L_CALL_IND: {
	doIndirectCall(*ip, fp, ctx);
	++ip;
	TBC_NEXT();
}
L_CHECK_PENDING: {
	ip = exceptionPending() ? ip + packedOffset(*ip) : ip + 1;
	TBC_NEXT();
}
L_HALT:
	return fp[0];
L_TRAP:
	throw RuntimeException("tbc: invalid opcode in instruction stream");
#undef TBC_NEXT
}
#pragma GCC diagnostic pop
#endif // TBC_HAS_COMPUTED_GOTO

// ── Skin 3: tail-call threading (Clang musttail) ────────────────────────────
//
// Every opcode gets its own handler function; (ip, fp, ctx) stay pinned in
// argument registers across the whole execution, and each handler ends in a
// guaranteed tail call through the dispatch table — one indirect branch per
// instruction with a distinct, BTB-friendly branch site per opcode.

#ifdef TBC_HAS_MUSTTAIL
// preserve_none (Clang 19+, x86-64/AArch64) makes every general register
// caller-saved, which is exactly what a chain of mutually tail-calling
// handlers wants (CPython's 3.14 tail-call interpreter measured additional
// wins from it on top of musttail alone). It must be applied consistently to
// both the dispatch-table's function-pointer type and every handler stored
// in it -- a mismatch between a function's actual calling convention and the
// type used to call it through the table is undefined behavior.
//
// AddressSanitizer's stack instrumentation forces dynamic stack realignment,
// which the backend cannot combine with preserve_none (LLVM issue #95928,
// still open as of Clang 21: "Stack realignment in presence of dynamic
// allocas is not supported with this calling convention"), so the attribute
// must stay off under ASan builds.
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TBC_ASAN_ENABLED 1
#endif
#endif
#if !defined(TBC_ASAN_ENABLED) && defined(__SANITIZE_ADDRESS__)
#define TBC_ASAN_ENABLED 1
#endif

#if defined(__has_attribute) && __has_attribute(preserve_none) && !defined(TBC_ASAN_ENABLED)
#define TBC_PRESERVE_NONE __attribute__((preserve_none))
#else
#define TBC_PRESERVE_NONE
#endif

struct DispatchEntry;
using Handler = uint64_t(TBC_PRESERVE_NONE*)(const Instr*, uint64_t*, VMContext*, const DispatchEntry*);
// The address of the table is an argument like the others: position-independent code would compute it in every handler.
struct DispatchEntry {
	Handler handler;
};
extern const DispatchEntry kDispatchTable[kOpCount];

#define TBC_TAIL_NEXT() [[clang::musttail]] return table[ip->op].handler(ip, fp, ctx, table)

#define TBC_TH(name, fn)                                                                                               \
	static uint64_t TBC_PRESERVE_NONE th_##name(const Instr* ip, uint64_t* fp, VMContext* ctx,                         \
	                                            const DispatchEntry* table) {                                          \
		(fn)(*ip, fp);                                                                                                 \
		++ip;                                                                                                          \
		TBC_TAIL_NEXT();                                                                                               \
	}
TBC_VALUE_OPCODE_LIST(TBC_TH)
#undef TBC_TH

static uint64_t TBC_PRESERVE_NONE th_SELECT(const Instr* ip, uint64_t* fp, VMContext* ctx, const DispatchEntry* table) {
	opSelect(ip, fp);
	ip += 2;
	TBC_TAIL_NEXT();
}
static uint64_t TBC_PRESERVE_NONE th_MOV2(const Instr* ip, uint64_t* fp, VMContext* ctx, const DispatchEntry* table) {
	opMov2(ip, fp);
	ip += 2;
	TBC_TAIL_NEXT();
}
static uint64_t TBC_PRESERVE_NONE th_JMP(const Instr* ip, uint64_t* fp, VMContext* ctx, const DispatchEntry* table) {
	ip += packedOffset(*ip);
	TBC_TAIL_NEXT();
}
// The two sides of a branch dispatch on their own, so that each has its own indirect jump.
static uint64_t TBC_PRESERVE_NONE th_CJMP(const Instr* ip, uint64_t* fp, VMContext* ctx, const DispatchEntry* table) {
	if (readReg<bool>(fp, ip->a)) {
		ip += packedOffset(*ip);
		TBC_TAIL_NEXT();
	}
	++ip;
	TBC_TAIL_NEXT();
}
static uint64_t TBC_PRESERVE_NONE th_CJMPN(const Instr* ip, uint64_t* fp, VMContext* ctx, const DispatchEntry* table) {
	if (!readReg<bool>(fp, ip->a)) {
		ip += packedOffset(*ip);
		TBC_TAIL_NEXT();
	}
	++ip;
	TBC_TAIL_NEXT();
}
static uint64_t TBC_PRESERVE_NONE th_RET(const Instr* ip, uint64_t* fp, VMContext* ctx, const DispatchEntry* table) {
	const auto t = doReturn(*ip, fp, ctx);
	ip = t.ip;
	fp = t.fp;
	TBC_TAIL_NEXT();
}
static uint64_t TBC_PRESERVE_NONE th_CALL(const Instr* ip, uint64_t* fp, VMContext* ctx, const DispatchEntry* table) {
	const auto t = doCall(*ip, ip, fp, ctx);
	ip = t.ip;
	fp = t.fp;
	TBC_TAIL_NEXT();
}
static uint64_t TBC_PRESERVE_NONE th_CALL_EXT(const Instr* ip, uint64_t* fp, VMContext* ctx,
                                              const DispatchEntry* table) {
	const CallSite& site = ctx->prog->callsites[ip->b];
	doExtCall(site, site.target, fp, ip->a);
	++ip;
	TBC_TAIL_NEXT();
}
static uint64_t TBC_PRESERVE_NONE th_CALL_IND(const Instr* ip, uint64_t* fp, VMContext* ctx,
                                              const DispatchEntry* table) {
	doIndirectCall(*ip, fp, ctx);
	++ip;
	TBC_TAIL_NEXT();
}
static uint64_t TBC_PRESERVE_NONE th_CHECK_PENDING(const Instr* ip, uint64_t* fp, VMContext* ctx,
                                                   const DispatchEntry* table) {
	ip = exceptionPending() ? ip + packedOffset(*ip) : ip + 1;
	TBC_TAIL_NEXT();
}
static uint64_t TBC_PRESERVE_NONE th_HALT(const Instr*, uint64_t* fp, VMContext*, const DispatchEntry*) {
	return fp[0];
}
static uint64_t TBC_PRESERVE_NONE th_TRAP(const Instr*, uint64_t*, VMContext*, const DispatchEntry*) {
	throw RuntimeException("tbc: invalid opcode in instruction stream");
}
#define TBC_TH_F(name, ctype, cmp)                                                                                     \
	static uint64_t TBC_PRESERVE_NONE th_##name(const Instr* ip, uint64_t* fp, VMContext* ctx,                         \
	                                            const DispatchEntry* table) {                                          \
		if (cmp(readReg<ctype>(fp, ip->a), readReg<ctype>(fp, ip->b))) {                                               \
			ip += packedOffsetLoHi(ip[1]);                                                                             \
			TBC_TAIL_NEXT();                                                                                           \
		}                                                                                                              \
		ip += elseOffset(ip[1]);                                                                                       \
		TBC_TAIL_NEXT();                                                                                               \
	}
TBC_CJMP_FUSED_LIST(TBC_TH_F)
#undef TBC_TH_F
#define TBC_TH_S(name, ctype, cmp)                                                                                     \
	static uint64_t TBC_PRESERVE_NONE th_##name(const Instr* ip, uint64_t* fp, VMContext* ctx,                         \
	                                            const DispatchEntry* table) {                                          \
		fp[ip->a] = cmp(readReg<ctype>(fp, ip->b), readReg<ctype>(fp, ip->c)) ? fp[ip[1].a] : fp[ip[1].b];             \
		ip += 2;                                                                                                       \
		TBC_TAIL_NEXT();                                                                                               \
	}
TBC_SELECT_FUSED_LIST(TBC_TH_S)
#undef TBC_TH_S
#define TBC_TH_L(name, ctype, cmp)                                                                                     \
	static uint64_t TBC_PRESERVE_NONE th_##name(const Instr* ip, uint64_t* fp, VMContext* ctx,                         \
	                                            const DispatchEntry* table) {                                          \
		if (cmp(stepCounter<ctype>(ip, fp), readReg<ctype>(fp, ip->b))) [[likely]] {                                   \
			ip += packedOffsetLoHi(ip[1]);                                                                             \
			TBC_TAIL_NEXT();                                                                                           \
		}                                                                                                              \
		ip += elseOffset(ip[1]);                                                                                       \
		TBC_TAIL_NEXT();                                                                                               \
	}
TBC_LOOP_LIST(TBC_TH_L)
#undef TBC_TH_L
#define TBC_TH_D(name, fn)                                                                                             \
	static uint64_t TBC_PRESERVE_NONE th_##name(const Instr* ip, uint64_t* fp, VMContext* ctx,                         \
	                                            const DispatchEntry* table) {                                          \
		ip = divideChecked<TBC_UNPAREN fn>(ip, fp);                                                                    \
		TBC_TAIL_NEXT();                                                                                               \
	}
TBC_DIV_CHECKED_LIST(TBC_TH_D)
#undef TBC_TH_D
#define TBC_TH_N(name, argc)                                                                                           \
	static uint64_t TBC_PRESERVE_NONE th_##name(const Instr* ip, uint64_t* fp, VMContext* ctx,                         \
	                                            const DispatchEntry* table) {                                          \
		doNativeCall<argc>(*ip, fp, ctx);                                                                              \
		++ip;                                                                                                          \
		TBC_TAIL_NEXT();                                                                                               \
	}
TBC_CALL_NATIVE_LIST(TBC_TH_N)
#undef TBC_TH_N
#undef TBC_TAIL_NEXT

const DispatchEntry kDispatchTable[kOpCount] = {
#define TBC_TADDR_V(name, fn) {th_##name},
    TBC_VALUE_OPCODE_LIST(TBC_TADDR_V)
#undef TBC_TADDR_V
#define TBC_TADDR_C(name) {th_##name},
        TBC_CONTROL_SIMPLE_LIST(TBC_TADDR_C)
#undef TBC_TADDR_C
#define TBC_TADDR_N(name, argc) {th_##name},
            TBC_CALL_NATIVE_LIST(TBC_TADDR_N)
#undef TBC_TADDR_N
                {th_SELECT},
    {th_MOV2},
#define TBC_TADDR_F(name, ctype, cmp) {th_##name},
    TBC_CJMP_FUSED_LIST(TBC_TADDR_F) TBC_SELECT_FUSED_LIST(TBC_TADDR_F) TBC_LOOP_LIST(TBC_TADDR_F)
#undef TBC_TADDR_F
#define TBC_TADDR_V(name, fn) {th_##name},
        TBC_DIV_CHECKED_LIST(TBC_TADDR_V)
#undef TBC_TADDR_V
};

uint64_t runTailcall(const Instr* ip, uint64_t* fp, VMContext* ctx) {
	return kDispatchTable[ip->op].handler(ip, fp, ctx, kDispatchTable);
}
#undef TBC_PRESERVE_NONE
#undef TBC_ASAN_ENABLED
#endif // TBC_HAS_MUSTTAIL

} // namespace

DispatchMode bestAvailableDispatchMode() {
#if defined(TBC_HAS_MUSTTAIL)
	return DispatchMode::Tailcall;
#elif defined(TBC_HAS_COMPUTED_GOTO)
	return DispatchMode::Goto;
#else
	return DispatchMode::Switch;
#endif
}

DispatchMode clampDispatchMode(DispatchMode requested) {
	const auto best = bestAvailableDispatchMode();
	// Modes are ordered strongest-first in the enum; a request the build
	// cannot execute silently degrades to the best available.
	return static_cast<uint8_t>(requested) < static_cast<uint8_t>(best) ? best : requested;
}

uint64_t invoke(const TBCProgram& program, uint32_t functionIndex, const uint64_t* args, size_t argCount) {
#ifdef ENABLE_TBC_JIT
	// A stitched program executes through its copy-and-patch code; every
	// caller (executable, trampolines) funnels through here, so this is the
	// single interp/jit dispatch point.
	if (program.jit != nullptr) {
		return jit::invokeJit(program, functionIndex, args, argCount);
	}
#endif
	auto& ctx = tlsContext();
	prepareStack(ctx, program);

	const TBCFunction& fn = program.functions[functionIndex];

	// Save/restore around the run so reentrant invocations (an external call
	// that calls back into another TBC executable) and exceptions leave the
	// context exactly as they found it.
	const ProgramScope scope(ctx, program);

	uint64_t resultSlot = 0;
	uint64_t* fp = pushFrame(&ctx, fn, &resultSlot, &kHalt, 0);
	const size_t argsToCopy = std::min(argCount, fn.argRegs.size());
	for (size_t i = 0; i < argsToCopy; ++i) {
		fp[fn.argRegs[i]] = args[i];
	}
	const Instr* ip = fn.code.data();

	switch (program.dispatch) {
#ifdef TBC_HAS_MUSTTAIL
	case DispatchMode::Tailcall:
		return runTailcall(ip, fp, &ctx);
#endif
#ifdef TBC_HAS_COMPUTED_GOTO
	case DispatchMode::Goto:
		return runGoto(ip, fp, &ctx);
#endif
	default:
		return runSwitch(ip, fp, &ctx);
	}
}

} // namespace nautilus::compiler::tbc
