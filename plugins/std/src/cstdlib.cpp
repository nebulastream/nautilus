#include "rt/StdRuntime.hpp"
#include <cstdlib>
#include <nautilus/function.hpp>
#include <nautilus/std/cstdlib.h>

// The functions of the C library themselves, which have a name for code that is compiled ahead of time. They never
// throw, but only some libraries declare them `noexcept`.
namespace nautilus {

val<void*> malloc(const val<size_t>& size) noexcept {
	return invoke<no_throw>(&std::malloc, size);
}

val<void*> aligned_alloc(const val<size_t>& alignment, const val<size_t>& size) noexcept {
	return invoke<no_throw>(&std::aligned_alloc, alignment, size);
}

val<void*> calloc(const val<size_t>& num, const val<size_t>& size) noexcept {
	return invoke<no_throw>(&std::calloc, num, size);
}

val<void*> realloc(const val<void*>& ptr, const val<size_t>& new_size) noexcept {
	return invoke<no_throw>(&std::realloc, ptr, new_size);
}

void free(const val<void*>& ptr) noexcept {
	invoke<no_throw>(&std::free, ptr);
}

val<double> atof(const val<const char*>& str) noexcept {
	return invoke<no_throw>(&std::atof, str);
}

val<int> atoi(const val<const char*>& str) noexcept {
	return invoke<no_throw>(&std::atoi, str);
}

val<long> atol(const val<const char*>& str) noexcept {
	return invoke<no_throw>(&std::atol, str);
}

val<long long> atoll(const val<const char*>& str) noexcept {
	return invoke<no_throw>(&std::atoll, str);
}

val<long> strtol(const val<const char*>& str, const val<const char**>& str_end, const val<int>& base) noexcept {
	return invoke<>(&nautilus_std_rt_strtol, str, str_end, base);
}

val<long long> strtoll(const val<const char*>& str, const val<const char**>& str_end, const val<int>& base) noexcept {
	return invoke<>(&nautilus_std_rt_strtoll, str, str_end, base);
}

val<unsigned long> strtoul(const val<const char*>& str, const val<const char**>& str_end,
                           const val<int>& base) noexcept {
	return invoke<>(&nautilus_std_rt_strtoul, str, str_end, base);
}

val<unsigned long long> strtoull(const val<const char*>& str, const val<const char**>& str_end,
                                 const val<int>& base) noexcept {
	return invoke<>(&nautilus_std_rt_strtoull, str, str_end, base);
}

val<float> strtof(const val<const char*>& str, const val<const char**>& str_end) noexcept {
	return invoke<>(&nautilus_std_rt_strtof, str, str_end);
}

val<double> strtod(const val<const char*>& str, const val<const char**>& str_end) noexcept {
	return invoke<>(&nautilus_std_rt_strtod, str, str_end);
}

} // namespace nautilus
