// title: Opt-in passes: LICM & strength reduction
// description: Enable the two opt-in passes in the Passes menu, recompile, and watch their tabs appear with diffs.
#include <nautilus/Engine.hpp>
#include <nautilus/val.hpp>
#include <nautilus/val_ptr.hpp>

using namespace nautilus;

// This kernel is bait for the two opt-in optimization passes. Open the
// "Passes" menu, enable LICM and strength reduction, then recompile and
// compare the new pass tabs:
//
//   * `a * b + 42` never changes inside the loop
//     → loop-invariant code motion hoists it in front of the loop.
//   * `data[i]` computes `data + i * 8` in every iteration
//     → strength reduction advances a pointer by 8 instead.
//
// The common subexpression needs no pass: the conversion to SSA computes
// `value * value` once, as the "NIR (SSA)" tab shows.
void playground_register(engine::NautilusModule& m) {
	m.registerFunction<val<int64_t>(val<int64_t*>, val<int64_t>, val<int64_t>, val<int64_t>)>(
	    "optBait", [](val<int64_t*> data, val<int64_t> n, val<int64_t> a, val<int64_t> b) {
		    val<int64_t> acc = 0;
		    for (val<int64_t> i = 0; i < n; i++) {
			    // Loop-invariant: neither a nor b changes in the loop.
			    val<int64_t> invariant = a * b + 42;

			    // The address is base + index * 8.
			    val<int64_t> value = data[i];

			    // Common subexpression, twice in the same block.
			    val<int64_t> first = value * value + 1;
			    val<int64_t> second = value * value + 2;

			    acc += invariant + first * second;
		    }
		    return acc;
	    });
}
