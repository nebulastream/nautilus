#include "rt/StdRuntime.hpp"
#include <atomic>

extern "C" {

#define NAUTILUS_ATOMIC_LOAD_THUNK(suffix, T, order_enum)                                                              \
	T nautilus_std_rt_atomic_load_##T##_##suffix(std::atomic<T>* p) noexcept {                                                \
		return p->load(order_enum);                                                                                    \
	}
#define NAUTILUS_ATOMIC_STORE_THUNK(suffix, T, order_enum)                                                             \
	void nautilus_std_rt_atomic_store_##T##_##suffix(std::atomic<T>* p, T v) noexcept {                                       \
		p->store(v, order_enum);                                                                                       \
	}
#define NAUTILUS_ATOMIC_RMW_THUNK(op, suffix, T, order_enum)                                                           \
	T nautilus_std_rt_atomic_##op##_##T##_##suffix(std::atomic<T>* p, T v) noexcept {                                         \
		return p->op(v, order_enum);                                                                                   \
	}
#define NAUTILUS_ATOMIC_EXCHANGE_THUNK(suffix, T, order_enum)                                                          \
	T nautilus_std_rt_atomic_exchange_##T##_##suffix(std::atomic<T>* p, T v) noexcept {                                       \
		return p->exchange(v, order_enum);                                                                             \
	}
#define NAUTILUS_ATOMIC_CMPXCHG_THUNK(T)                                                                               \
	bool nautilus_std_rt_atomic_cmpxchg_strong_##T##_seqcst(std::atomic<T>* p, T* expected, T desired) noexcept {             \
		return p->compare_exchange_strong(*expected, desired);                                                         \
	}

// Per-type expansion: load (seqcst, acquire, relaxed), store (seqcst, release, relaxed),
// exchange + fetch_{add,sub,and,or,xor} (seqcst, relaxed), cmpxchg (seqcst).
#define NAUTILUS_ATOMIC_PER_TYPE(T)                                                                                    \
	NAUTILUS_ATOMIC_LOAD_THUNK(seqcst, T, std::memory_order_seq_cst)                                                   \
	NAUTILUS_ATOMIC_LOAD_THUNK(acquire, T, std::memory_order_acquire)                                                  \
	NAUTILUS_ATOMIC_LOAD_THUNK(relaxed, T, std::memory_order_relaxed)                                                  \
	NAUTILUS_ATOMIC_STORE_THUNK(seqcst, T, std::memory_order_seq_cst)                                                  \
	NAUTILUS_ATOMIC_STORE_THUNK(release, T, std::memory_order_release)                                                 \
	NAUTILUS_ATOMIC_STORE_THUNK(relaxed, T, std::memory_order_relaxed)                                                 \
	NAUTILUS_ATOMIC_EXCHANGE_THUNK(seqcst, T, std::memory_order_seq_cst)                                               \
	NAUTILUS_ATOMIC_EXCHANGE_THUNK(relaxed, T, std::memory_order_relaxed)                                              \
	NAUTILUS_ATOMIC_RMW_THUNK(fetch_add, seqcst, T, std::memory_order_seq_cst)                                         \
	NAUTILUS_ATOMIC_RMW_THUNK(fetch_add, relaxed, T, std::memory_order_relaxed)                                        \
	NAUTILUS_ATOMIC_RMW_THUNK(fetch_sub, seqcst, T, std::memory_order_seq_cst)                                         \
	NAUTILUS_ATOMIC_RMW_THUNK(fetch_sub, relaxed, T, std::memory_order_relaxed)                                        \
	NAUTILUS_ATOMIC_RMW_THUNK(fetch_and, seqcst, T, std::memory_order_seq_cst)                                         \
	NAUTILUS_ATOMIC_RMW_THUNK(fetch_and, relaxed, T, std::memory_order_relaxed)                                        \
	NAUTILUS_ATOMIC_RMW_THUNK(fetch_or, seqcst, T, std::memory_order_seq_cst)                                          \
	NAUTILUS_ATOMIC_RMW_THUNK(fetch_or, relaxed, T, std::memory_order_relaxed)                                         \
	NAUTILUS_ATOMIC_RMW_THUNK(fetch_xor, seqcst, T, std::memory_order_seq_cst)                                         \
	NAUTILUS_ATOMIC_RMW_THUNK(fetch_xor, relaxed, T, std::memory_order_relaxed)                                        \
	NAUTILUS_ATOMIC_CMPXCHG_THUNK(T)

NAUTILUS_ATOMIC_PER_TYPE(int32_t)
NAUTILUS_ATOMIC_PER_TYPE(int64_t)
NAUTILUS_ATOMIC_PER_TYPE(uint32_t)
NAUTILUS_ATOMIC_PER_TYPE(uint64_t)

#undef NAUTILUS_ATOMIC_LOAD_THUNK
#undef NAUTILUS_ATOMIC_STORE_THUNK
#undef NAUTILUS_ATOMIC_RMW_THUNK
#undef NAUTILUS_ATOMIC_EXCHANGE_THUNK
#undef NAUTILUS_ATOMIC_CMPXCHG_THUNK
#undef NAUTILUS_ATOMIC_PER_TYPE

