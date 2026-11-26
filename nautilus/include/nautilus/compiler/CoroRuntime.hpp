#pragma once

#include "nautilus/config.hpp"
#include <cstddef>
#include <cstdint>

extern "C" {
void* __nautilus_coro_frame_ptr() noexcept;
bool __nautilus_coro_suspend_if(bool suspended) noexcept;
void* __nautilus_coro_alloc(uint64_t size) noexcept;
void __nautilus_coro_free(void* ptr) noexcept;
void __nautilus_coro_default_destroy(void* rawFrame) noexcept;
}

namespace nautilus {

/**
 * @brief Binary coroutine frame header shared across IR state-machine lowering,
 * LLVM `llvm.coro.*` switched-resume lowering, and interpreted coroutine execution.
 *
 * Bytes [0..15] match the standard Itanium / Clang / GCC `std::coroutine_handle<>`
 * header layout (`{resumeFn, destroyFn}`), with `resumeFn == nullptr` indicating
 * `done() == true`.
 */
struct alignas(8) CoroFrameHeader {
	using ResumeFn = void (*)(void*);
	using DestroyFn = void (*)(void*);
	using OnCompleteFn = void (*)(void* userCtx, CoroFrameHeader* frame);

	static constexpr uint32_t kDoneState = 0xFFFFFFFFu;
	static constexpr uint32_t kFlagOwnedAlloc = 1u << 0;
	static constexpr uint32_t kFlagInterpreted = 1u << 1;

	static constexpr size_t kResumeFnOffset = 0;
	static constexpr size_t kDestroyFnOffset = 8;
	static constexpr size_t kOnCompleteOffset = 16;
	static constexpr size_t kUserCtxOffset = 24;
	static constexpr size_t kStateOffset = 32;
	static constexpr size_t kFlagsOffset = 36;
	static constexpr size_t kHeaderSize = 40;
	static constexpr size_t kResultOffset = 40;

	ResumeFn resumeFn = nullptr;
	DestroyFn destroyFn = nullptr;
	OnCompleteFn onComplete = nullptr;
	void* userCtx = nullptr;
	uint32_t state = 0;
	uint32_t flags = 0;
};

static_assert(sizeof(CoroFrameHeader) == CoroFrameHeader::kHeaderSize);
static_assert(offsetof(CoroFrameHeader, resumeFn) == CoroFrameHeader::kResumeFnOffset);
static_assert(offsetof(CoroFrameHeader, destroyFn) == CoroFrameHeader::kDestroyFnOffset);
static_assert(offsetof(CoroFrameHeader, onComplete) == CoroFrameHeader::kOnCompleteOffset);
static_assert(offsetof(CoroFrameHeader, userCtx) == CoroFrameHeader::kUserCtxOffset);
static_assert(offsetof(CoroFrameHeader, state) == CoroFrameHeader::kStateOffset);
static_assert(offsetof(CoroFrameHeader, flags) == CoroFrameHeader::kFlagsOffset);

} // namespace nautilus

#ifdef ENABLE_TRACING
namespace nautilus::compiler {

void ensureCoroIntrinsicsRegistered();
uint32_t getCoroFramePtrIntrinsicRawId();
uint32_t getCoroSuspendIfIntrinsicRawId();

} // namespace nautilus::compiler
#endif
