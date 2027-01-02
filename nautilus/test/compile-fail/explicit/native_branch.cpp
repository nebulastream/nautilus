// EXPECT-ERROR: operator bool
#include <nautilus/val.hpp>

nautilus::val<int> f(nautilus::val<int> x) {
	if (x > 0) {
		return x;
	}
	return -x;
}
