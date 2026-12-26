// Smoke fixture: a constant-fed branch. The conversion to SSA folds the compare
// and drops the dead arm, so the traced and the converted module differ visibly.
#include <nautilus/Engine.hpp>
#include <nautilus/val.hpp>

using namespace nautilus;

void playground_register(engine::NautilusModule& m) {
	m.registerFunction<val<int32_t>(val<int32_t>)>("constantBranch", [](val<int32_t> x) {
		val<int32_t> threshold = 2 + 3; // folds to a constant
		val<int32_t> result = 0;
		if (threshold > 4) { // always true after folding
			result = x + 1;
		} else {
			result = x - 1;
		}
		return result;
	});
}
