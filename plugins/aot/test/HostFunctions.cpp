#include "HostFunctions.h"
#include <stdexcept>

int64_t aot_test_calls = 0;

int64_t aot_test_add(int64_t a, int64_t b) {
	++aot_test_calls;
	return a + b;
}

int64_t aot_test_checked(int64_t value) {
	if (value < 0) {
		throw std::out_of_range("negative");
	}
	return value;
}

int32_t twice(int32_t value) {
	return 2 * value;
}
