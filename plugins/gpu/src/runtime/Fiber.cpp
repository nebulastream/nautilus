#include "runtime/Fiber.hpp"
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <new>
#include <sys/mman.h>
#include <unistd.h>

#if defined(__SANITIZE_ADDRESS__)
#define NAUTILUS_FIBER_ASAN
#elif defined(__has_feature)
#if __has_feature(address_sanitizer)
#define NAUTILUS_FIBER_ASAN
#endif
#endif
#if defined(__SANITIZE_THREAD__)
#define NAUTILUS_FIBER_TSAN
#elif defined(__has_feature)
#if __has_feature(thread_sanitizer)
#define NAUTILUS_FIBER_TSAN
#endif
#endif
#ifdef NAUTILUS_FIBER_ASAN
#include <sanitizer/asan_interface.h>
#include <sanitizer/common_interface_defs.h>
#endif
#ifdef NAUTILUS_FIBER_TSAN
#include <sanitizer/tsan_interface.h>
#endif

#ifdef __APPLE__
#define NAUTILUS_FIBER_SYMBOL "_nautilus_gpu_switch_stack"
#else
#define NAUTILUS_FIBER_SYMBOL "nautilus_gpu_switch_stack"
#endif

/// Pushes the callee-saved state, stores the stack pointer in `*save` and continues on `target`, the stack pointer
/// that an earlier switch (or `Fiber::start`) stored.
extern "C" void nautilus_gpu_switch_stack(void** save, void* target);

#if defined(__x86_64__)
// rbp, rbx, r12-r15 and the control words of SSE and x87 are callee-saved (System V ABI)
__asm__(".text\n"
        ".globl " NAUTILUS_FIBER_SYMBOL "\n"
        ".p2align 4\n" NAUTILUS_FIBER_SYMBOL ":\n"
        "  pushq %rbp\n"
        "  pushq %rbx\n"
        "  pushq %r12\n"
        "  pushq %r13\n"
        "  pushq %r14\n"
        "  pushq %r15\n"
        "  subq $8, %rsp\n"
        "  stmxcsr (%rsp)\n"
        "  fnstcw 4(%rsp)\n"
        "  movq %rsp, (%rdi)\n"
        "  movq %rsi, %rsp\n"
        "  ldmxcsr (%rsp)\n"
        "  fldcw 4(%rsp)\n"
        "  addq $8, %rsp\n"
        "  popq %r15\n"
        "  popq %r14\n"
        "  popq %r13\n"
        "  popq %r12\n"
        "  popq %rbx\n"
        "  popq %rbp\n"
        "  retq\n");
#elif defined(__aarch64__)
// x19-x30 and the low halves of v8-v15 are callee-saved (AAPCS64)
__asm__(".text\n"
        ".globl " NAUTILUS_FIBER_SYMBOL "\n"
        ".p2align 4\n" NAUTILUS_FIBER_SYMBOL ":\n"
        "  sub sp, sp, #160\n"
        "  stp x19, x20, [sp, #0]\n"
        "  stp x21, x22, [sp, #16]\n"
        "  stp x23, x24, [sp, #32]\n"
        "  stp x25, x26, [sp, #48]\n"
        "  stp x27, x28, [sp, #64]\n"
        "  stp x29, x30, [sp, #80]\n"
        "  stp d8, d9, [sp, #96]\n"
        "  stp d10, d11, [sp, #112]\n"
        "  stp d12, d13, [sp, #128]\n"
        "  stp d14, d15, [sp, #144]\n"
        "  mov x9, sp\n"
        "  str x9, [x0]\n"
        "  mov sp, x1\n"
        "  ldp x19, x20, [sp, #0]\n"
        "  ldp x21, x22, [sp, #16]\n"
        "  ldp x23, x24, [sp, #32]\n"
        "  ldp x25, x26, [sp, #48]\n"
        "  ldp x27, x28, [sp, #64]\n"
        "  ldp x29, x30, [sp, #80]\n"
        "  ldp d8, d9, [sp, #96]\n"
        "  ldp d10, d11, [sp, #112]\n"
        "  ldp d12, d13, [sp, #128]\n"
        "  ldp d14, d15, [sp, #144]\n"
        "  add sp, sp, #160\n"
        "  ret\n");
#else
#error "the GPU emulator has no stack switch for this architecture; build without ENABLE_GPU_PLUGIN"
#endif

