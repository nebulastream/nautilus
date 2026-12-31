#include "rt/StdRuntime.hpp"
#include <cstdlib>

extern "C" {

long nautilus_std_rt_strtol(const char* str, const char** end, int base) noexcept {
	return std::strtol(str, const_cast<char**>(end), base);
}
long long nautilus_std_rt_strtoll(const char* str, const char** end, int base) noexcept {
	return std::strtoll(str, const_cast<char**>(end), base);
}
unsigned long nautilus_std_rt_strtoul(const char* str, const char** end, int base) noexcept {
	return std::strtoul(str, const_cast<char**>(end), base);
}
unsigned long long nautilus_std_rt_strtoull(const char* str, const char** end, int base) noexcept {
	return std::strtoull(str, const_cast<char**>(end), base);
}
float nautilus_std_rt_strtof(const char* str, const char** end) noexcept {
	return std::strtof(str, const_cast<char**>(end));
}
double nautilus_std_rt_strtod(const char* str, const char** end) noexcept {
	return std::strtod(str, const_cast<char**>(end));
}

} // extern "C"
