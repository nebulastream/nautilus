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

// The end of the value is a `const char*`, as the text is; C stores a `char*` for both kinds of text.
#define NAUTILUS_PARSE_INTEGER(fn, R)                                                                                  \
	val<R> fn(const val<const char*>& str, const val<const char**>& str_end, const val<int>& base) noexcept {          \
		return invoke<>(                                                                                               \
		    +[](const char* str, const char** str_end, int base) noexcept -> R {                                       \
			    return std::fn(str, const_cast<char**>(str_end), base);                                                \
		    },                                                                                                         \
		    str, str_end, base);                                                                                       \
	}
NAUTILUS_PARSE_INTEGER(strtol, long)
NAUTILUS_PARSE_INTEGER(strtoll, long long)
NAUTILUS_PARSE_INTEGER(strtoul, unsigned long)
NAUTILUS_PARSE_INTEGER(strtoull, unsigned long long)
#undef NAUTILUS_PARSE_INTEGER

#define NAUTILUS_PARSE_FLOATING_POINT(fn, R)                                                                           \
	val<R> fn(const val<const char*>& str, const val<const char**>& str_end) noexcept {                                \
		return invoke<>(                                                                                               \
		    +[](const char* str, const char** str_end) noexcept -> R {                                                 \
			    return std::fn(str, const_cast<char**>(str_end));                                                      \
		    },                                                                                                         \
		    str, str_end);                                                                                             \
	}                                                                                                                  \
	val<R> fn(const val<const char*>& str, const val<const char**>& str_end, const val<int>&) noexcept {               \
		return fn(str, str_end);                                                                                       \
	}
NAUTILUS_PARSE_FLOATING_POINT(strtof, float)
NAUTILUS_PARSE_FLOATING_POINT(strtod, double)
#undef NAUTILUS_PARSE_FLOATING_POINT

} // namespace nautilus
