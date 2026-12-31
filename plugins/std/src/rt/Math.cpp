#include "rt/StdRuntime.hpp"
#include <cmath>

extern "C" {

int nautilus_std_rt_fpclassify(double x) noexcept {
	return std::fpclassify(x);
}
bool nautilus_std_rt_isfinite(double x) noexcept {
	return std::isfinite(x);
}
bool nautilus_std_rt_isinf(double x) noexcept {
	return std::isinf(x);
}
bool nautilus_std_rt_isnan(double x) noexcept {
	return std::isnan(x);
}
bool nautilus_std_rt_isnormal(double x) noexcept {
	return std::isnormal(x);
}
bool nautilus_std_rt_signbit(double x) noexcept {
	return std::signbit(x);
}
bool nautilus_std_rt_isgreater(double x, double y) noexcept {
	return std::isgreater(x, y);
}
bool nautilus_std_rt_isgreaterequal(double x, double y) noexcept {
	return std::isgreaterequal(x, y);
}
bool nautilus_std_rt_isless(double x, double y) noexcept {
	return std::isless(x, y);
}
bool nautilus_std_rt_islessequal(double x, double y) noexcept {
	return std::islessequal(x, y);
}
bool nautilus_std_rt_islessgreater(double x, double y) noexcept {
	return std::islessgreater(x, y);
}
bool nautilus_std_rt_isunordered(double x, double y) noexcept {
	return std::isunordered(x, y);
}

} // extern "C"
