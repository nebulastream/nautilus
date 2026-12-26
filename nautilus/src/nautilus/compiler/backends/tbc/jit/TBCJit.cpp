
#include "nautilus/compiler/backends/tbc/jit/TBCJit.hpp"
#include "nautilus/common/PendingException.hpp"
#include "nautilus/compiler/backends/tbc/jit/TBCStencils.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include <algorithm>
#include <tuple>
#include <utility>
#if defined(__APPLE__) || defined(__linux__)
#include <pthread.h>
#endif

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
	static const bool available = kStencils.valid() && executableMemoryAvailable();
	return available;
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
	    : ctx_(ctx), exceptionFrame_(ctx.exceptionFrame), stack_(ctx.nativeStack), return_(ctx.nativeReturn),
	      end_(ctx.stitchedEnd) {
		ctx.exceptionFrame = &tlsExceptionFrame;
	}
	~NativeFrameScope() {
		ctx_.exceptionFrame = exceptionFrame_;
		ctx_.nativeStack = stack_;
		ctx_.nativeReturn = return_;
		ctx_.stitchedEnd = end_;
	}
	NativeFrameScope(const NativeFrameScope&) = delete;
	NativeFrameScope& operator=(const NativeFrameScope&) = delete;

private:
	VMContext& ctx_;
	ExceptionFrame** exceptionFrame_;
	void* stack_;
	void* return_;
	uint64_t* end_;
};

/// The machine stack that the calls of stitched code may use at the current depth.
size_t availableMachineStack() {
	struct Bounds {
		uintptr_t low = 0, high = 0; // empty if unknown
		Bounds() {
#if defined(__APPLE__)
			high = reinterpret_cast<uintptr_t>(pthread_get_stackaddr_np(pthread_self()));
			low = high - pthread_get_stacksize_np(pthread_self());
#elif defined(__linux__)
			pthread_attr_t attributes;
			if (pthread_getattr_np(pthread_self(), &attributes) == 0) {
				void* start = nullptr;
				size_t size = 0;
				if (pthread_attr_getstack(&attributes, &start, &size) == 0) {
					low = reinterpret_cast<uintptr_t>(start);
					high = low + size;
				}
				pthread_attr_destroy(&attributes);
			}
#endif
		}
	};
	static thread_local const Bounds bounds;
	constexpr size_t kReserve = 64 * 1024; // for the native functions that the innermost frame calls
	const auto position = reinterpret_cast<uintptr_t>(__builtin_frame_address(0));
	if (position <= bounds.low || position > bounds.high) {
		return kReserve; // a fiber on a stack of its own (plugins/gpu has some of 256 KiB)
	}
	const size_t left = position - bounds.low;
	return left > 2 * kReserve ? left - kReserve : left / 2;
}

void copyArguments(const TBCFunction& fn, uint64_t* fp, const uint64_t* args, size_t argCount) {
	const size_t argsToCopy = std::min(argCount, fn.argRegs.size());
	for (size_t i = 0; i < argsToCopy; ++i) {
		fp[fn.argRegs[i]] = args[i];
	}
}

uint64_t enterStitched(const TBCProgram& program, uint32_t functionIndex, VMContext& ctx) {
	const auto enter = reinterpret_cast<JitEntry>(program.jit->enter);
	return enter(ctx.sp + 3, &ctx, program.jit->entries[functionIndex]);
}

void rethrowPending(VMContext& ctx) {
	if (ctx.pendingException) [[unlikely]] {
		std::rethrow_exception(std::exchange(ctx.pendingException, nullptr));
	}
}

/// Runs a function that calls nothing: nobody but its entry stub looks at the context, and it takes no more of the
/// machine stack than this does.
uint64_t invokeLeaf(const TBCProgram& program, uint32_t functionIndex, VMContext& ctx, const uint64_t* args,
                    size_t argCount) {
	copyArguments(program.functions[functionIndex], ctx.sp + 3, args, argCount);
	const auto saved = std::tuple(ctx.nativeStack, ctx.nativeReturn, ctx.stitchedEnd);
	ctx.stitchedEnd = ctx.stackEnd;
	const uint64_t result = enterStitched(program, functionIndex, ctx);
	std::tie(ctx.nativeStack, ctx.nativeReturn, ctx.stitchedEnd) = saved;
	rethrowPending(ctx);
	return result;
}
} // namespace

uint64_t invokeJit(const TBCProgram& program, uint32_t functionIndex, const uint64_t* args, size_t argCount) {
	auto& ctx = tlsContext();
	prepareStack(ctx, program);

	const TBCFunction& fn = program.functions[functionIndex];
	if (static_cast<size_t>(ctx.stackEnd - ctx.sp) < fn.frameSlots) {
		throwStackOverflow();
	}
	if (program.jit->leaves[functionIndex] != 0) {
		return invokeLeaf(program, functionIndex, ctx, args, argCount);
	}
	const ProgramScope scope(ctx, program);
	const NativeFrameScope nativeScope(ctx);

	const size_t machineSlots = availableMachineStack() / sizeof(uint64_t) * kVmBytesPerMachineByte;
	ctx.stitchedEnd = static_cast<size_t>(ctx.stackEnd - ctx.sp) <= machineSlots ? ctx.stackEnd : ctx.sp + machineSlots;
	copyArguments(fn, ctx.sp + 3, args, argCount);
	const uint64_t result = enterStitched(program, functionIndex, ctx);
	rethrowPending(ctx);
	return result;
}

#else // !TBC_JIT_CAN_EXECUTE

uint64_t invokeJit(const TBCProgram&, uint32_t, const uint64_t*, size_t) {
	throw RuntimeException("tbc-jit: this build cannot execute stitched code");
}

#endif

} // namespace nautilus::compiler::tbc::jit
