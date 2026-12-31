#include "BindingContext.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <algorithm>
#include <map>
#include <numeric>
#include <set>
#include <string>
#include <utility>

namespace nautilus::aot {

namespace {

using namespace passes;

using nir::CalleeKind;
using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;

constexpr uint64_t ADDRESS_SIZE = 8;

MInst makeInst(Op op, TypeId type, uint32_t a, uint32_t b, uint32_t uid) {
	MInst mi;
	mi.inst.op = static_cast<uint16_t>(op);
	mi.inst.type = static_cast<uint8_t>(type);
	mi.inst.a = a;
	mi.inst.b = b;
	mi.uid = uid;
	return mi;
}

/// What the functions of a module say about bindings.
struct Uses {
	/// The function uses a binding, or calls one that does.
	std::vector<char> needed;
	/// A `funcaddr` names the function.
	std::vector<char> addressTaken;
};

Uses usesOf(const nir::Module& m) {
	const auto n = m.functions.size();
	Uses uses {std::vector<char>(n, 0), std::vector<char>(n, 0)};
	std::vector<std::vector<uint32_t>> callers(n);
	std::vector<uint32_t> work;
	for (uint32_t f = 0; f < n; ++f) {
		for (const auto& inst : m.functionInsts(f)) {
			const auto op = static_cast<Op>(inst.op);
			if (op == Op::BindAddr && !uses.needed[f]) {
				uses.needed[f] = 1;
				work.push_back(f);
			} else if (op == Op::Call || op == Op::FuncAddr) {
				const auto& callee = m.callees[inst.a];
				if (callee.kind != static_cast<uint8_t>(CalleeKind::Internal)) {
					continue;
				}
				if (op == Op::Call) {
					callers[callee.target].push_back(f);
				} else {
					uses.addressTaken[callee.target] = 1;
				}
			}
		}
	}
	while (!work.empty()) {
		const auto f = work.back();
		work.pop_back();
		for (const auto caller : callers[f]) {
			if (!uses.needed[caller]) {
				uses.needed[caller] = 1;
				work.push_back(caller);
			}
		}
	}
	return uses;
}

class Rewriter {
public:
	Rewriter(const nir::Module& in, nir::Module& out, const Uses& uses, const std::vector<uint32_t>& fields)
	    : in_(in), out_(out), uses_(uses), slotOf_(in.bindings.size()) {
		for (uint32_t slot = 0; slot < fields.size(); ++slot) {
			slotOf_[fields[slot]] = slot;
		}
		// in place, so that no entry is left that calls a function in another way than it is now
		for (uint32_t c = 0; c < in.callees.size(); ++c) {
			auto& callee = out.callees[c];
			if (callee.kind != static_cast<uint8_t>(CalleeKind::Internal) || !hasParameter(callee.target)) {
				continue;
			}
			if (uses.needed[callee.target]) {
				callee.attrs &= ~static_cast<uint32_t>(nir::AttrNoArgRead);
			}
			callee.signature = withParameter(callee.signature);
		}
		out.rebuildIndexes();
	}

	[[nodiscard]] bool hasParameter(uint32_t f) const {
		return uses_.needed[f] || in_.functions[f].visibility == static_cast<uint8_t>(nir::Visibility::Exported);
	}

	/// Function `f` of the input, with the parameter or without.
	MutableFunction rewrite(uint32_t f, bool withParameter) {
		auto fn = decode(in_, f);
		uint32_t context = NONE;
		if (withParameter) {
			context = addParameter(fn);
			// what the function reads through the new parameter
			if (uses_.needed[f]) {
				fn.record.attrs &= ~static_cast<uint32_t>(nir::AttrNoArgRead);
			}
		}
		std::map<uint32_t, uint32_t> addresses; // binding index to the uid of the loaded address
		std::vector<Ref> replaced(fn.nextUid, NONE);
		for (auto& block : fn.blocks) {
			std::erase_if(block.insts, [&](const MInst& mi) {
				if (mi.inst.op != static_cast<uint16_t>(Op::BindAddr)) {
					return false;
				}
				const auto [it, added] = addresses.try_emplace(mi.inst.a, 0);
				if (added) {
					it->second = fn.freshUid();
				}
				replaced[mi.uid] = it->second;
				return true;
			});
			passParameter(fn, block, context);
		}
		std::vector<MInst> loads;
		for (const auto& [binding, uid] : addresses) {
			Ref from = context;
			if (const auto slot = slotOf_[binding]; slot != 0) {
				const auto offset =
				    out_.consts.intern(TypeId::I64, nir::Provenance::Literal, uint64_t {slot} * ADDRESS_SIZE);
				loads.push_back(makeInst(Op::Add, TypeId::Ptr, context, offset, fn.freshUid()));
				from = loads.back().uid;
			}
			loads.push_back(makeInst(Op::Load, TypeId::Ptr, from, 0, uid));
		}
		auto& entry = fn.blocks.front();
		entry.insts.insert(entry.insts.begin() + entry.argCount(), loads.begin(), loads.end());
		if (!addresses.empty()) {
			replaced.resize(fn.nextUid, NONE);
			substitute(fn, replaced);
		}
		return fn;
	}

