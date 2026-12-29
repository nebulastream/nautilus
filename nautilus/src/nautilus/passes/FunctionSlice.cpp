#include "nautilus/passes/FunctionSlice.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <atomic>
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

/// Whether a call or a function address in @p in names function @p root from the root itself or from a function it
/// reaches. Such a call arrives in the code of the root without passing the guard of a handle.
bool reachesItself(const nir::Module& in, uint32_t root) {
	bool named = false;
	for (const auto& callee : in.callees) {
		named = named || (callee.kind == static_cast<uint8_t>(nir::CalleeKind::Internal) && callee.target == root);
	}
	if (!named) {
		return false; // the usual case, without a look at the code
	}
	std::vector<char> seen(in.functions.size(), 0);
	std::vector<uint32_t> work {root};
	while (!work.empty()) {
		const auto function = decode(in, work.back());
		work.pop_back();
		for (const auto& block : function.blocks) {
			for (const auto& mi : block.insts) {
				const auto op = static_cast<nir::Op>(mi.inst.op);
				if (op != nir::Op::Call && op != nir::Op::FuncAddr) {
					continue;
				}
				const auto& callee = in.callees[mi.inst.a];
				if (callee.kind != static_cast<uint8_t>(nir::CalleeKind::Internal)) {
					continue;
				}
				if (callee.target == root) {
					return true;
				}
				if (seen[callee.target] == 0) {
					seen[callee.target] = 1;
					work.push_back(callee.target);
				}
			}
		}
	}
	return false;
}

/// Specializes @p function, function @p root of @p in, for @p constraints; @p out has the tables.
FoldReport specialize(MutableFunction& function, const nir::Module& in, uint32_t root, nir::Module& out,
                      std::span<const ParameterConstraint> constraints) {
	FoldReport report;
	if (constraints.empty()) {
		return report;
	}
	const auto& signature = in.signatures[function.record.signature];
	std::vector<nir::Ref> replacement(function.nextUid, nir::NONE);
	std::vector<ParameterConstraint> ranges;
	const auto& entry = function.blocks.front();
	bool constants = false;
	for (const auto& constraint : constraints) {
		if (constraint.parameter >= signature.paramCount || constraint.parameter >= entry.insts.size()) {
			throw std::invalid_argument("sliceFunction: there is no parameter " + std::to_string(constraint.parameter));
		}
		const auto type = nir::typeOf(in.paramType(signature, constraint.parameter));
		if (type != nir::TypeId::Bool && !nir::isInteger(type)) {
			throw std::invalid_argument("sliceFunction: parameter " + std::to_string(constraint.parameter) +
			                            " is not an integer");
		}
		const auto& argument = entry.insts[constraint.parameter];
		if (argument.inst.op != static_cast<uint16_t>(nir::Op::BlockArg)) {
			throw std::invalid_argument("sliceFunction: the entry block does not declare parameter " +
			                            std::to_string(constraint.parameter));
		}
		if (constraint.isConstant()) {
			replacement[argument.uid] = out.consts.intern(type, nir::Provenance::Literal, bitsOf(type, constraint.low));
			constants = true;
		} else if (constraint.low < constraint.high) {
			ranges.push_back(constraint);
		}
	}
	// A branch to the entry block makes its arguments the values of a loop, which the argument of a call is only the
	// first of.
	for (const auto& block : function.blocks) {
		bool entryIsTarget = false;
		forEachSuccessor(block, [&](uint32_t uid) { entryIsTarget = entryIsTarget || uid == entry.uid; });
		if (entryIsTarget) {
			return report;
		}
	}
	// A function that calls itself, directly or through others, or whose address is taken on the way, would enter the
	// specialized code with arguments that no guard has checked: the slice has one copy of the root.
	if (reachesItself(in, root)) {
		return report;
	}
	if (constants) {
		substitute(function, replacement);
		report += foldConstants(function, out);
	}
	if (const auto folder = rangeFolder(); folder != nullptr && !ranges.empty()) {
		report += folder(function, out, ranges);
	}
	return report;
}

void checkModule(const nir::Module& in, uint32_t root) {
	if (root >= in.functions.size()) {
		throw std::invalid_argument("sliceFunction: the module has no function " + std::to_string(root));
	}
	for (const auto& record : in.functions) {
		if (record.level != static_cast<uint8_t>(nir::Level::SSA)) {
			throw std::invalid_argument("sliceFunction: the module is not SSA-level");
		}
	}
}

std::atomic<RangeFolder> registeredRangeFolder {nullptr};

} // namespace

void setRangeFolder(RangeFolder folder) noexcept {
	registeredRangeFolder.store(folder, std::memory_order_release);
}

RangeFolder rangeFolder() noexcept {
	return registeredRangeFolder.load(std::memory_order_acquire);
}

uint32_t decisiveConstraints(const nir::Module& in, uint32_t root, std::span<const ParameterConstraint> constraints) {
	checkModule(in, root);
	if (constraints.empty()) {
		return 0;
	}
	if (constraints.size() > 32) {
		throw std::invalid_argument("decisiveConstraints: more than 32 constraints");
	}
	nir::Module out = copyForRewrite(in); // (only its constant pool is used)
	const MutableFunction decoded = decode(in, root);
	const auto decisionsOf = [&](std::span<const ParameterConstraint> subset) {
		MutableFunction function = decoded;
		return specialize(function, in, root, out, subset).decisions;
	};
	const auto all = decisionsOf(constraints);
	uint32_t decisive = 0;
	std::vector<ParameterConstraint> others;
	for (size_t i = 0; all != 0 && i < constraints.size(); ++i) {
		others.assign(constraints.begin(), constraints.end());
		others.erase(others.begin() + static_cast<ptrdiff_t>(i));
		if (decisionsOf(others) < all) {
			decisive |= 1u << i;
		}
	}
	return decisive;
}

nir::Module sliceFunction(const nir::Module& in, uint32_t root, std::span<const ParameterConstraint> constraints,
                          SliceReport* report) {
	checkModule(in, root);
	nir::Module out = copyForRewrite(in);
	std::vector<MutableFunction> functions;
	functions.reserve(in.functions.size());
	for (uint32_t f = 0; f < in.functions.size(); ++f) {
		functions.push_back(decode(in, f));
	}
	const FoldReport folded = specialize(functions[root], in, root, out, constraints);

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
		report->folded = folded;
	}
	return out;
}

} // namespace nautilus::passes