// =====================================================================================
// atomic_ref-based thunks: operate on a raw T* by reinterpreting the storage as an
// atomic via std::atomic_ref<T>. Generates the same LLVM atomic instructions as the
// std::atomic<T>* thunks above and is registered with the same MLIR lowerings.
// =====================================================================================
#define NAUTILUS_ATOMIC_REF_THUNKS(T)                                                                                  \
	T nautilus_std_rt_atomic_ref_load_##T##_seqcst(T* p) noexcept {                                                           \
		return std::atomic_ref<T>(*p).load(std::memory_order_seq_cst);                                                 \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_load_##T##_acquire(T* p) noexcept {                                                          \
		return std::atomic_ref<T>(*p).load(std::memory_order_acquire);                                                 \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_load_##T##_relaxed(T* p) noexcept {                                                          \
		return std::atomic_ref<T>(*p).load(std::memory_order_relaxed);                                                 \
	}                                                                                                                  \
	void nautilus_std_rt_atomic_ref_store_##T##_seqcst(T* p, T v) noexcept {                                                  \
		std::atomic_ref<T>(*p).store(v, std::memory_order_seq_cst);                                                    \
	}                                                                                                                  \
	void nautilus_std_rt_atomic_ref_store_##T##_release(T* p, T v) noexcept {                                                 \
		std::atomic_ref<T>(*p).store(v, std::memory_order_release);                                                    \
	}                                                                                                                  \
	void nautilus_std_rt_atomic_ref_store_##T##_relaxed(T* p, T v) noexcept {                                                 \
		std::atomic_ref<T>(*p).store(v, std::memory_order_relaxed);                                                    \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_exchange_##T##_seqcst(T* p, T v) noexcept {                                                  \
		return std::atomic_ref<T>(*p).exchange(v, std::memory_order_seq_cst);                                          \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_exchange_##T##_relaxed(T* p, T v) noexcept {                                                 \
		return std::atomic_ref<T>(*p).exchange(v, std::memory_order_relaxed);                                          \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_fetch_add_##T##_seqcst(T* p, T v) noexcept {                                                 \
		return std::atomic_ref<T>(*p).fetch_add(v, std::memory_order_seq_cst);                                         \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_fetch_add_##T##_relaxed(T* p, T v) noexcept {                                                \
		return std::atomic_ref<T>(*p).fetch_add(v, std::memory_order_relaxed);                                         \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_fetch_sub_##T##_seqcst(T* p, T v) noexcept {                                                 \
		return std::atomic_ref<T>(*p).fetch_sub(v, std::memory_order_seq_cst);                                         \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_fetch_sub_##T##_relaxed(T* p, T v) noexcept {                                                \
		return std::atomic_ref<T>(*p).fetch_sub(v, std::memory_order_relaxed);                                         \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_fetch_and_##T##_seqcst(T* p, T v) noexcept {                                                 \
		return std::atomic_ref<T>(*p).fetch_and(v, std::memory_order_seq_cst);                                         \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_fetch_and_##T##_relaxed(T* p, T v) noexcept {                                                \
		return std::atomic_ref<T>(*p).fetch_and(v, std::memory_order_relaxed);                                         \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_fetch_or_##T##_seqcst(T* p, T v) noexcept {                                                  \
		return std::atomic_ref<T>(*p).fetch_or(v, std::memory_order_seq_cst);                                          \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_fetch_or_##T##_relaxed(T* p, T v) noexcept {                                                 \
		return std::atomic_ref<T>(*p).fetch_or(v, std::memory_order_relaxed);                                          \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_fetch_xor_##T##_seqcst(T* p, T v) noexcept {                                                 \
		return std::atomic_ref<T>(*p).fetch_xor(v, std::memory_order_seq_cst);                                         \
	}                                                                                                                  \
	T nautilus_std_rt_atomic_ref_fetch_xor_##T##_relaxed(T* p, T v) noexcept {                                                \
		return std::atomic_ref<T>(*p).fetch_xor(v, std::memory_order_relaxed);                                         \
	}                                                                                                                  \
	bool nautilus_std_rt_atomic_ref_cmpxchg_strong_##T##_seqcst(T* p, T* expected, T desired) noexcept {                      \
		return std::atomic_ref<T>(*p).compare_exchange_strong(*expected, desired);                                     \
	}

NAUTILUS_ATOMIC_REF_THUNKS(int32_t)
NAUTILUS_ATOMIC_REF_THUNKS(int64_t)
NAUTILUS_ATOMIC_REF_THUNKS(uint32_t)
NAUTILUS_ATOMIC_REF_THUNKS(uint64_t)
#undef NAUTILUS_ATOMIC_REF_THUNKS

void nautilus_std_rt_atomic_thread_fence_seqcst() noexcept {
	std::atomic_thread_fence(std::memory_order_seq_cst);
}
void nautilus_std_rt_atomic_thread_fence_acquire() noexcept {
	std::atomic_thread_fence(std::memory_order_acquire);
}
void nautilus_std_rt_atomic_thread_fence_release() noexcept {
	std::atomic_thread_fence(std::memory_order_release);
}
void nautilus_std_rt_atomic_thread_fence_acq_rel() noexcept {
	std::atomic_thread_fence(std::memory_order_acq_rel);
}
void nautilus_std_rt_atomic_thread_fence_relaxed() noexcept {
	std::atomic_thread_fence(std::memory_order_relaxed);
}

} // extern "C"
