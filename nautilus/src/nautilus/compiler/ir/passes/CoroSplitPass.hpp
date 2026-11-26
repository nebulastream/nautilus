#pragma once

#include "nautilus/compiler/ir/passes/IRPass.hpp"

namespace nautilus::compiler::ir {

/**
 * @brief Lowers traced coroutine functions (`coroutine = "true"`) into resumable
 * middle-end Nautilus IR state machines (`void step(void* framePtr)`).
 *
 * Promotes stack allocations (`AllocaOperation`), entry parameters, and SSA values
 * whose post-split uses are no longer dominated by their definition into a compact
 * 8-byte-aligned coroutine frame compatible with `std::coroutine_handle<>`.
 * Because the output is pure standard Nautilus IR with zero external helper symbol
 * dependencies, every compilation backend (`mlir`, `asmjit`, `tbc`, `bc`, `cpp`)
 * and tiered promotion (`bc`/`asmjit` -> `mlir`) executes coroutines identically.
 */
class CoroSplitPass final : public IRPass {
public:
	bool apply(IRGraph& ir) override;

	[[nodiscard]] std::string getName() const override {
		return "coroSplit";
	}
};

} // namespace nautilus::compiler::ir
