#include "nautilus/conversion/AttributeInference.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Operands.hpp"
#include "nautilus/nir/Semantics.hpp"
#include <algorithm>
#include <span>
#include <unordered_map>
#include <vector>

namespace nautilus::conversion {

using namespace nautilus::nir;

namespace {

constexpr uint32_t NO_READ = AttrNoArgRead | AttrNoOtherRead;
constexpr uint32_t NO_WRITE = AttrNoArgWrite | AttrNoOtherWrite;

/// What one function does on its own, before its callees are taken into account.
struct Local {
	bool reads = false;
	bool writes = false;
	bool mayThrow = false;
	bool loops = false;
	/// An indirect call or a call that does not resolve: nothing can be said.
	bool opaque = false;
	uint32_t firstCallee = 0, calleeCount = 0; // `Scratch::callees`: functions called through internal callees
};

bool divisorIsSafeConstant(const Module& m, std::span<const Inst> insts, const std::vector<uint8_t>& assigned,
                           const Inst& inst, bool isUnsigned, TypeId type) {
	Ref divisor = inst.b;
	if (!isConstRef(divisor)) {
		// an unassigned variable that holds a constant: `%1 = var 4:i64`
		if (divisor >= insts.size() || assigned[divisor] || insts[divisor].op != static_cast<uint16_t>(Op::Var)) {
			return false;
		}
		divisor = insts[divisor].a;
		if (!isConstRef(divisor)) {
			return false;
		}
	}
	return semantics::divisorIsAlwaysSafe(isUnsigned, type, m.consts.record(divisor).bits);
}

/// The arrays of one analysis, kept by the thread for the next one.
struct Scratch {
	std::vector<uint8_t> assigned, color;
	std::vector<uint32_t> succ; // two per block: its successors, NONE for none
	std::vector<std::pair<uint32_t, uint32_t>> stack;
	std::vector<Local> locals;
	std::vector<uint32_t> callees; // the callees of every function, one list after the other
	std::vector<uint32_t> index, low, sccStack, bits;
	std::vector<uint8_t> onStack;
	std::vector<std::pair<uint32_t, uint32_t>> work;
	std::vector<uint32_t> members, componentEnds; // the components, one after the other
	std::span<const uint32_t> calleesOf(const Local& local) const {
		return {callees.data() + local.firstCallee, local.calleeCount};
	}
};

/// What the extension operations of a function do: they never throw and always return, but they may access memory.
[[gnu::noinline, gnu::cold]] void addExtensionEffects(std::span<const Inst> insts, Local& local) {
	for (const auto& inst : insts) {
		if (inst.op < FIRST_EXTENSION_OP) {
			continue;
		}
		const auto* info = ext::ExtensionRegistry::instance().op(inst.op);
		const auto effects = info != nullptr ? info->effects : ext::EffectClass::ReadWrite;
		local.reads |= effects == ext::EffectClass::Read || effects == ext::EffectClass::ReadWrite;
		local.writes |= effects == ext::EffectClass::Write || effects == ext::EffectClass::ReadWrite;
	}
}

Local analyze(const Module& m, uint32_t f, Scratch& scratch) {
	Local local;
	auto& callees = scratch.callees;
	local.firstCallee = static_cast<uint32_t>(callees.size());
	const auto insts = m.functionInsts(f);
	const auto blocks = m.functionBlocks(f);
	const auto& rec = m.functions[f];

	// variables that an `assign` writes: a `var` of a constant that nothing assigns is a constant
	auto& assigned = scratch.assigned;
	assigned.assign(insts.size(), 0);
	for (const auto& inst : insts) {
		if (inst.op == static_cast<uint16_t>(Op::Assign) && inst.a < insts.size()) {
			assigned[inst.a] = 1;
		}
	}

	for (uint32_t i = 0; i < insts.size(); ++i) {
		const auto& inst = insts[i];
		switch (static_cast<Op>(inst.op)) {
		case Op::Load:
			local.reads = true;
			break;
		case Op::Store:
			local.writes = true;
			break;
		case Op::Div:
		case Op::Rem: {
			const auto type = static_cast<TypeId>(inst.type);
			if (nir::isChecked(inst.flags) && !semantics::isFloatType(type) &&
			    !divisorIsSafeConstant(m, insts, assigned, inst, nir::hasUnsignedBit(inst.flags), type)) {
				local.mayThrow = true;
			}
			break;
		}
		case Op::CallIndirect:
			local.opaque = true;
			break;
		case Op::Call: {
			if (inst.a >= m.callees.size()) {
				local.opaque = true;
				break;
			}
			const auto& callee = m.callees[inst.a];
			if (callee.kind == static_cast<uint8_t>(CalleeKind::Internal)) {
				if (local.calleeCount == 0 || callees.back() != callee.target) {
					callees.push_back(callee.target); // a repeated call adds nothing to the call graph
					++local.calleeCount;
				}
			} else {
				// external, imported and intrinsic callees are as declared
				local.reads |= (callee.attrs & NO_READ) != NO_READ;
				local.writes |= (callee.attrs & NO_WRITE) != NO_WRITE;
				local.mayThrow |= (callee.attrs & AttrNoUnwind) == 0;
				if ((callee.attrs & AttrWillReturn) == 0) {
					local.loops = true; // may not return: same consequence for the caller
				}
			}
			break;
		}
		default:
			break;
		}
	}

	// a loop is a back edge of a depth-first search of the blocks
	const uint32_t n = rec.blockCount;
	auto& succ = scratch.succ;
	succ.assign(size_t(n) * 2, NONE);
	for (uint32_t b = 0; b < n; ++b) {
		if (blocks[b].count == 0) {
			continue;
		}
		const auto ids = std::span<const uint32_t>(m.extra.data() + blocks[b].first, blocks[b].count);
		const auto& term = insts[ids.back()];
		if (term.op == static_cast<uint16_t>(Op::Br)) {
			succ[2 * b] = term.a;
		} else if (term.op == static_cast<uint16_t>(Op::CondBr)) {
			const uint32_t* list = m.extra.data() + term.c;
			succ[2 * b] = term.b;
			succ[2 * b + 1] = list[1 + list[1] + 1];
		}
	}
	enum : uint8_t { White, Grey, Black };
	auto& color = scratch.color;
	color.assign(n, White);
	auto& stack = scratch.stack;
	stack.clear();
	for (uint32_t start = 0; start < n && !local.loops; ++start) {
		if (color[start] != White) {
			continue;
		}
		stack.push_back({start, 0});
		color[start] = Grey;
		while (!stack.empty() && !local.loops) {
			auto& [b, next] = stack.back();
			if (next < 2) {
				const auto to = succ[2 * b + next++];
				if (to >= n) { // NONE too
					continue;
				}
				if (color[to] == Grey) {
					local.loops = true;
				} else if (color[to] == White) {
					color[to] = Grey;
					stack.push_back({to, 0});
				}
			} else {
				color[b] = Black;
				stack.pop_back();
			}
		}
		stack.clear();
	}
	return local;
}

} // namespace

InferenceStatistics inferAttributes(const Module& m, std::vector<FunctionRecord>& functions,
                                    std::vector<CalleeRecord>& callees) {
	InferenceStatistics stats;
	// only internal functions get attributes, and most modules have none: a single exported function
	if (std::none_of(functions.begin(), functions.end(), [](const FunctionRecord& record) {
		    return record.visibility == static_cast<uint8_t>(Visibility::Internal);
	    })) {
		return stats;
	}
	const uint32_t count = static_cast<uint32_t>(m.functions.size());
	static thread_local Scratch scratch;
	auto& locals = scratch.locals;
	locals.resize(count);
	scratch.callees.clear();
	for (uint32_t f = 0; f < count; ++f) {
		locals[f] = analyze(m, f, scratch);
	}
	if (extensionBits(m.insts) != 0) [[unlikely]] {
		for (uint32_t f = 0; f < count; ++f) {
			addExtensionEffects(m.functionInsts(f), locals[f]);
		}
	}

	// strongly connected components of the call graph (Tarjan, iterative); a component is complete when all of its
	// callees are, so the order of completion is the order of the analysis
	auto& index = scratch.index;
	auto& low = scratch.low;
	auto& onStack = scratch.onStack;
	auto& sccStack = scratch.sccStack;
	auto& work = scratch.work;
	auto& componentMembers = scratch.members;
	auto& componentEnds = scratch.componentEnds;
	auto& bits = scratch.bits;
	index.assign(count, NONE);
	low.assign(count, 0);
	onStack.assign(count, 0);
	sccStack.clear();
	componentMembers.clear();
	componentEnds.clear();
	uint32_t counter = 0;
	for (uint32_t root = 0; root < count; ++root) {
		if (index[root] != NONE) {
			continue;
		}
		work.assign(1, {root, 0});
		index[root] = low[root] = counter++;
		sccStack.push_back(root);
		onStack[root] = 1;
		while (!work.empty()) {
			auto& [f, next] = work.back();
			if (next < locals[f].calleeCount) {
				const auto to = scratch.callees[locals[f].firstCallee + next++];
				if (to >= count) {
					continue;
				}
				if (index[to] == NONE) {
					index[to] = low[to] = counter++;
					sccStack.push_back(to);
					onStack[to] = 1;
					work.push_back({to, 0});
				} else if (onStack[to]) {
					low[f] = std::min(low[f], index[to]);
				}
			} else {
				const auto done = f;
				work.pop_back();
				if (!work.empty()) {
					low[work.back().first] = std::min(low[work.back().first], low[done]);
				}
				if (low[done] == index[done]) {
					uint32_t member;
					do {
						member = sccStack.back();
						sccStack.pop_back();
						onStack[member] = 0;
						componentMembers.push_back(member);
					} while (member != done);
					componentEnds.push_back(static_cast<uint32_t>(componentMembers.size()));
				}
			}
		}
	}

	bits.assign(count, 0);
	uint32_t firstMember = 0;
	for (const auto end : componentEnds) {
		const auto members = std::span<const uint32_t>(componentMembers).subspan(firstMember, end - firstMember);
		firstMember = end;
		bool cyclic = members.size() > 1;
		if (!cyclic) {
			for (auto callee : scratch.calleesOf(locals[members[0]])) {
				cyclic |= callee == members[0];
			}
		}
		for (auto f : members) {
			if (functions[f].visibility == static_cast<uint8_t>(Visibility::Internal) &&
			    (functions[f].attrs & AttrDeclared) != 0) {
				// a declaration takes precedence over inference, also in a cycle and for an indirect call
				bits[f] = functions[f].attrs & GUARANTEE_MASK;
				++stats.declared;
				continue;
			}
			if (cyclic || locals[f].opaque) {
				bits[f] = 0;
				continue;
			}
			bool reads = locals[f].reads, writes = locals[f].writes, mayThrow = locals[f].mayThrow,
			     mayNotReturn = locals[f].loops;
			for (auto callee : scratch.calleesOf(locals[f])) {
				if (callee >= count) {
					reads = writes = mayThrow = mayNotReturn = true;
					continue;
				}
				reads |= (bits[callee] & NO_READ) != NO_READ;
				writes |= (bits[callee] & NO_WRITE) != NO_WRITE;
				mayThrow |= (bits[callee] & AttrNoUnwind) == 0;
				mayNotReturn |= (bits[callee] & AttrWillReturn) == 0;
			}
			bits[f] = (reads ? 0 : NO_READ) | (writes ? 0 : NO_WRITE) | (mayThrow ? 0u : uint32_t(AttrNoUnwind)) |
			          (mayNotReturn ? 0u : uint32_t(AttrWillReturn));
		}
		if (cyclic) {
			stats.cyclic += static_cast<uint32_t>(members.size());
		}
	}

	// store the bits on the internal functions and on every callee record that names one
	for (uint32_t f = 0; f < count; ++f) {
		auto& rec = functions[f];
		if (rec.visibility != static_cast<uint8_t>(Visibility::Internal)) {
			continue;
		}
		rec.attrs = (rec.attrs & ~GUARANTEE_MASK) | bits[f];
		++stats.functions;
		stats.noUnwind += (bits[f] & AttrNoUnwind) != 0;
		stats.willReturn += (bits[f] & AttrWillReturn) != 0;
	}
	for (auto& callee : callees) {
		if (callee.kind == static_cast<uint8_t>(CalleeKind::Internal) && callee.target < count &&
		    functions[callee.target].visibility == static_cast<uint8_t>(Visibility::Internal)) {
			callee.attrs = (callee.attrs & ~GUARANTEE_MASK) | bits[callee.target];
		}
	}
	return stats;
}

} // namespace nautilus::conversion
