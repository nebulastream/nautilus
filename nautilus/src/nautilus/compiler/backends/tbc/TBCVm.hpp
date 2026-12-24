#pragma once

#include "nautilus/Executable.hpp"
#include "nautilus/common/ExceptionTransport.hpp"
#include "nautilus/compiler/backends/tbc/TBCCode.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <cstring>
#include <exception>
#include <vector>

// Core VM state and frame handling shared by the interpreter dispatch skins
// (TBCInterpreter.cpp) and the copy-and-patch JIT helpers (jit/). Hoisted out
// of TBCInterpreter.cpp's anonymous namespace so stitched code's plain-ABI
// helpers can reuse the exact same frame logic.

namespace nautilus::compiler::tbc {

/// Per-thread VM state: one contiguous stack shared by all frames of all
/// nested invocations on this thread (reentrancy through external calls that
/// call back into TBC code just pushes further frames at `sp`).
struct VMContext {
	uint64_t* sp = nullptr;
	uint64_t* stackEnd = nullptr;
	const TBCProgram* prog = nullptr;
	const CallSite* sites = nullptr; // prog->callsites

	// Of stitched code: the thread's innermost exception frame, and what its entry stub saves for the unwind stub.
	ExceptionFrame** exceptionFrame = nullptr;
	void* nativeStack = nullptr;
	void* nativeReturn = nullptr;
	/// Where stitched code stops pushing frames: `stackEnd`, or less if the machine stack would overflow first.
	uint64_t* stitchedEnd = nullptr;

	std::vector<uint64_t> storage;
	/// Set by JIT helpers when an exception must not unwind through stitched
	/// frames (which carry no unwind info); rethrown by the entry shim.
	std::exception_ptr pendingException;
};

/// The context of the running stack of calls: the thread's, or the one of the fiber that runs on it (FiberState.hpp).
VMContext& tlsContext();

/// Makes `program` the running one and restores the context at the end, so that reentrant invocations (an external call
/// that calls back into another TBC executable) and exceptions leave it exactly as they found it.
class ProgramScope {
public:
	ProgramScope(VMContext& ctx, const TBCProgram& program)
	    : ctx_(ctx), prog_(ctx.prog), sites_(ctx.sites), sp_(ctx.sp) {
		ctx.prog = &program;
		ctx.sites = program.callsites.data();
	}
	~ProgramScope() {
		ctx_.prog = prog_;
		ctx_.sites = sites_;
		ctx_.sp = sp_;
	}
	ProgramScope(const ProgramScope&) = delete;
	ProgramScope& operator=(const ProgramScope&) = delete;

private:
	VMContext& ctx_;
	const TBCProgram* prog_;
	const CallSite* sites_;
	uint64_t* sp_;
};

/// Sizes (or grows) the stack of `ctx` for `program`. Growth is only safe while no frame is live, because frames hold
/// interior pointers into the storage.
void growStack(VMContext& ctx, const TBCProgram& program);
inline void prepareStack(VMContext& ctx, const TBCProgram& program) {
	// every entry into interpreted code passes here, so only this check is inlined
	if (ctx.storage.empty() || ctx.storage.size() < static_cast<size_t>(program.minStackSlots)) [[unlikely]] {
		growStack(ctx, program);
	}
}

/// Zeroes the alloca area of a new frame and writes the addresses of the allocas into their registers.
[[gnu::always_inline]] inline void initializeAllocas(const TBCFunction& fn, uint64_t* fp) {
	if (!fn.allocaRegs.empty()) {
		auto area = reinterpret_cast<uintptr_t>(fp + fn.regSlots);
		area = (area + fn.allocaAlign - 1u) & ~(uintptr_t {fn.allocaAlign} - 1u);
		std::memset(reinterpret_cast<void*>(area), 0, fn.allocaBytes);
		for (const auto& [reg, offset] : fn.allocaRegs) {
			fp[reg] = static_cast<uint64_t>(area + offset);
		}
	}
}

/// Push a frame for `fn` onto the VM stack: header (caller fp, return ip,
/// caller dst register), constant image, zeroed alloca area.
/// Returns the new frame pointer. Throws RuntimeException on stack overflow.
[[noreturn]] void throwStackOverflow();
[[gnu::always_inline]] inline uint64_t* pushFrame(VMContext* ctx, const TBCFunction& fn, uint64_t* callerFp,
                                                  const Instr* returnIp, uint16_t dstReg) {
	uint64_t* base = ctx->sp;
	if (static_cast<size_t>(ctx->stackEnd - base) < fn.frameSlots) [[unlikely]] {
		throwStackOverflow();
	}
	ctx->sp = base + fn.frameSlots;
	base[0] = reinterpret_cast<uint64_t>(callerFp);
	base[1] = reinterpret_cast<uint64_t>(returnIp);
	base[2] = dstReg == kNoReg ? ~uint64_t {0} : dstReg;
	uint64_t* fp = base + 3;
	if (fn.sparseInit) {
		for (const auto& [reg, bits] : fn.constants) {
			fp[reg] = bits;
		}
	} else if (!fn.initImage.empty()) {
		std::memcpy(fp, fn.initImage.data(), fn.initImage.size() * sizeof(uint64_t));
	}
	initializeAllocas(fn, fp);
	return fp;
}

/// Calls a native function with N integers or pointers (NativeCall::Integers) and returns the raw result register. The
/// function pointer type is not the target's: what matters is that both agree on the registers, which holds for every
/// signature that classifyCallSite accepts.
template <int N>
NAUTILUS_NO_SANITIZE_FUNCTION inline uint64_t callWithIntegers(const CallSite& site, const uint64_t* fp) {
	const auto& r = site.integerRegs;
	using V = uint64_t;
	if constexpr (N == 0) {
		return reinterpret_cast<V (*)()>(site.target)();
	} else if constexpr (N == 1) {
		return reinterpret_cast<V (*)(V)>(site.target)(fp[r[0]]);
	} else if constexpr (N == 2) {
		return reinterpret_cast<V (*)(V, V)>(site.target)(fp[r[0]], fp[r[1]]);
	} else if constexpr (N == 3) {
		return reinterpret_cast<V (*)(V, V, V)>(site.target)(fp[r[0]], fp[r[1]], fp[r[2]]);
	} else if constexpr (N == 4) {
		return reinterpret_cast<V (*)(V, V, V, V)>(site.target)(fp[r[0]], fp[r[1]], fp[r[2]], fp[r[3]]);
	} else if constexpr (N == 5) {
		return reinterpret_cast<V (*)(V, V, V, V, V)>(site.target)(fp[r[0]], fp[r[1]], fp[r[2]], fp[r[3]], fp[r[4]]);
	} else {
		return reinterpret_cast<V (*)(V, V, V, V, V, V)>(site.target)(fp[r[0]], fp[r[1]], fp[r[2]], fp[r[3]], fp[r[4]],
		                                                              fp[r[5]]);
	}
}

/// External call: passes the argument registers per the call site's signature, calls, and writes the (re-normalized)
/// result. Signatures that fit into the argument registers are called directly, the others through dyncall. Neither
/// generates code, so this path is iOS-safe (unlike dyncallback thunks).
void doExtCall(const CallSite& site, void* target, uint64_t* fp, uint16_t dstReg);

/// Indirect call: the target register always holds a real native pointer
/// (internal functions hand out pre-compiled trampolines, TBCTrampoline.hpp),
/// so no internal/external discrimination is needed.
void doIndirectCall(const Instr& inst, uint64_t* fp, VMContext* ctx);

} // namespace nautilus::compiler::tbc
