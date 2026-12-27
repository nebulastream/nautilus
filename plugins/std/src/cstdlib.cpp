#include <cstdlib>
#include <nautilus/function.hpp>
#include <nautilus/std/cstdlib.h>

namespace nautilus {

val<void*> malloc(const val<size_t>& size) noexcept {
	return invoke<>(+[](size_t size) noexcept { return std::malloc(size); }, size);
}

val<void*> aligned_alloc(const val<size_t>& alignment, const val<size_t>& size) noexcept {
	return invoke<>(
	    +[](size_t alignment, size_t size) noexcept { return std::aligned_alloc(alignment, size); }, alignment, size);
}

val<void*> calloc(const val<size_t>& num, const val<size_t>& size) noexcept {
	return invoke<>(+[](size_t num, size_t size) noexcept { return std::calloc(num, size); }, num, size);
}

val<void*> realloc(const val<void*>& ptr, const val<size_t>& new_size) noexcept {
	return invoke<>(+[](void* ptr, size_t new_size) noexcept { return std::realloc(ptr, new_size); }, ptr, new_size);
}

void free(const val<void*>& ptr) noexcept {
	invoke<>(+[](void* ptr) noexcept { std::free(ptr); }, ptr);
}

val<double> atof(const val<const char*>& str) noexcept {
	return invoke<>(+[](const char* str) noexcept { return std::atof(str); }, str);
}

val<int> atoi(const val<const char*>& str) noexcept {
	return invoke<>(+[](const char* str) noexcept { return std::atoi(str); }, str);
}

val<long> atol(const val<const char*>& str) noexcept {
	return invoke<>(+[](const char* str) noexcept { return std::atol(str); }, str);
}

val<long long> atoll(const val<const char*>& str) noexcept {
	return invoke<>(+[](const char* str) noexcept { return std::atoll(str); }, str);
}

// The end pointer of the C functions is a `char**` although the string is const; the wrappers take a `const char**`.
val<long> strtol(const val<const char*>& str, const val<const char**>& str_end, const val<int>& base) noexcept {
	return invoke<>(
	    +[](const char* str, const char** end, int base) noexcept {
		    return std::strtol(str, const_cast<char**>(end), base);
	    },
	    str, str_end, base);
}

val<long long> strtoll(const val<const char*>& str, const val<const char**>& str_end, const val<int>& base) noexcept {
	return invoke<>(
	    +[](const char* str, const char** end, int base) noexcept {
		    return std::strtoll(str, const_cast<char**>(end), base);
	    },
	    str, str_end, base);
}

val<unsigned long> strtoul(const val<const char*>& str, const val<const char**>& str_end,
                           const val<int>& base) noexcept {
	return invoke<>(
	    +[](const char* str, const char** end, int base) noexcept {
		    return std::strtoul(str, const_cast<char**>(end), base);
	    },
	    str, str_end, base);
}

val<unsigned long long> strtoull(const val<const char*>& str, const val<const char**>& str_end,
                                 const val<int>& base) noexcept {
	return invoke<>(
	    +[](const char* str, const char** end, int base) noexcept {
		    return std::strtoull(str, const_cast<char**>(end), base);
	    },
	    str, str_end, base);
}

val<float> strtof(const val<const char*>& str, const val<const char**>& str_end) noexcept {
	return invoke<>(
	    +[](const char* str, const char** end) noexcept { return std::strtof(str, const_cast<char**>(end)); }, str,
	    str_end);
}

val<double> strtod(const val<const char*>& str, const val<const char**>& str_end) noexcept {
	return invoke<>(
	    +[](const char* str, const char** end) noexcept { return std::strtod(str, const_cast<char**>(end)); }, str,
	    str_end);
}

} // namespace nautilus