namespace nautilus::gpu::runtime {

namespace {
/// The fiber that `resume` is switching to; the function it starts on has no argument to receive it by.
thread_local Fiber* starting = nullptr;
} // namespace

Fiber::Fiber(size_t stackBytes) {
	const auto page = static_cast<size_t>(sysconf(_SC_PAGESIZE));
	stackBytes_ = (stackBytes + page - 1) / page * page;
	mappingBytes_ = stackBytes_ + page;
	mapping_ = mmap(nullptr, mappingBytes_, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANON, -1, 0);
	if (mapping_ == MAP_FAILED) {
		mapping_ = nullptr;
		throw std::bad_alloc();
	}
	mprotect(mapping_, page, PROT_NONE);
	stack_ = static_cast<char*>(mapping_) + page;
#ifdef NAUTILUS_FIBER_TSAN
	tsanFiber_ = __tsan_create_fiber(0);
#endif
}

Fiber::~Fiber() {
#ifdef NAUTILUS_FIBER_TSAN
	__tsan_destroy_fiber(tsanFiber_);
#endif
#ifdef NAUTILUS_FIBER_ASAN
	// a fiber destroyed while suspended leaves the redzones of its frames behind
	__asan_unpoison_memory_region(stack_, stackBytes_);
#endif
	if (mapping_ != nullptr) {
		munmap(mapping_, mappingBytes_);
	}
}

void Fiber::start(void (*entry)(void*) noexcept, void* context) {
	entry_ = entry;
	context_ = context;
	auto top = (reinterpret_cast<uintptr_t>(stack_) + stackBytes_) & ~uintptr_t {15};
	const auto run = reinterpret_cast<uintptr_t>(&Fiber::run);
#if defined(__x86_64__)
	// [mxcsr | fpu control word], r15, r14, r13, r12, rbx, rbp, the address `ret` jumps to, and a null return address
	// that ends a stack walk; at the entry of a function rsp + 8 is a multiple of 16
	auto* frame = reinterpret_cast<uintptr_t*>(top - 9 * 8);
	std::memset(frame, 0, 9 * 8);
	uint32_t mxcsr = 0;
	uint16_t fpu = 0;
	__asm__ volatile("stmxcsr %0\n\tfnstcw %1" : "=m"(mxcsr), "=m"(fpu));
	std::memcpy(frame, &mxcsr, sizeof(mxcsr));
	std::memcpy(reinterpret_cast<char*>(frame) + 4, &fpu, sizeof(fpu));
	frame[7] = run;
#else
	auto* frame = reinterpret_cast<uintptr_t*>(top - 160);
	std::memset(frame, 0, 160);
	frame[11] = run; // x30
#endif
	fiberSp_ = frame;
}

void Fiber::resume() {
	starting = this;
#ifdef NAUTILUS_FIBER_ASAN
	__sanitizer_start_switch_fiber(&callerFakeStack_, stack_, stackBytes_);
#endif
#ifdef NAUTILUS_FIBER_TSAN
	tsanCaller_ = __tsan_get_current_fiber();
	__tsan_switch_to_fiber(tsanFiber_, 0);
#endif
	nautilus_gpu_switch_stack(&callerSp_, fiberSp_);
#ifdef NAUTILUS_FIBER_ASAN
	__sanitizer_finish_switch_fiber(callerFakeStack_, nullptr, nullptr);
#endif
}

void Fiber::switchOut([[maybe_unused]] bool finished) noexcept {
#ifdef NAUTILUS_FIBER_ASAN
	__sanitizer_start_switch_fiber(finished ? nullptr : &fakeStack_, callerStack_, callerStackBytes_);
#endif
#ifdef NAUTILUS_FIBER_TSAN
	__tsan_switch_to_fiber(tsanCaller_, 0);
#endif
	nautilus_gpu_switch_stack(&fiberSp_, callerSp_);
#ifdef NAUTILUS_FIBER_ASAN
	__sanitizer_finish_switch_fiber(fakeStack_, &callerStack_, &callerStackBytes_);
#endif
}

void Fiber::suspend() {
	switchOut(false);
}

void Fiber::run() noexcept {
	auto* self = starting;
#ifdef NAUTILUS_FIBER_ASAN
	__sanitizer_finish_switch_fiber(nullptr, &self->callerStack_, &self->callerStackBytes_);
#endif
	self->entry_(self->context_);
	self->switchOut(true);
	// a finished fiber is not resumed before `start` gives it a new stack frame
	std::abort();
}

} // namespace nautilus::gpu::runtime
