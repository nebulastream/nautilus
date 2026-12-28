#include "nautilus/passes/FunctionSlice.hpp"
#include "nautilus/passes/ConstantFold.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <stdexcept>
#include <string>
#include <vector>

namespace nautilus::passes {

namespace {

/// The bit pattern of @p value in a constant of @p type.
uint64_t bitsOf(nir::TypeId type, int64_t value) {
	const auto bits = static_cast<uint64_t>(value);
	switch (type) {
	case nir::TypeId::Bool:
		return bits != 0 ? 1 : 0;
	case nir::TypeId::I8:
		return bits & 0xFFu;
	case nir::TypeId::I16:
		return bits & 0xFFFFu;
	case nir::TypeId::I32:
		return bits & 0xFFFFFFFFu;
	default:
		return bits;
	}
}

} // namespace

nir::Module sliceFunction(const nir::Module& in, uint32_t root, std::span<const BoundParameter> bound,
                          SliceReport* report) {
	if (root >= in.functions.size()) {
		throw std::invalid_argument("sliceFunction: the module has no function " + std::to_string(root));
	}
	for (const auto& record : in.functions) {
		if (record.level != static_cast<uint8_t>(nir::Level::SSA)) {
			throw std::invalid_argument("sliceFunction: the module is not SSA-level");
		}
	}
	nir::Module out = copyForRewrite(in);
	std::vector<MutableFunction> functions;
	functions.reserve(in.functions.size());
	for (uint32_t f = 0; f < in.functions.size(); ++f) {
		functions.push_back(decode(in, f));
	}

	FoldReport folded;
	if (!bound.empty()) {
		auto& function = functions[root];
		const auto& signature = in.signatures[function.record.signature];
		std::vector<nir::Ref> replacement(function.nextUid, nir::NONE);
		const auto& entry = function.blocks.front();
		for (const auto& binding : bound) {
			if (binding.parameter >= signature.paramCount || binding.parameter >= entry.insts.size()) {
				throw std::invalid_argument("sliceFunction: there is no parameter " +
				                            std::to_string(binding.parameter));
			}
			const auto type = nir::typeOf(in.paramType(signature, binding.parameter));
			if (type != nir::TypeId::Bool && !nir::isInteger(type)) {
				throw std::invalid_argument("sliceFunction: parameter " + std::to_string(binding.parameter) +
				                            " is not an integer");
			}
			const auto& argument = entry.insts[binding.parameter];
			if (argument.inst.op != static_cast<uint16_t>(nir::Op::BlockArg)) {
				throw std::invalid_argument("sliceFunction: the entry block does not declare parameter " +
				                            std::to_string(binding.parameter));
			}
			replacement[argument.uid] = out.consts.intern(type, nir::Provenance::Literal, bitsOf(type, binding.value));
		}
		// A branch to the entry block makes its arguments the values of a loop, which the argument of a call is only
		// the first of.
		bool entryIsTarget = false;
		for (const auto& block : function.blocks) {
			forEachSuccessor(block, [&](uint32_t uid) { entryIsTarget = entryIsTarget || uid == entry.uid; });
		}
		if (!entryIsTarget) {
			substitute(function, replacement);
			folded = foldConstants(function, out);
		}
	}

	// Only the root stays exported, so that the functions it does not reach go; if nothing can go (the module has
	// debug sections, or the root reaches everything) the module keeps the functions it has, as they are.
	std::vector<uint8_t> visibility(functions.size());
	const std::string rootName(in.name(in.functions[root].nameId));
	for (uint32_t f = 0; f < functions.size(); ++f) {
		visibility[f] = functions[f].record.visibility;
		if (f != root) {
			functions[f].record.visibility = static_cast<uint8_t>(nir::Visibility::Internal);
		}
	}
	const auto exported = functions[root].record.visibility;
	functions[root].record.visibility = static_cast<uint8_t>(nir::Visibility::Exported);
	const bool removed = removeUnreachableFunctions(functions, out);
	uint32_t newRoot = root;
	if (removed) {
		for (uint32_t f = 0; f < functions.size(); ++f) {
			if (out.name(functions[f].record.nameId) == rootName) {
				newRoot = f;
			}
		}
		functions[newRoot].record.visibility = exported;
	} else {
		for (uint32_t f = 0; f < functions.size(); ++f) {
			functions[f].record.visibility = visibility[f];
		}
	}
	for (const auto& function : functions) {
		encode(function, out);
	}
	if (report != nullptr) {
		report->root = newRoot;
		report->foldedValues = folded.values;
		report->foldedBranches = folded.branches;
	}
	return out;
}

} // namespace nautilus::passes
