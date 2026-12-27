// title: Opt-in passes: inlining, LICM & strength reduction
// description: Enable the opt-in passes in the "Passes & debug" menu, recompile, and watch their tabs appear with diffs.
#include <nautilus/Engine.hpp>
#include <nautilus/nautilus_function.hpp>
#include <nautilus/val.hpp>
#include <nautilus/val_ptr.hpp>

using namespace nautilus;

// This kernel is bait for three opt-in optimization passes. Open the
// "Passes & debug" menu, enable inlining, LICM and strength reduction, then
// recompile and compare the new pass tabs:
//
//   * `mix` is a function of its own, called in every iteration
//     → inlining replaces the call with its body.
//   * `a * b + 42` never changes inside the loop
//     → loop-invariant code motion hoists it in front of the loop.
//   * `data[i]` computes `data + i * 8` in every iteration
//     → strength reduction advances a pointer by 8 instead.
//
// The common subexpression needs no pass: the conversion to SSA computes
// `value * value` once, as the "NIR (SSA)" tab shows.
static auto mix = NautilusFunction {"mix", [](val<int64_t> value) {
	                                    val<int64_t> first = value * value + 1;
	                                    val<int64_t> second = value * value + 2;
	                                    return first * second;
                                    }};

void playground_register(engine::NautilusModule& m) {
	m.registerFunction<val<int64_t>(val<int64_t*>, val<int64_t>, val<int64_t>, val<int64_t>)>(
	    "optBait", [](val<int64_t*> data, val<int64_t> n, val<int64_t> a, val<int64_t> b) {
		    val<int64_t> acc = 0;
		    for (val<int64_t> i = 0; i < n; i++) {
			    // Loop-invariant: neither a nor b changes in the loop.
			    val<int64_t> invariant = a * b + 42;

			    // The address is base + index * 8.
			    acc += invariant + mix(data[i]);
		    }
		    return acc;
	    });
}
