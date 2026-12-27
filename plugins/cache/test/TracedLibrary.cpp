// A library with a traced function, in two builds: FACTOR is 2 or 3 (RebuiltApplication.cpp).
#include "nautilus/val.hpp"

using nautilus::val;

extern "C" __attribute__((visibility("default"))) void scale(const val<int64_t>& x, val<int64_t>& result) {
	result = x * val<int64_t>(int64_t {FACTOR});
}
