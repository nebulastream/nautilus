// EXPECT-SUCCESS
#include <nautilus/control_flow.hpp>
#include <nautilus/select.hpp>
#include <nautilus/static.hpp>
#include <nautilus/val.hpp>

using namespace nautilus;

val<int> f(val<int> x, val<bool> flag) {
	val<int> sum = 0;
	For(val<int>(0), x, [&](val<int> i) {
		If(i == 7 || !flag, [&] { Break(); });
		for (static_val<int> k = 0; k < 4; ++k) {
			sum = sum + select(i > k && flag, i, val<int>(0));
		}
	});
	While([&] { return sum > 100; }, [&] { sum = sum - 100; });
	return sum;
}
