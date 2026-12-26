// title: Constant branch folding
// description: The condition folds to a constant and a whole branch dies — compare the traced NIR with the NIR after the conversion to SSA.
#include <nautilus/Engine.hpp>
#include <nautilus/val.hpp>

using namespace nautilus;

void playground_register(engine::NautilusModule& m) {
	m.registerFunction<val<int32_t>(val<int32_t>)>("constantBranch", [](val<int32_t> x) {
		val<int32_t> threshold = 2 + 3; // folds to a constant
		val<int32_t> result = 0;
		if (threshold > 4) { // always true
			result = x + 1;
		} else {
			result = x - 1; // dead — the conversion to SSA drops this branch
		}
		return result;
	});
}
