#pragma once

#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <cstdint>
#include <memory>
#include <vector>

// Structured control flow from a control-flow graph. MSL has no `goto`, and a device compiler handles the divergence of
// threads best at structured branches, so both dialects are written with `if` and loops.
namespace nautilus::gpu::codegen {

/// A statement of the structured form. Blocks are block indices of the function.
struct Statement {
	enum class Kind : uint8_t {
		Code,   ///< the instructions of `block` without its terminator
		If,     ///< `body` or `otherwise` by the condition of the `condbr` that ends `block`
		Loop,   ///< repeats `body`, whose first block is `block`; ends only by a `Jump` out of it
		Scope,  ///< `body`, after which `block` follows: a `Jump` to `block` inside leaves the scope
		Jump,   ///< the edge from `from` to `block`
		Return, ///< the `ret` that ends `block`
	};
	Kind kind = Kind::Code;
	uint32_t block = nir::NONE;
	uint32_t from = nir::NONE;
	/// For a jump: which edge of a `condbr` it is (its two edges can have one target).
	bool falseEdge = false;
	std::vector<Statement> body, otherwise;

	// how the writer leaves scopes, computed by `resolveJumps`:

	/// Whether a jump ends this scope early, so that it needs a construct that `break` leaves.
	bool breakable = false;
	/// For a jump: what to write.
	enum class Exit : uint8_t {
		FallThrough, ///< nothing: the target is what follows
		Break,       ///< `break` out of the innermost loop or breakable scope
		Continue,    ///< `continue` the innermost loop
		Far,         ///< set the exit variable to `block + 1` and `break`; the constructs it passes check it
	};
	Exit exit = Exit::FallThrough;
	/// For a loop or a breakable scope: the far jumps that pass through its end, and how each goes on.
	struct Resume {
		uint32_t target = nir::NONE;
		Exit exit = Exit::Far;
	};
	std::vector<Resume> resumes;
};

/// The structured form of `fn`, or null if its control flow is irreducible (a loop with two entries).
std::unique_ptr<std::vector<Statement>> structurize(const passes::MutableFunction& fn, const passes::Cfg& cfg);

} // namespace nautilus::gpu::codegen
