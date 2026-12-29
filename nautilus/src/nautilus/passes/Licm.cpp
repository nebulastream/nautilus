#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/Passes.hpp"
#include <algorithm>
#include <iterator>
#include <optional>
#include <utility>

namespace nautilus::passes {

using nir::NONE;
using nir::Op;
using nir::Ref;

namespace {

/// Whether the instruction may move to the preheader: it has a result, no effect, cannot throw, and reads no memory.
/// Loads, stores and calls with effects stay where they are (no alias analysis); a call with all the guarantee bits
/// of 13 §4.6.2 (`pure` and `noUnwind`) may be hoisted, as the freedom to optimize states.
bool hoistable(const MInst& mi, const nir::Module& m, bool useExtensionTraits) {
	const auto& inst = mi.inst;
	if (static_cast<nir::TypeId>(inst.type) == nir::TypeId::Void) {
		return false;
	}
	if (inst.op >= nir::FIRST_EXTENSION_OP) {
		auto* info = ext::ExtensionRegistry::instance().op(inst.op);
		return useExtensionTraits && info != nullptr && info->effects == ext::EffectClass::None &&
		       (info->traits & ext::TraitPure) != 0;
	}
	const auto* info = nir::coreOpInfo(inst.op);
	if (info == nullptr || (info->flags & (nir::OpTerminator | nir::OpPreSSAOnly)) != 0) {
		return false;
	}
	switch (static_cast<Op>(inst.op)) {
	case Op::BlockArg:
	case Op::Alloca:
	case Op::Load:
	case Op::Store:
	case Op::CallIndirect:
		return false;
	case Op::Div:
	case Op::Rem:
		// a float division never throws, and an integer one whose check was dropped cannot (13 §5.10)
		return !nir::isChecked(inst.flags);
	case Op::Call: {
		const auto& callee = m.callees[inst.a];
		return nir::attrsImply(callee.attrs, nir::GUARANTEE_MASK) && nir::callList(mi.list).unwind() == nir::NO_UNWIND;
	}
	default:
		return (info->flags & nir::OpPure) != 0;
	}
}

bool endsExtensionValues(const MInst& mi) {
	const auto* info = nir::isCoreOp(mi.inst.op) ? nullptr : ext::ExtensionRegistry::instance().op(mi.inst.op);
	return info != nullptr && (info->traits & ext::TraitEndsExtensionValues) != 0;
}

/// Moves every invariant instruction of the function into the preheader of the outermost loop it is invariant in.
/// Returns how many moved.
///
/// One scan in layout order does: a definition comes before its uses, so when the scan reaches an instruction it knows
/// where the definitions of its operands went.
size_t hoistInvariants(MutableFunction& fn, const nir::Module& m, bool useExtensionTraits) {
	const Cfg cfg(fn);
	const LoopNest nest(cfg);
	if (nest.loops.empty()) {
		return 0;
	}
	Preheaders preheaders(fn, nest);
	std::vector<char> possible(nest.loops.size());
	for (uint32_t l = 0; l < nest.loops.size(); ++l) {
		possible[l] = preheaders.possible(l);
	}
	const auto n = static_cast<uint32_t>(cfg.size());
	// the loops with an operation that ends the values of extension types: such a value would be live across it if it
	// was moved out
	std::vector<char> ends(nest.loops.size());
	for (uint32_t b = 0; b < n; ++b) {
		if (nest.loopOf[b] != NONE && std::ranges::any_of(fn.blocks[b].insts, endsExtensionValues)) {
			for (uint32_t l = nest.loopOf[b]; l != NONE && !ends[l]; l = nest.loops[l].parent) {
				ends[l] = 1;
			}
		}
	}
	// per loop, how many of it and the loops around it can have a preheader, and the innermost of those
	std::vector<uint32_t> possibleAround(nest.loops.size()), nearestPossible(nest.loops.size());
	for (uint32_t l = static_cast<uint32_t>(nest.loops.size()); l-- > 0;) {
		const uint32_t parent = nest.loops[l].parent;
		possibleAround[l] = (possible[l] ? 1 : 0) + (parent == NONE ? 0 : possibleAround[parent]);
		nearestPossible[l] = possible[l] ? l : parent == NONE ? NONE : nearestPossible[parent];
	}
	std::vector<uint32_t> definedIn(fn.nextUid, NONE); // the innermost loop that holds the definition of a value
	std::vector<std::vector<MInst>> hoisted(nest.loops.size());
	size_t total = 0;
	for (uint32_t b = 0; b < n; ++b) {
		const uint32_t innermost = nest.loopOf[b];
		auto& insts = fn.blocks[b].insts;
		if (innermost == NONE) {
			continue; // (its values are in no loop, as `definedIn` says)
		}
		size_t kept = 0;
		for (size_t i = 0; i < insts.size(); ++i) {
			uint32_t target = NONE;
			if (hoistable(insts[i], m, useExtensionTraits)) {
				// the innermost loop the instruction varies in: every loop around that one has the operand too
				const bool extension = nir::isExtension(static_cast<nir::TypeId>(insts[i].inst.type));
				const uint32_t varies = nest.innermostAround(innermost, [&](uint32_t l) {
					bool invariant = !(extension && ends[l]);
					forEachValue(std::as_const(insts[i]), [&](const Ref& r) {
						invariant = invariant && !(nir::isValueRef(r) && nest.containsLoop(l, definedIn[r]));
					});
					return !invariant;
				});
				// the outermost loop inside that one that can have a preheader: the one such loop around the
				// innermost loop that has exactly one of them between itself and `varies`
				const uint32_t outside = varies == NONE ? 0 : possibleAround[varies];
				if (possibleAround[innermost] > outside) {
					target = nearestPossible[nest.innermostAround(
					    innermost, [&](uint32_t l) { return possibleAround[l] <= outside + 1; })];
				}
			}
			if (target != NONE) {
				definedIn[insts[i].uid] = nest.loops[target].parent;
				hoisted[target].push_back(std::move(insts[i]));
				++total;
				continue;
			}
			definedIn[insts[i].uid] = innermost;
			if (kept != i) {
				insts[kept] = std::move(insts[i]);
			}
			++kept;
		}
		insts.resize(kept);
	}
	for (uint32_t l = 0; l < nest.loops.size(); ++l) {
		if (!hoisted[l].empty()) {
			auto& insts = fn.blocks[preheaders.of(l)].insts;
			insts.insert(insts.end() - 1, std::make_move_iterator(hoisted[l].begin()),
			             std::make_move_iterator(hoisted[l].end()));
		}
	}
	preheaders.place();
	return total;
}

class LicmPass final : public Pass {
public:
	[[nodiscard]] std::string_view name() const override {
		return "licm";
	}

	std::optional<nir::Module> run(const nir::Module& in, PassContext& context) override {
		std::vector<std::optional<MutableFunction>> changed(in.functions.size());
		const bool useExtensionTraits = context.options.getOptionOrDefault("ir.extensionTraits", true);
		size_t total = 0;
		for (uint32_t f = 0; f < in.functions.size(); ++f) {
			if (hasBackEdge(in, f)) {
				auto fn = decode(in, f);
				if (const size_t n = hoistInvariants(fn, in, useExtensionTraits); n != 0) {
					total += n;
					changed[f] = std::move(fn);
				}
			}
		}
		if (total == 0) {
			return std::nullopt;
		}
		nir::Module out = copyForRewrite(in);
		for (uint32_t f = 0; f < in.functions.size(); ++f) {
			if (changed[f]) {
				encode(*changed[f], out);
			} else {
				copyFunction(in, f, out);
			}
		}
		context.changes = total;
		return out;
	}
};

} // namespace

std::unique_ptr<Pass> makeLicmPass() {
	return std::make_unique<LicmPass>();
}

} // namespace nautilus::passes
