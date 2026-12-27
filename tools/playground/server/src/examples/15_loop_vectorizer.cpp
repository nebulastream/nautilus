// title: Loop vectorizer: filter & append
// description: Enable "Loop vectorization" in the "Passes & debug" menu: the pass turns a scalar loop over columns into vector code.
#include <nautilus/Engine.hpp>
#include <nautilus/simd/plugin.hpp> // nautilus-simd plugin
#include <nautilus/val.hpp>

using namespace nautilus;

// An ordinary scalar loop: copy the values below a limit to an output column.
// Its branch is hard to predict, which is where vectors pay off most.
//
// Enable "Loop vectorization" (simd.vectorize) and recompile with the MLIR or
// AsmJit backend:
//
//   * "NIR after simd.vectorize" holds two loops: one over vectors of rows, whose branch
//     has become a mask, and the scalar one for the remaining rows.
//   * "NIR (legalized)" and the backend tabs show the instructions of the CPU
//     of the playground's server that the vectors are compiled to.
//   * Statistics → irPasses → simd.vectorize.decisions says for each loop what
//     was done, or why not.
//
// The "SIMD plugin" example writes vector code by hand instead.
void playground_register(engine::NautilusModule& m) {
	m.registerFunction<val<int64_t>(val<int32_t*>, val<int32_t*>, val<int64_t>, val<int32_t>)>(
	    "selectBelow", [](val<int32_t*> in, val<int32_t*> out, val<int64_t> n, val<int32_t> limit) {
		    val<int64_t> kept = 0;
		    for (val<int64_t> i = 0; i < n; i = i + 1) {
			    val<int32_t> x = in[i];
			    if (x < limit) {
				    out[kept] = x;
				    kept = kept + 1;
			    }
		    }
		    return kept;
	    });
}
