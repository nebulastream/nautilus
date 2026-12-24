
#include "nautilus/compiler/backends/tbc/jit/TBCJit.hpp"
#include "nautilus/common/PendingException.hpp"
#include "nautilus/compiler/backends/tbc/jit/TBCStencils.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <algorithm>
#include <utility>

// Entry path into stitched copy-and-patch code. Mirrors tbc::invoke (TBCInterpreter.cpp): same per-thread VM stack
// setup and save/restore, but the frame has no header to return through, and the function initializes it itself. The
// program's entry stub records the machine stack pointer, so that a failure can leave any number of stitched frames at
// once.

// Executing stitched code requires calling through a preserve_none function
// pointer: Clang 19+ only, and not under ASan (same restriction as the
// interpreter's tail-call skin — LLVM issue #95928).
#if defined(__has_feature)
#if __has_feature(address_sanitizer)
#define TBC_JIT_ASAN 1
#endif
#endif
#if !defined(TBC_JIT_ASAN) && defined(__SANITIZE_ADDRESS__)
#define TBC_JIT_ASAN 1
#endif

#if defined(__clang__) && defined(__has_attribute) && !defined(TBC_JIT_ASAN)
#if __has_attribute(preserve_none)
#define TBC_JIT_CAN_EXECUTE 1
#endif
#endif

namespace nautilus::compiler::tbc::jit {

bool jitRuntimeAvailable() {
#ifdef TBC_JIT_CAN_EXECUTE
	return resolvedStencils().valid();
#else
	return false;
#endif
}

#ifdef TBC_JIT_CAN_EXECUTE

namespace {
using JitEntry = uint64_t(__attribute__((preserve_none)) *)(uint64_t* fp, VMContext* ctx, void* function);

/// What an invocation of stitched code records for itself in the context, which reentrant invocations have to put back.
class NativeFrameScope {
public:
	explicit NativeFrameScope(VMContext& ctx)
	    : ctx_(ctx), exceptionFrame_(ctx.exceptionFrame), stack_(ctx.nativeStack), return_(ctx.nativeReturn) {
		ctx.exceptionFrame = &tlsExceptionFrame;
	}
	~NativeFrameScope() {
		ctx_.exceptionFrame = exceptionFrame_;
		ctx_.nativeStack = stack_;
		ctx_.nativeReturn = return_;
	}
	NativeFrameScope(const NativeFrameScope&) = delete;
	NativeFrameScope& operator=(const NativeFrameScope&) = delete;

private:
	VMContext& ctx_;
	ExceptionFrame** exceptionFrame_;
	void* stack_;
	void* return_;
};
} // namespace

uint64_t invokeJit(const TBCProgram& program, uint32_t functionIndex, const uint64_t* args, size_t argCount) {
	auto& ctx = tlsContext();
	prepareStack(ctx, program);

	const TBCFunction& fn = program.functions[functionIndex];
	const ProgramScope scope(ctx, program);
	const NativeFrameScope nativeScope(ctx);

	uint64_t* fp = ctx.sp + 3;
	if (static_cast<size_t>(ctx.stackEnd - ctx.sp) < fn.frameSlots) {
		throwStackOverflow();
	}
	const size_t argsToCopy = std::min(argCount, fn.argRegs.size());
	for (size_t i = 0; i < argsToCopy; ++i) {
		fp[fn.argRegs[i]] = args[i];
	}

	const auto enter = reinterpret_cast<JitEntry>(program.jit->enter);
	const uint64_t result = enter(fp, &ctx, program.jit->entries[functionIndex]);
	if (ctx.pendingException) [[unlikely]] {
		std::rethrow_exception(std::exchange(ctx.pendingException, nullptr));
	}
	return result;
}

#else // !TBC_JIT_CAN_EXECUTE

uint64_t invokeJit(const TBCProgram&, uint32_t, const uint64_t*, size_t) {
	throw RuntimeException("tbc-jit: this build cannot execute stitched code");
}

#endif

} // namespace nautilus::compiler::tbc::jit
