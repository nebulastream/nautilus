#pragma once

#include <atomic>
#include <cstdint>

/// The library `nautilus-std-rt`: the functions of the `std` plugin that compiled code calls. They are apart from the
/// rest of the plugin so that code compiled ahead of time finds them without `nautilus`
/// (docs/plans/nautilus-0.4/21-aot.md §4.5); the plugin itself links the library as well.
///
/// The functions are `extern "C"`: templates and overloads have no address or name that is the same everywhere, and the
/// backends recognize a function by its address to emit instructions for it. A function `nautilus_<plugin>_rt_*` is in
/// the library `nautilus-<plugin>-rt`.
extern "C" {

// <bit>
uint8_t nautilus_std_rt_countl_zero_u8(uint8_t x) noexcept;
uint16_t nautilus_std_rt_countl_zero_u16(uint16_t x) noexcept;
uint32_t nautilus_std_rt_countl_zero_u32(uint32_t x) noexcept;
uint64_t nautilus_std_rt_countl_zero_u64(uint64_t x) noexcept;
uint8_t nautilus_std_rt_countr_zero_u8(uint8_t x) noexcept;
uint16_t nautilus_std_rt_countr_zero_u16(uint16_t x) noexcept;
uint32_t nautilus_std_rt_countr_zero_u32(uint32_t x) noexcept;
uint64_t nautilus_std_rt_countr_zero_u64(uint64_t x) noexcept;
uint8_t nautilus_std_rt_popcount_u8(uint8_t x) noexcept;
uint16_t nautilus_std_rt_popcount_u16(uint16_t x) noexcept;
uint32_t nautilus_std_rt_popcount_u32(uint32_t x) noexcept;
uint64_t nautilus_std_rt_popcount_u64(uint64_t x) noexcept;
uint8_t nautilus_std_rt_rotl_u8(uint8_t x, uint8_t s) noexcept;
uint16_t nautilus_std_rt_rotl_u16(uint16_t x, uint16_t s) noexcept;
uint32_t nautilus_std_rt_rotl_u32(uint32_t x, uint32_t s) noexcept;
uint64_t nautilus_std_rt_rotl_u64(uint64_t x, uint64_t s) noexcept;
uint8_t nautilus_std_rt_rotr_u8(uint8_t x, uint8_t s) noexcept;
uint16_t nautilus_std_rt_rotr_u16(uint16_t x, uint16_t s) noexcept;
uint32_t nautilus_std_rt_rotr_u32(uint32_t x, uint32_t s) noexcept;
uint64_t nautilus_std_rt_rotr_u64(uint64_t x, uint64_t s) noexcept;
uint8_t nautilus_std_rt_countl_one_u8(uint8_t x) noexcept;
uint16_t nautilus_std_rt_countl_one_u16(uint16_t x) noexcept;
uint32_t nautilus_std_rt_countl_one_u32(uint32_t x) noexcept;
uint64_t nautilus_std_rt_countl_one_u64(uint64_t x) noexcept;
uint8_t nautilus_std_rt_countr_one_u8(uint8_t x) noexcept;
uint16_t nautilus_std_rt_countr_one_u16(uint16_t x) noexcept;
uint32_t nautilus_std_rt_countr_one_u32(uint32_t x) noexcept;
uint64_t nautilus_std_rt_countr_one_u64(uint64_t x) noexcept;
bool nautilus_std_rt_has_single_bit_u8(uint8_t x) noexcept;
bool nautilus_std_rt_has_single_bit_u16(uint16_t x) noexcept;
bool nautilus_std_rt_has_single_bit_u32(uint32_t x) noexcept;
bool nautilus_std_rt_has_single_bit_u64(uint64_t x) noexcept;
uint8_t nautilus_std_rt_bit_width_u8(uint8_t x) noexcept;
uint16_t nautilus_std_rt_bit_width_u16(uint16_t x) noexcept;
uint32_t nautilus_std_rt_bit_width_u32(uint32_t x) noexcept;
uint64_t nautilus_std_rt_bit_width_u64(uint64_t x) noexcept;
uint8_t nautilus_std_rt_bit_ceil_u8(uint8_t x) noexcept;
uint16_t nautilus_std_rt_bit_ceil_u16(uint16_t x) noexcept;
uint32_t nautilus_std_rt_bit_ceil_u32(uint32_t x) noexcept;
uint64_t nautilus_std_rt_bit_ceil_u64(uint64_t x) noexcept;
uint8_t nautilus_std_rt_bit_floor_u8(uint8_t x) noexcept;
uint16_t nautilus_std_rt_bit_floor_u16(uint16_t x) noexcept;
uint32_t nautilus_std_rt_bit_floor_u32(uint32_t x) noexcept;
uint64_t nautilus_std_rt_bit_floor_u64(uint64_t x) noexcept;
uint16_t nautilus_std_rt_byteswap_u16(uint16_t x) noexcept;
uint32_t nautilus_std_rt_byteswap_u32(uint32_t x) noexcept;
uint64_t nautilus_std_rt_byteswap_u64(uint64_t x) noexcept;

// <atomic>: on `std::atomic<T>*`, and on `T*` by way of `std::atomic_ref`
#define NAUTILUS_STD_RT_ATOMICS(T)                                                                                     \
	T nautilus_std_rt_atomic_load_##T##_seqcst(std::atomic<T>*) noexcept;                                              \
	T nautilus_std_rt_atomic_load_##T##_acquire(std::atomic<T>*) noexcept;                                             \
	T nautilus_std_rt_atomic_load_##T##_relaxed(std::atomic<T>*) noexcept;                                             \
	void nautilus_std_rt_atomic_store_##T##_seqcst(std::atomic<T>*, T) noexcept;                                       \
	void nautilus_std_rt_atomic_store_##T##_release(std::atomic<T>*, T) noexcept;                                      \
	void nautilus_std_rt_atomic_store_##T##_relaxed(std::atomic<T>*, T) noexcept;                                      \
	T nautilus_std_rt_atomic_exchange_##T##_seqcst(std::atomic<T>*, T) noexcept;                                       \
	T nautilus_std_rt_atomic_exchange_##T##_relaxed(std::atomic<T>*, T) noexcept;                                      \
	T nautilus_std_rt_atomic_fetch_add_##T##_seqcst(std::atomic<T>*, T) noexcept;                                      \
	T nautilus_std_rt_atomic_fetch_add_##T##_relaxed(std::atomic<T>*, T) noexcept;                                     \
	T nautilus_std_rt_atomic_fetch_sub_##T##_seqcst(std::atomic<T>*, T) noexcept;                                      \
	T nautilus_std_rt_atomic_fetch_sub_##T##_relaxed(std::atomic<T>*, T) noexcept;                                     \
	T nautilus_std_rt_atomic_fetch_and_##T##_seqcst(std::atomic<T>*, T) noexcept;                                      \
	T nautilus_std_rt_atomic_fetch_and_##T##_relaxed(std::atomic<T>*, T) noexcept;                                     \
	T nautilus_std_rt_atomic_fetch_or_##T##_seqcst(std::atomic<T>*, T) noexcept;                                       \
	T nautilus_std_rt_atomic_fetch_or_##T##_relaxed(std::atomic<T>*, T) noexcept;                                      \
	T nautilus_std_rt_atomic_fetch_xor_##T##_seqcst(std::atomic<T>*, T) noexcept;                                      \
	T nautilus_std_rt_atomic_fetch_xor_##T##_relaxed(std::atomic<T>*, T) noexcept;                                     \
	bool nautilus_std_rt_atomic_cmpxchg_strong_##T##_seqcst(std::atomic<T>*, T*, T) noexcept;                          \
	T nautilus_std_rt_atomic_ref_load_##T##_seqcst(T*) noexcept;                                                       \
	T nautilus_std_rt_atomic_ref_load_##T##_acquire(T*) noexcept;                                                      \
	T nautilus_std_rt_atomic_ref_load_##T##_relaxed(T*) noexcept;                                                      \
	void nautilus_std_rt_atomic_ref_store_##T##_seqcst(T*, T) noexcept;                                                \
	void nautilus_std_rt_atomic_ref_store_##T##_release(T*, T) noexcept;                                               \
	void nautilus_std_rt_atomic_ref_store_##T##_relaxed(T*, T) noexcept;                                               \
	T nautilus_std_rt_atomic_ref_exchange_##T##_seqcst(T*, T) noexcept;                                                \
	T nautilus_std_rt_atomic_ref_exchange_##T##_relaxed(T*, T) noexcept;                                               \
	T nautilus_std_rt_atomic_ref_fetch_add_##T##_seqcst(T*, T) noexcept;                                               \
	T nautilus_std_rt_atomic_ref_fetch_add_##T##_relaxed(T*, T) noexcept;                                              \
	T nautilus_std_rt_atomic_ref_fetch_sub_##T##_seqcst(T*, T) noexcept;                                               \
	T nautilus_std_rt_atomic_ref_fetch_sub_##T##_relaxed(T*, T) noexcept;                                              \
	T nautilus_std_rt_atomic_ref_fetch_and_##T##_seqcst(T*, T) noexcept;                                               \
	T nautilus_std_rt_atomic_ref_fetch_and_##T##_relaxed(T*, T) noexcept;                                              \
	T nautilus_std_rt_atomic_ref_fetch_or_##T##_seqcst(T*, T) noexcept;                                                \
	T nautilus_std_rt_atomic_ref_fetch_or_##T##_relaxed(T*, T) noexcept;                                               \
	T nautilus_std_rt_atomic_ref_fetch_xor_##T##_seqcst(T*, T) noexcept;                                               \
	T nautilus_std_rt_atomic_ref_fetch_xor_##T##_relaxed(T*, T) noexcept;                                              \
	bool nautilus_std_rt_atomic_ref_cmpxchg_strong_##T##_seqcst(T*, T*, T) noexcept;
NAUTILUS_STD_RT_ATOMICS(int32_t)
NAUTILUS_STD_RT_ATOMICS(int64_t)
NAUTILUS_STD_RT_ATOMICS(uint32_t)
NAUTILUS_STD_RT_ATOMICS(uint64_t)
#undef NAUTILUS_STD_RT_ATOMICS
void nautilus_std_rt_atomic_thread_fence_seqcst() noexcept;
void nautilus_std_rt_atomic_thread_fence_acquire() noexcept;
void nautilus_std_rt_atomic_thread_fence_release() noexcept;
void nautilus_std_rt_atomic_thread_fence_acq_rel() noexcept;
void nautilus_std_rt_atomic_thread_fence_relaxed() noexcept;

// <cmath>: the functions that are macros in C
int nautilus_std_rt_fpclassify(double x) noexcept;
bool nautilus_std_rt_isfinite(double x) noexcept;
bool nautilus_std_rt_isinf(double x) noexcept;
bool nautilus_std_rt_isnan(double x) noexcept;
bool nautilus_std_rt_isnormal(double x) noexcept;
bool nautilus_std_rt_signbit(double x) noexcept;
bool nautilus_std_rt_isgreater(double x, double y) noexcept;
bool nautilus_std_rt_isgreaterequal(double x, double y) noexcept;
bool nautilus_std_rt_isless(double x, double y) noexcept;
bool nautilus_std_rt_islessequal(double x, double y) noexcept;
bool nautilus_std_rt_islessgreater(double x, double y) noexcept;
bool nautilus_std_rt_isunordered(double x, double y) noexcept;

// <cstdlib>: the end pointer of the C functions is a `char**` although the string is const
long nautilus_std_rt_strtol(const char* str, const char** end, int base) noexcept;
long long nautilus_std_rt_strtoll(const char* str, const char** end, int base) noexcept;
unsigned long nautilus_std_rt_strtoul(const char* str, const char** end, int base) noexcept;
unsigned long long nautilus_std_rt_strtoull(const char* str, const char** end, int base) noexcept;
float nautilus_std_rt_strtof(const char* str, const char** end) noexcept;
double nautilus_std_rt_strtod(const char* str, const char** end) noexcept;

} // extern "C"