	/// The functions that get the parameter although their address is taken, and their copies without it, which the
	/// address is then of.
	std::map<uint32_t, uint32_t> copies;

private:
	uint32_t withParameter(uint32_t signature) {
		const auto old = in_.signatures[signature];
		std::vector<nir::TypeWord> parameters {static_cast<nir::TypeWord>(TypeId::Ptr)};
		for (uint32_t i = 0; i < old.paramCount; ++i) {
			parameters.push_back(in_.paramType(old, i));
		}
		return out_.internSignature(old.result, parameters);
	}

	/// The uid of the new first parameter.
	uint32_t addParameter(MutableFunction& fn) {
		fn.record.signature = withParameter(fn.record.signature);
		const auto uid = fn.freshUid();
		const auto parameter = makeInst(Op::BlockArg, TypeId::Ptr, 0, 0, uid);
		auto& entry = fn.blocks.front();
		bool isTarget = false;
		for (const auto& block : fn.blocks) {
			forEachSuccessor(block, [&](uint32_t target) { isTarget = isTarget || target == entry.uid; });
		}
		if (!isTarget) {
			entry.insts.insert(entry.insts.begin(), parameter);
			for (uint32_t i = 1; i < entry.argCount(); ++i) {
				entry.insts[i].inst.a = i;
			}
			return uid;
		}
		// the entry is the header of a loop: its arguments are not only the parameters
		MBlock first;
		first.uid = fn.freshBlockUid();
		first.insts.push_back(parameter);
		auto jump = makeInst(Op::Br, TypeId::Void, entry.uid, 0, fn.freshUid());
		jump.list.push_back(entry.argCount());
		for (uint32_t i = 0; i < entry.argCount(); ++i) {
			first.insts.push_back(
			    makeInst(Op::BlockArg, static_cast<TypeId>(entry.insts[i].inst.type), i + 1, 0, fn.freshUid()));
			jump.list.push_back(first.insts.back().uid);
		}
		first.insts.push_back(std::move(jump));
		fn.blocks.insert(fn.blocks.begin(), std::move(first));
		return uid;
	}

	/// Gives the calls in `block` what the functions they call now take.
	void passParameter(MutableFunction& fn, MBlock& block, uint32_t context) {
		for (size_t i = 0; i < block.insts.size(); ++i) {
			const auto op = static_cast<Op>(block.insts[i].inst.op);
			if (op != Op::Call && op != Op::FuncAddr) {
				continue;
			}
			const auto index = block.insts[i].inst.a;
			const auto& callee = in_.callees[index];
			if (callee.kind != static_cast<uint8_t>(CalleeKind::Internal) || !hasParameter(callee.target)) {
				continue;
			}
			if (op == Op::FuncAddr) {
				auto copy = callee;
				copy.target = copies.at(callee.target);
				block.insts[i].inst.a = out_.internCallee(copy);
				continue;
			}
			auto argument = context;
			if (argument == NONE) {
				// an exported function that does not use what it is given
				auto null = makeInst(Op::PtrConst, TypeId::Ptr, NONE, 0, fn.freshUid());
				null.location = block.insts[i].location;
				null.region = block.insts[i].region;
				argument = null.uid;
				block.insts.insert(block.insts.begin() + static_cast<std::ptrdiff_t>(i), std::move(null));
				++i;
			}
			auto& call = block.insts[i];
			++call.list[0];
			call.list.insert(call.list.begin() + 1, argument);
		}
	}

	const nir::Module& in_;
	nir::Module& out_;
	const Uses& uses_;
	std::vector<uint32_t> slotOf_;
};

} // namespace

BindingContext bindingsToContext(const nir::Module& in) {
	BindingContext result;
	result.fields.resize(in.bindings.size());
	std::iota(result.fields.begin(), result.fields.end(), 0);
	std::sort(result.fields.begin(), result.fields.end(),
	          [&](uint32_t a, uint32_t b) { return in.name(in.bindings[a].nameId) < in.name(in.bindings[b].nameId); });
	const auto uses = usesOf(in);
	const auto n = static_cast<uint32_t>(in.functions.size());
	for (uint32_t f = 0; f < n; ++f) {
		if (uses.needed[f] && uses.addressTaken[f]) {
			result.refused.push_back(f);
		}
	}
	if (!result.refused.empty()) {
		return result;
	}

	auto& out = result.module;
	out = copyForRewrite(in);
	Rewriter rewriter(in, out, uses, result.fields);
	uint32_t next = n;
	for (uint32_t f = 0; f < n; ++f) {
		if (uses.addressTaken[f] && rewriter.hasParameter(f)) {
			rewriter.copies.emplace(f, next++);
		}
	}
	for (uint32_t f = 0; f < n; ++f) {
		encode(rewriter.rewrite(f, rewriter.hasParameter(f)), out);
	}
	std::set<std::string_view> taken;
	for (const auto& function : in.functions) {
		taken.insert(in.name(function.nameId));
	}
	for (const auto& [f, copy] : rewriter.copies) {
		auto fn = rewriter.rewrite(f, false);
		auto name = std::string(in.name(in.functions[f].nameId)) + "_by_address";
		while (taken.contains(name)) {
			name += "_";
		}
		fn.record.nameId = out.internName(name);
		fn.record.visibility = static_cast<uint8_t>(nir::Visibility::Internal);
		encode(fn, out);
	}
	for (auto& debug : out.debugFunctions) {
		debug.paramCount = 0; // the names are those of the old parameters
	}
	return result;
}

} // namespace nautilus::aot
