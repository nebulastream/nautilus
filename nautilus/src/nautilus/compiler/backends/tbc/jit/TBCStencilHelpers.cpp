#include "nautilus/compiler/backends/tbc/TBCVm.hpp"
#include "nautilus/compiler/backends/tbc/jit/TBCJit.hpp"
#include <exception>

// Stitched frames carry no unwind information, so a C++ exception must never propagate through them: every helper that
// can fail catches into VMContext::pendingException, and the entry shim (invokeJit) rethrows.

namespace nautilus::compiler::tbc {

namespace {
template <class F>
uint64_t capturing(VMContext* ctx, F&& body) noexcept {
	try {
		body();
		return 1;
	} catch (...) {
		ctx->pendingException = std::current_exception();
		return 0;
	}
}
} // namespace

extern "C" void tbcJitInitFrame(uint64_t* fp, const TBCFunction* fn) noexcept {
	// not the image of all registers: the caller has already written the arguments
	for (const auto& [reg, bits] : fn->constants) {
		fp[reg] = bits;
	}
	initializeAllocas(*fn, fp);
}

extern "C" void tbcJitStackOverflow(VMContext* ctx) noexcept {
	capturing(ctx, [ctx] {
		if (ctx->stitchedEnd < ctx->stackEnd) {
			throw RuntimeException("tbc: the calls of stitched code would overflow the stack of the thread");
		}
		throwStackOverflow();
	});
}

extern "C" uint64_t tbcJitExtCall(VMContext* ctx, const CallSite* site, uint64_t* fp, uint64_t dstReg) noexcept {
	return capturing(ctx, [&] { doExtCall(*site, site->target, fp, static_cast<uint16_t>(dstReg)); });
}

extern "C" uint64_t tbcJitIndCall(VMContext* ctx, const CallSite* site, uint64_t* fp, uint64_t dstReg,
                                  void* target) noexcept {
	return capturing(ctx, [&] { doExtCall(*site, target, fp, static_cast<uint16_t>(dstReg)); });
}

} // namespace nautilus::compiler::tbc
