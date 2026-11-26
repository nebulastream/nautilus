#include "nautilus/compiler/CoroRuntime.hpp"
#include <new>

#ifdef ENABLE_TRACING
#include "nautilus/compiler/ir/IntrinsicRegistry.hpp"
#endif

extern "C" {

void* __nautilus_coro_frame_ptr() noexcept {
	return nullptr;
}

bool __nautilus_coro_suspend_if(bool suspended) noexcept {
	return suspended;
}

void* __nautilus_coro_alloc(uint64_t size) noexcept {
	return ::operator new(static_cast<size_t>(size), std::align_val_t {8});
}

void __nautilus_coro_free(void* ptr) noexcept {
	::operator delete(ptr, std::align_val_t {8});
}

void __nautilus_coro_default_destroy(void* rawFrame) noexcept {
	if (rawFrame == nullptr) {
		return;
	}
	auto* header = static_cast<nautilus::CoroFrameHeader*>(rawFrame);
	if ((header->flags & nautilus::CoroFrameHeader::kFlagOwnedAlloc) != 0U) {
		__nautilus_coro_free(rawFrame);
	}
}

} // extern "C"

#ifdef ENABLE_TRACING
namespace nautilus::compiler {

namespace {

ir::IntrinsicId framePtrIntrinsicId() {
	static const ir::IntrinsicId id = ir::IntrinsicRegistry::instance().registerIntrinsic(
	    reinterpret_cast<void*>(&__nautilus_coro_frame_ptr), "__nautilus_coro_frame_ptr");
	return id;
}

ir::IntrinsicId suspendIfIntrinsicId() {
	static const ir::IntrinsicId id = ir::IntrinsicRegistry::instance().registerIntrinsic(
	    reinterpret_cast<void*>(&__nautilus_coro_suspend_if), "__nautilus_coro_suspend_if");
	return id;
}

[[maybe_unused]] const bool kRegisteredCoroIntrinsics = [] {
	(void) framePtrIntrinsicId();
	(void) suspendIfIntrinsicId();
	return true;
}();

} // namespace

void ensureCoroIntrinsicsRegistered() {
	(void) framePtrIntrinsicId();
	(void) suspendIfIntrinsicId();
}

uint32_t getCoroFramePtrIntrinsicRawId() {
	return static_cast<uint32_t>(framePtrIntrinsicId());
}

uint32_t getCoroSuspendIfIntrinsicRawId() {
	return static_cast<uint32_t>(suspendIfIntrinsicId());
}

} // namespace nautilus::compiler
#endif
