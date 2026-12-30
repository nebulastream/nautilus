#include "nautilus/passes/MutableFunction.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include <algorithm>
#include <span>
#include <stdexcept>
#include <string>

namespace nautilus::passes {

using nir::Inst;
using nir::NONE;
using nir::Op;
using nir::Ref;

uint16_t MBlock::argCount() const {
	uint16_t n = 0;
	while (n < insts.size() && insts[n].inst.op == static_cast<uint16_t>(Op::BlockArg)) {
		++n;
	}
	return n;
}

size_t MutableFunction::instCount() const {
	size_t n = 0;
	for (const auto& b : blocks) {
		n += b.insts.size();
	}
	return n;
}

std::vector<uint32_t> MutableFunction::blockIndex() const {
	std::vector<uint32_t> index(nextBlockUid, NONE);
	for (uint32_t i = 0; i < blocks.size(); ++i) {
		index[blocks[i].uid] = i;
	}
	return index;
}

size_t listLength(const Inst& inst, const uint32_t* extra) {
	if (inst.op >= nir::FIRST_EXTENSION_OP) {
		auto* info = ext::ExtensionRegistry::instance().op(inst.op);
		if (info != nullptr && info->shape.c == ext::FieldKind::List) {
			return 1 + extra[inst.c];
		}
		return 0;
	}
	const uint32_t* l = extra + inst.c;
	switch (static_cast<Op>(inst.op)) {
	case Op::Call:
		return 1 + l[0] + 2;
	case Op::CallIndirect:
		return 1 + l[0] + 3;
	case Op::Br:
		return 1 + l[0];
	case Op::CondBr:
		return nir::condBrList(l).size();
	default:
		return 0;
	}
}

nir::Module copyForRewrite(const nir::Module& in) {
	nir::Module out = in.copyTables();
	// the signatures keep their parameter types in `extra`, which does not come along with the tables
	for (auto& sig : out.signatures) {
		const auto words = std::span<const uint32_t>(in.extra.data() + sig.paramTypes, sig.paramCount);
		sig.paramTypes = sig.paramCount == 0 ? 0 : out.addExtra(words);
	}
	// (the signatures are interned by their types, not by where these are)
	if (!out.copyIndexes(in)) {
		out.rebuildIndexes();
	}
	out.debugInstLocations.clear();
	out.debugInstRegions.clear();
	return out;
}

MutableFunction decode(const nir::Module& m, uint32_t f) {
	const auto& fr = m.functions[f];
	MutableFunction fn;
	fn.record = fr;
	auto allocas = m.functionAllocas(f);
	fn.allocas.assign(allocas.begin(), allocas.end());
	fn.nextUid = fr.instCount;
	fn.nextBlockUid = fr.blockCount;
	fn.hasLocations = m.debugInstLocations.size() == m.insts.size() && !m.insts.empty();
	fn.hasRegions = m.debugInstRegions.size() == m.insts.size() && !m.insts.empty();
	auto insts = m.functionInsts(f);
	auto blocks = m.functionBlocks(f);
	fn.blocks.reserve(blocks.size());
	for (uint32_t b = 0; b < blocks.size(); ++b) {
		MBlock mb;
		mb.uid = b;
		mb.flags = blocks[b].flags;
		mb.loop = blocks[b].loop;
		mb.insts.reserve(blocks[b].count);
		for (uint32_t i = blocks[b].first; i < blocks[b].first + blocks[b].count; ++i) {
			MInst mi;
			mi.inst = insts[i];
			mi.uid = i;
			if (auto n = listLength(insts[i], m.extra.data()); n != 0) {
				mi.list.assign(m.extra.begin() + insts[i].c, m.extra.begin() + insts[i].c + n);
				mi.inst.c = 0;
			}
			if (fn.hasLocations) {
				mi.location = m.debugInstLocations[fr.firstInst + i];
			}
			if (fn.hasRegions) {
				mi.region = m.debugInstRegions[fr.firstInst + i];
			}
			mb.insts.push_back(std::move(mi));
		}
		fn.blocks.push_back(std::move(mb));
	}
	return fn;
}

void copyFunction(const nir::Module& in, uint32_t f, nir::Module& out) {
	auto record = in.functions[f];
	const auto insts = in.functionInsts(f);
	const auto blocks = in.functionBlocks(f);
	const auto allocas = in.functionAllocas(f);
	record.firstInst = static_cast<uint32_t>(out.insts.size());
	record.firstBlock = static_cast<uint32_t>(out.blocks.size());
	record.firstAlloca = static_cast<uint32_t>(out.allocas.size());
	out.functions.push_back(record);
	out.blocks.insert(out.blocks.end(), blocks.begin(), blocks.end());
	out.allocas.insert(out.allocas.end(), allocas.begin(), allocas.end());
	out.insts.insert(out.insts.end(), insts.begin(), insts.end());
	for (uint32_t i = 0; i < insts.size(); ++i) {
		if (const auto n = listLength(insts[i], in.extra.data()); n != 0) {
			out.insts[record.firstInst + i].c = out.addExtra(std::span(in.extra).subspan(insts[i].c, n));
		}
	}
	const auto first = in.functions[f].firstInst;
	if (in.debugInstLocations.size() == in.insts.size()) {
		const auto from = in.debugInstLocations.begin() + first;
		out.debugInstLocations.insert(out.debugInstLocations.end(), from, from + record.instCount);
	}
	if (in.debugInstRegions.size() == in.insts.size()) {
		const auto from = in.debugInstRegions.begin() + first;
		out.debugInstRegions.insert(out.debugInstRegions.end(), from, from + record.instCount);
	}
}

bool hasBackEdge(const nir::Module& m, uint32_t f) {
	const auto blocks = m.functionBlocks(f);
	const auto insts = m.functionInsts(f);
	for (uint32_t b = 0; b < blocks.size(); ++b) {
		if (blocks[b].count == 0) {
			continue;
		}
		const auto& t = insts[blocks[b].first + blocks[b].count - 1];
		if (t.op == static_cast<uint16_t>(Op::Br) && t.a <= b) {
			return true;
		}
		if (t.op == static_cast<uint16_t>(Op::CondBr)) {
			const uint32_t* l = m.extra.data() + t.c;
			if (t.b <= b || nir::condBrList(l).falseBlock() <= b) {
				return true;
			}
		}
	}
	return false;
}

void substitute(MutableFunction& fn, const std::vector<Ref>& subst) {
	const auto replacedIn = [](const std::vector<Ref>& map, Ref r) {
		return nir::isValueRef(r) && r < map.size() && map[r] != NONE;
	};
	// A replacement may be replaced itself (it is never part of a cycle: it is defined before the use it replaces).
	// Then every entry is made to name the end of its chain once, so that a chain as long as the function, as the
	// calls of an inlined identity make one, is not followed again for every use.
	std::vector<Ref> ends;
	for (Ref start = 0; start < subst.size(); ++start) {
		if (replacedIn(subst, start) && replacedIn(subst, subst[start])) {
			ends = subst;
			break;
		}
	}
	std::vector<Ref> chain;
	for (Ref start = 0; start < ends.size(); ++start) {
		if (!replacedIn(ends, start) || !replacedIn(ends, ends[start])) {
			continue;
		}
		chain.clear();
		Ref r = start;
		while (replacedIn(ends, r) && chain.size() <= ends.size()) {
			chain.push_back(r);
			r = ends[r];
		}
		for (const Ref link : chain) {
			ends[link] = r;
		}
	}
	const auto& last = ends.empty() ? subst : ends;
	for (auto& b : fn.blocks) {
		for (auto& mi : b.insts) {
			forEachValue(mi, [&](Ref& r) {
				if (replacedIn(last, r)) {
					r = last[r];
				}
			});
		}
	}
}

void encode(const MutableFunction& fn, nir::Module& out) {
	const auto nBlocks = static_cast<uint32_t>(fn.blocks.size());
	auto index = fn.blockIndex();

	// the blocks that each block names, in the order of its instructions: read once, for the two walks below
	std::vector<uint32_t> named, firstNamed(nBlocks + 1, 0);
	for (uint32_t b = 0; b < nBlocks; ++b) {
		for (const auto& mi : fn.blocks[b].insts) {
			forEachBlock(mi, [&](const uint32_t& uid) { named.push_back(uid < index.size() ? index[uid] : NONE); });
		}
		firstNamed[b + 1] = static_cast<uint32_t>(named.size());
	}
	const auto namedBy = [&](uint32_t b) {
		return std::span<const uint32_t>(named.data() + firstNamed[b], named.data() + firstNamed[b + 1]);
	};

	// the blocks reachable from the entry block, landing pads through the unwind entries and `br` of reachable blocks
	std::vector<char> reachable(nBlocks, 0);
	std::vector<uint32_t> work {0};
	reachable[0] = 1;
	while (!work.empty()) {
		const uint32_t b = work.back();
		work.pop_back();
		for (const uint32_t target : namedBy(b)) {
			if (target == NONE) { // (an unreachable block may name one that is gone)
				throw std::logic_error("encode: a block operand names a block that does not exist");
			}
			if (!reachable[target]) {
				reachable[target] = 1;
				work.push_back(target);
			}
		}
	}

	// the order: reachable blocks that are not pads in layout order, then the pads in the order of their first
	// reference
	std::vector<uint32_t> order;
	order.reserve(nBlocks);
	std::vector<char> placed(nBlocks, 0);
	for (uint32_t b = 0; b < nBlocks; ++b) {
		if (reachable[b] && !fn.blocks[b].isPad()) {
			order.push_back(b);
			placed[b] = 1;
		}
	}
	for (size_t i = 0; i < order.size(); ++i) { // (the pads it appends as well)
		for (const uint32_t target : namedBy(order[i])) {
			if (fn.blocks[target].isPad() && !placed[target]) {
				placed[target] = 1;
				order.push_back(target);
			}
		}
	}

	// ids: the position of an instruction in the new function
	std::vector<uint32_t> idOf(fn.nextUid, NONE);
	std::vector<uint32_t> newBlock(fn.nextBlockUid, NONE);
	uint32_t next = 0;
	for (uint32_t pos = 0; pos < order.size(); ++pos) {
		const auto& block = fn.blocks[order[pos]];
		newBlock[block.uid] = pos;
		for (const auto& mi : block.insts) {
			idOf[mi.uid] = next++;
		}
	}

	nir::FunctionRecord record = fn.record;
	record.firstInst = static_cast<uint32_t>(out.insts.size());
	record.instCount = next;
	record.firstBlock = static_cast<uint32_t>(out.blocks.size());
	record.blockCount = static_cast<uint32_t>(order.size());
	record.firstAlloca = static_cast<uint32_t>(out.allocas.size());
	record.allocaCount = static_cast<uint32_t>(fn.allocas.size());
	out.functions.push_back(record);
	out.allocas.insert(out.allocas.end(), fn.allocas.begin(), fn.allocas.end());
	// (no `reserve` of the exact size: it would copy the whole module once per function)

	uint32_t first = 0;
	for (uint32_t pos = 0; pos < order.size(); ++pos) {
		const auto& block = fn.blocks[order[pos]];
		out.blocks.push_back(nir::BlockRecord {first, static_cast<uint32_t>(block.insts.size()), block.argCount(),
		                                       block.flags, block.loop});
		first += static_cast<uint32_t>(block.insts.size());
		for (const auto& mi : block.insts) {
			// the instruction and its list are written first and then renamed where they are
			nir::Inst inst = mi.inst;
			uint32_t* list = nullptr;
			if (!mi.list.empty()) {
				inst.c = out.addExtra(std::span(mi.list.data(), mi.list.size()));
				list = out.extra.data() + inst.c;
			}
			nir::forEachRef(inst, out.extra.data(), nir::Level::SSA, [&](Ref& r) {
				if (nir::isValueRef(r)) {
					if (r >= idOf.size() || idOf[r] == NONE) {
						throw std::logic_error("encode: value %" + std::to_string(r) + " has no definition");
					}
					r = idOf[r];
				}
			});
			forEachBlock(inst, list, [&](uint32_t& uid) { uid = newBlock[uid]; });
			out.insts.push_back(inst);
			if (fn.hasLocations) {
				out.debugInstLocations.push_back(mi.location);
			}
			if (fn.hasRegions) {
				out.debugInstRegions.push_back(mi.region);
			}
		}
	}
}

static bool namesCallee(const MInst& mi) {
	const auto op = static_cast<nir::Op>(mi.inst.op);
	return op == nir::Op::Call || op == nir::Op::FuncAddr;
}

bool removeUnreachableFunctions(std::vector<MutableFunction>& functions, nir::Module& out) {
	if (!out.debugRegions.empty() || !out.debugFunctions.empty()) {
		return false; // debug sections refer to functions by index; they keep every function
	}
	const auto n = static_cast<uint32_t>(functions.size());
	std::vector<char> keep(n, 0);
	std::vector<uint32_t> work;
	for (uint32_t f = 0; f < n; ++f) {
		if (functions[f].record.visibility == static_cast<uint8_t>(nir::Visibility::Exported)) {
			keep[f] = 1;
			work.push_back(f);
		}
	}
	while (!work.empty()) {
		const uint32_t f = work.back();
		work.pop_back();
		for (const auto& b : functions[f].blocks) {
			for (const auto& mi : b.insts) {
				if (namesCallee(mi)) {
					const auto& c = out.callees[mi.inst.a];
					if (c.kind == static_cast<uint8_t>(nir::CalleeKind::Internal) && !keep[c.target]) {
						keep[c.target] = 1;
						work.push_back(c.target);
					}
				}
			}
		}
	}
	if (std::count(keep.begin(), keep.end(), 1) == n) {
		return false;
	}
	std::vector<uint32_t> newIndex(n, NONE);
	uint32_t next = 0;
	for (uint32_t f = 0; f < n; ++f) {
		if (keep[f]) {
			newIndex[f] = next++;
		}
	}
	std::vector<nir::CalleeRecord> callees;
	std::vector<uint32_t> calleeIndex(out.callees.size(), NONE);
	for (uint32_t c = 0; c < out.callees.size(); ++c) {
		auto rec = out.callees[c];
		if (rec.kind == static_cast<uint8_t>(nir::CalleeKind::Internal)) {
			if (!keep[rec.target]) {
				continue;
			}
			rec.target = newIndex[rec.target];
		}
		calleeIndex[c] = static_cast<uint32_t>(callees.size());
		callees.push_back(rec);
	}
	std::vector<MutableFunction> kept;
	for (uint32_t f = 0; f < n; ++f) {
		if (!keep[f]) {
			continue;
		}
		for (auto& b : functions[f].blocks) {
			for (auto& mi : b.insts) {
				if (namesCallee(mi)) {
					mi.inst.a = calleeIndex[mi.inst.a];
				}
			}
		}
		kept.push_back(std::move(functions[f]));
	}
	functions = std::move(kept);
	out.callees = std::move(callees);
	std::vector<nir::FunctionAttrRecord> attrs;
	for (auto rec : out.functionAttrs) {
		if (rec.function < n && keep[rec.function]) {
			rec.function = newIndex[rec.function];
			attrs.push_back(rec);
		}
	}
	out.functionAttrs = std::move(attrs);
	out.rebuildIndexes();
	return true;
}

Ref copyConstant(nir::ConstPool& to, const nir::ConstPool& from, Ref ref) {
	const auto& record = from.record(ref);
	const auto type = static_cast<nir::TypeId>(record.type);
	const auto provenance = static_cast<nir::Provenance>(record.provenance);
	if (const auto* info = nir::isExtension(type) ? ext::ExtensionRegistry::instance().type(record.type) : nullptr) {
		return to.internBytes(type, provenance, from.wideBytes(record, info->size),
		                      std::min<uint32_t>(info->align, 16));
	}
	return to.intern(type, provenance, record.bits);
}

} // namespace nautilus::passes
