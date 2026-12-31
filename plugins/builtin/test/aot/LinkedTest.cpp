// Calls the functions of Generator.cpp and links nothing of Nautilus but its runtime libraries.
#include "nautilus/exceptions/ArithmeticException.hpp"
#include "wide.h"
#include <cstdio>

int main() {
	constexpr int64_t big = int64_t(1) << 60;
	bool passed = wide_scale(big, 100, 50) == 2 * big && wide_rest(big, 100, 7) == int64_t(__int128(big) * 100 % 7);
	try {
		wide_scale(1, 1, 0);
		passed = false;
	} catch (const nautilus::ArithmeticException&) {
	}
	std::puts(passed ? "aot: all checks passed" : "FAILED");
	return passed ? 0 : 1;
}
