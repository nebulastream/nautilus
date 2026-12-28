#include "nautilus/tracing/nir/NirTracer.hpp"
#include "nautilus/Symbols.hpp"
#include "nautilus/common/DeclarationChecks.hpp"
#include "nautilus/common/ProcessImage.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/exceptions/RuntimeException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/logging.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/nir/AttributeBits.hpp"
#include "nautilus/nir/Builder.hpp"
#include "nautilus/nir/Operands.hpp"
#include "nautilus/tracing/SourceLocations.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/tracing/nir/SessionState.hpp"
#include "nautilus/tracing/nir/TypeMapping.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstring>
#include <exception>
#include <fmt/format.h>
#include <map>
#include <vector>

namespace nautilus::tracing::nirtrace {

namespace nir = ::nautilus::nir;
using NOp = nir::Op;
using nir::TypeId;

// Thread-local tracer object.
static thread_local NirTracer nirTracer;

namespace {

uint64_t literalBits(const ConstantLiteral& value) {
	// not std::visit, which calls a function of a table for as many alternatives
	uint64_t bits = 0;
	[&]<size_t... I>(std::index_sequence<I...>) {
		const auto take = [&](const auto& v) {
			if constexpr (std::is_same_v<decltype(v), void* const&>) {
				bits = reinterpret_cast<uintptr_t>(v);
			} else {
				bits = constantBits(v);
			}
			return true;
		};
		(void) ((value.index() == I && take(*std::get_if<I>(&value))) || ...);
	}(std::make_index_sequence<std::variant_size_v<ConstantLiteral>> {});
	return bits;
}

uint32_t probabilityWord(double p) {
	if (!(p >= 0.0 && p <= 1.0)) {
		return 0xFFFFFFFFu; // unknown
	}
	return static_cast<uint32_t>(std::llround(p * 0xFFFFFFFEull));
}

uint32_t attrBits(const FunctionAttributes& a) {
	return nir::attributeBits(a);
}

} // namespace

namespace {

/// The working vectors of `emitFunction`, kept by the thread across traces so that writing a small function out
/// allocates nothing; a vector that a very large function grew is released again.
struct WriteScratch {
	std::vector<uint32_t> newBlockId, order, post, position, hoistedVars, newId, slotOf;
	std::vector<uint8_t> state, hoisted;
	/// (index, old word) of the operands of the lists in `extra` (call arguments, cleanup objects) that the pass in
	/// layout order has renumbered in place, to undo them if it is abandoned.
	std::vector<std::pair<uint32_t, uint32_t>> extraUndo;
	std::vector<Type> paramTypes;
	std::vector<nir::Inst> blockInsts;
	std::vector<nir::TypeWord> params;
	struct Frame {
		uint32_t block;
		uint32_t next;
		uint32_t successors[2];
		uint32_t count;
	};
	std::vector<Frame> stack;

	void trim() {
		constexpr size_t LIMIT = 1u << 18;
		auto drop = [&](auto& v) {
			if (v.capacity() > LIMIT) {
				v = {};
			}
		};
		drop(newBlockId);
		drop(order);
		drop(post);
		drop(position);
		drop(hoistedVars);
		drop(newId);
		drop(slotOf);
		drop(state);
		drop(hoisted);
		drop(stack);
		drop(blockInsts);
	}
};

WriteScratch& writeScratch() {
	static thread_local WriteScratch scratch;
	return scratch;
}

/// The blocks of a trace in reverse postorder from the entry, so that a definition comes before the uses it dominates
/// (13 §4.3); the false target of a branch is visited first, so that the true target is laid out first.
void layoutBlocks(FlatTrace& trace, WriteScratch& scratch) {
	const auto n = trace.blocks.size();
	auto& state = scratch.state;
	auto& post = scratch.post;
	auto& stack = scratch.stack;
	state.assign(n, 0);
	post.clear();
	stack.clear();
	using Frame = WriteScratch::Frame;
	auto frameFor = [&](uint32_t id) {
		Frame frame {id, 0, {0, 0}, 0};
		const auto& ops = trace.blocks[id].ops;
		if (!ops.empty()) {
			const auto& last = trace.recs[ops.back()];
			if (last.op == static_cast<uint16_t>(NOp::Br)) {
				frame.successors[frame.count++] = last.a;
			} else if (last.op == static_cast<uint16_t>(NOp::CondBr)) {
				frame.successors[frame.count++] = trace.conds[last.c].falseBlock;
				frame.successors[frame.count++] = last.b;
			}
		}
		return frame;
	};
	stack.push_back(frameFor(0));
	state[0] = 1;
	while (!stack.empty()) {
		auto& top = stack.back();
		if (top.next < top.count) {
			const auto next = top.successors[top.next++];
			if (next >= n) {
				throw RuntimeException(fmt::format("NIR trace: block id {} is outside the {}-block trace", next, n));
			}
			if (state[next] == 0) {
				state[next] = 1;
				stack.push_back(frameFor(next));
			}
		} else {
			post.push_back(top.block);
			stack.pop_back();
		}
	}
	scratch.order.assign(post.rbegin(), post.rend());
	scratch.newBlockId.assign(n, nir::NONE);
	for (uint32_t i = 0; i < scratch.order.size(); ++i) {
		scratch.newBlockId[scratch.order[i]] = i;
	}
}

} // namespace

namespace {

/// Which words of an instruction are values, for the operations that have no other operands: nearly all of a trace.
class PlainOperands {
public:
	static constexpr uint8_t A = 1, B = 2, C = 4;
	/// The operation has operands in lists, or words that the write-out changes.
	static constexpr uint8_t SPECIAL = 8;

	constexpr PlainOperands() {
		for (size_t op = 0; op < masks_.size(); ++op) {
			masks_[op] = nir::detail::coreOpTable.valid[op] ? maskOf(nir::detail::coreOpTable.info[op]) : SPECIAL;
		}
		// a division may have a cleanup list, a parameter is written with the entry block
		for (const auto op : {NOp::Div, NOp::Rem, NOp::Call, NOp::CallIndirect, NOp::Br, NOp::CondBr, NOp::BlockArg}) {
			masks_[static_cast<size_t>(op)] = SPECIAL;
		}
	}
	uint8_t operator[](uint16_t op) const {
		return op < masks_.size() ? masks_[op] : SPECIAL;
	}

private:
	static constexpr uint8_t maskOf(const nir::OpInfo& info) {
		using nir::OperandKind;
		uint8_t mask = info.a == OperandKind::Value || info.a == OperandKind::ValueOpt ? A : 0;
		mask |= info.b == OperandKind::Value ? B : 0;
		mask |= info.c == OperandKind::Value ? C : 0;
		return mask;
	}
	std::array<uint8_t, nir::FIRST_EXTENSION_OP> masks_ {};
};
constexpr PlainOperands plainOperands;

/// Writes the blocks of a trace in layout order in one pass: a record gets its id when it is reached and its operands
/// are looked up. Returns false, with the blocks written so far left in the module, if an operand has not been reached
/// yet: a declaration that the layout places after a use (the caller then hoists it).
bool emitInLayoutOrder(nir::Module& module, FlatTrace& trace, WriteScratch& scratch, nir::Builder& b,
                       const std::vector<Type>& paramTypes) {
	const auto& order = scratch.order;
	const auto& newBlockId = scratch.newBlockId;
	auto& newId = scratch.newId;
	newId.assign(trace.recs.size(), nir::NONE);
	scratch.extraUndo.clear();
	{
		nir::Ref next = 0;
		for (auto record : trace.parameters) {
			newId[record] = next++;
		}
	}
	bool complete = true;
	auto remap = [&](nir::Ref& r) {
		if (nir::isConstRef(r)) {
			return;
		}
		if (r >= newId.size() || newId[r] == nir::NONE) {
			complete = false;
			return;
		}
		r = newId[r];
	};
	// the operands of the lists in `extra` are renumbered in place; remember the old word to undo it
	auto remapListOperand = [&](nir::Ref& r) {
		if (nir::isConstRef(r)) {
			return;
		}
		const auto* extraBase = module.extra.data();
		if (&r >= extraBase && &r < extraBase + module.extra.size() && r < newId.size() && newId[r] != nir::NONE) {
			scratch.extraUndo.emplace_back(static_cast<uint32_t>(&r - extraBase), r);
		}
		remap(r);
	};
	nir::Ref* const ids = newId.data();
	const size_t idCount = newId.size();
	const nir::Inst* const records = trace.recs.begin();
	// every record is in one block at most, and a block has one terminator, whose list is four words at most
	nir::Builder::PreSSAWriter out(b, trace.recs.size(), trace.recs.size() + 4 * order.size());
	for (uint32_t p = 0; p < trace.parameters.size(); ++p) {
		out.emit({static_cast<uint16_t>(NOp::BlockArg), static_cast<uint8_t>(typeInfo(paramTypes[p]).id), 0, p, 0, 0});
	}
	for (const auto block : order) {
		for (auto id : trace.blocks[block].ops) {
			nir::Inst inst = records[id];
			const auto operands = plainOperands[inst.op];
			if (operands != PlainOperands::SPECIAL) [[likely]] {
				const auto lookUp = [&](nir::Ref& r) {
					if (r < idCount) {
						r = ids[r];
						complete &= r != nir::NONE;
					} else {
						complete &= nir::isConstRef(r) || r == nir::NONE;
					}
				};
				if ((operands & PlainOperands::A) != 0) {
					lookUp(inst.a);
				}
				if ((operands & PlainOperands::B) != 0) {
					lookUp(inst.b);
				}
				if ((operands & PlainOperands::C) != 0) {
					lookUp(inst.c);
				}
				if (!complete) {
					return false;
				}
				ids[id] = out.nextInst();
				out.emit(inst);
				continue;
			}
			if (inst.op == static_cast<uint16_t>(NOp::BlockArg)) {
				continue; // emitted with the entry block
			}
			if (inst.op == static_cast<uint16_t>(NOp::Br)) {
				const uint32_t args[] = {0};
				inst.a = newBlockId[inst.a];
				inst.c = out.addExtra(args);
			} else if (inst.op == static_cast<uint16_t>(NOp::CondBr)) {
				const auto& cond = trace.conds[inst.c];
				remap(inst.a);
				const uint32_t args[] = {cond.probability, 0, newBlockId[cond.falseBlock], 0};
				inst.b = newBlockId[inst.b];
				inst.c = out.addExtra(args);
			} else {
				// calls, checked divisions and operations of extensions hold operands in lists
				nir::forEachRef(inst, module.extra.data(), nir::Level::PreSSA, remapListOperand);
			}
			if (!complete) {
				return false;
			}
			newId[id] = out.nextInst();
			out.emit(inst);
		}
		out.endBlock();
	}
	out.finish();
	return true;
}

} // namespace

void NirTracer::SessionState::emitFunction(uint32_t index, const std::string& name, FlatTrace& trace, bool exported) {
	auto& scratch = writeScratch();
	layoutBlocks(trace, scratch);
	const auto& newBlockId = scratch.newBlockId;
	const auto& order = scratch.order;

	// the signature: the parameters in position order, and the type of what the function returns
	auto& blockInsts = scratch.blockInsts;
	auto& paramTypes = scratch.paramTypes;
	paramTypes.clear();
	for (auto record : trace.parameters) {
		if (record == 0) {
			throw RuntimeException(fmt::format("NIR trace of '{}': a parameter was never registered", name));
		}
		paramTypes.push_back(trace.meta[record].type);
	}
	// the type of what the function returns: that of its returns; the last one in layout order wins if they differ
	Type resultType = Type::v;
	bool returnTypesDiffer = false;
	for (auto id : trace.returns) {
		const auto type = trace.meta[id].type;
		if (type != Type::v) {
			returnTypesDiffer |= resultType != Type::v && resultType != type;
			resultType = type;
		}
	}
	if (returnTypesDiffer) {
		for (auto blockId : order) {
			for (auto id : trace.blocks[blockId].ops) {
				if (trace.recs[id].op == static_cast<uint16_t>(NOp::Ret) && trace.meta[id].type != Type::v) {
					resultType = trace.meta[id].type;
				}
			}
		}
	}
	auto& params = scratch.params;
	params.clear();
	for (auto t : paramTypes) {
		params.push_back(typeWord(t));
	}
	const auto signature = module.internSignature(typeWord(resultType), params);

	nir::Builder b(module);
	b.setTrackUses(false);
	b.reserve(trace.recs.size() + 8, trace.recs.size() + 4 * order.size() + 16);
	const auto functionId =
	    b.beginFunction(module.internName(name), signature,
	                    exported ? nir::Visibility::Exported : nir::Visibility::Internal, nir::Level::PreSSA, 0);
	if (functionId != index) {
		throw RuntimeException(fmt::format("NIR trace of '{}': the function was traced out of order", name));
	}
	for (const auto& spec : trace.allocas) {
		b.addAlloca(spec.size, spec.align);
	}

	// A variable that one path declared and another assigns (a constant reached again on the second path) may be used
	// in a block that the layout places before its declaration. Such a declaration moves to the entry block, and its
	// place keeps an assign of the initial value; the function stays valid since every path that reads it has written
	// it. A pointer constant is declared by its ptr.const, without a var: its place keeps the ptr.const and the assign.
	const auto isOp = [&](uint32_t id, NOp op) {
		return trace.recs[id].op == static_cast<uint16_t>(op);
	};
	// The common case needs no hoisting: every operand is reached before its use in layout order, and a record's id is
	// its place in that order. Anything else (a declaration placed after a use) starts over below.
	{
		const auto instsBefore = module.insts.size();
		const auto blocksBefore = module.blocks.size();
		const auto extraBefore = module.extra.size();
		if (emitInLayoutOrder(module, trace, scratch, b, paramTypes)) {
			b.endFunction();
			if (debugInfo || sourceLocations) {
				emitDebugData(index, trace, scratch.order, {});
			}
			scratch.trim();
			return;
		}
		module.insts.resize(instsBefore);
		module.blocks.resize(blocksBefore);
		module.extra.resize(extraBefore);
		// the lists of calls were renumbered in place: put them back
		for (auto it = scratch.extraUndo.rbegin(); it != scratch.extraUndo.rend(); ++it) {
			if (it->first < module.extra.size()) {
				module.extra[it->first] = it->second;
			}
		}
		module.functions[functionId].blockCount = 0;
	}
	auto& position = scratch.position;
	position.assign(trace.recs.size(), 0);
	{
		uint32_t next = 0;
		for (auto blockId : order) {
			for (auto id : trace.blocks[blockId].ops) {
				position[id] = next++;
			}
		}
	}
	auto& hoisted = scratch.hoisted;
	auto& hoistedVars = scratch.hoistedVars;
	hoistedVars.clear();
	hoisted.assign(trace.recs.size(), 0);
	for (auto blockId : order) {
		for (auto id : trace.blocks[blockId].ops) {
			if (isOp(id, NOp::BlockArg)) {
				continue;
			}
			nir::Inst scan = trace.recs[id];
			auto visit = [&](nir::Ref& r) {
				if (!nir::isConstRef(r) && r < trace.recs.size() && (isOp(r, NOp::Var) || isOp(r, NOp::PtrConst)) &&
				    position[r] > position[id] && !hoisted[r]) {
					hoisted[r] = 1;
					hoistedVars.push_back(r);
				}
			};
			if (scan.op == static_cast<uint16_t>(NOp::CondBr)) {
				visit(scan.a);
			} else if (scan.op != static_cast<uint16_t>(NOp::Br)) {
				nir::forEachRef(scan, module.extra.data(), nir::Level::PreSSA, visit);
			}
		}
	}
	std::sort(hoistedVars.begin(), hoistedVars.end());

	// The ids the records get are known up front: the parameters, the hoisted declarations, then the records in layout
	// order.
	auto& newId = scratch.newId;
	const bool anyHoisted = !hoistedVars.empty();
	// without a hoisted declaration a record's slot is its new id
	auto& slotOf = anyHoisted ? scratch.slotOf : newId;
	newId.assign(trace.recs.size(), nir::NONE);
	if (anyHoisted) {
		slotOf.assign(trace.recs.size(), nir::NONE);
	}
	{
		nir::Ref next = 0;
		for (auto record : trace.parameters) {
			newId[record] = next++;
		}
		for (auto v : hoistedVars) {
			if (trace.recs[v].type == static_cast<uint8_t>(TypeId::Ptr)) {
				++next; // the null pointer it starts with
			}
			newId[v] = next++;
		}
		for (auto blockId : order) {
			for (auto id : trace.blocks[blockId].ops) {
				if (!isOp(id, NOp::BlockArg)) {
					slotOf[id] = next++;
					if (anyHoisted && !hoisted[id]) {
						newId[id] = slotOf[id];
					} else if (anyHoisted && isOp(id, NOp::PtrConst)) {
						++next; // the assign that follows it
					}
				}
			}
		}
	}
	for (uint32_t i = 0; i < order.size(); ++i) {
		blockInsts.clear();
		const nir::Ref blockFirst = b.instCount();
		if (i == 0) {
			for (uint32_t p = 0; p < trace.parameters.size(); ++p) {
				const auto record = trace.parameters[p];
				if (blockFirst + blockInsts.size() != newId[record]) {
					throw RuntimeException("NIR trace: the instruction numbering of the parameters moved");
				}
				blockInsts.push_back(nir::Inst {static_cast<uint16_t>(NOp::BlockArg),
				                                static_cast<uint8_t>(typeInfo(paramTypes[p]).id), 0, p, 0, 0});
			}
			for (auto v : hoistedVars) {
				const auto type = static_cast<TypeId>(trace.recs[v].type);
				nir::Ref init;
				if (type == TypeId::Ptr) {
					init = static_cast<nir::Ref>(blockFirst + blockInsts.size());
					blockInsts.push_back(nir::Inst {static_cast<uint16_t>(NOp::PtrConst),
					                                static_cast<uint8_t>(TypeId::Ptr), 0, nir::NONE, 0, 0});
				} else {
					init = module.consts.intern(type, nir::Provenance::Literal, 0);
				}
				if (blockFirst + blockInsts.size() != newId[v]) {
					throw RuntimeException("NIR trace: the instruction numbering of a hoisted variable moved");
				}
				blockInsts.push_back(
				    nir::Inst {static_cast<uint16_t>(NOp::Var), static_cast<uint8_t>(type), 0, init, 0, 0});
			}
		}
		for (auto id : trace.blocks[order[i]].ops) {
			nir::Inst out = trace.recs[id];
			if (out.op == static_cast<uint16_t>(NOp::BlockArg)) {
				continue; // emitted with the entry block
			}
			auto remap = [&](nir::Ref& r) {
				if (nir::isConstRef(r)) {
					return;
				}
				if (r >= newId.size() || newId[r] == nir::NONE) {
					std::string dump;
					for (uint32_t bi = 0; bi < trace.blocks.size(); ++bi) {
						dump += fmt::format("\n  block {} preds:", bi);
						for (auto p : trace.blocks[bi].preds) {
							dump += fmt::format(" {}", p);
						}
						for (auto o : trace.blocks[bi].ops) {
							const auto& rec = trace.recs[o];
							dump += fmt::format("\n    ${} op {} a {} b {} c {}", o, rec.op, rec.a, rec.b, rec.c);
						}
					}
					throw RuntimeException(
					    fmt::format("NIR trace of '{}': ${} is used before its definition{}", name, r, dump));
				}
				r = newId[r];
			};
			if (out.op == static_cast<uint16_t>(NOp::Br)) {
				const uint32_t args[] = {0};
				out.a = newBlockId[out.a];
				out.c = module.addExtra(args);
			} else if (out.op == static_cast<uint16_t>(NOp::CondBr)) {
				const auto& cond = trace.conds[out.c];
				remap(out.a);
				const uint32_t args[] = {cond.probability, 0, newBlockId[cond.falseBlock], 0};
				out.b = newBlockId[out.b];
				out.c = module.addExtra(args);
			} else {
				nir::forEachRef(out, module.extra.data(), nir::Level::PreSSA, remap);
			}
			if (blockFirst + blockInsts.size() != slotOf[id]) {
				throw RuntimeException("NIR trace: the instruction numbering of a block moved");
			}
			if (anyHoisted && hoisted[id]) {
				// the declaration moved up: here the variable is written with what it was declared to hold
				nir::Inst assign {};
				assign.op = static_cast<uint16_t>(NOp::Assign);
				assign.type = static_cast<uint8_t>(TypeId::Void);
				assign.a = newId[id];
				if (out.op == static_cast<uint16_t>(NOp::PtrConst)) {
					blockInsts.push_back(out);
					assign.b = slotOf[id];
				} else {
					assign.b = out.a;
				}
				out = assign;
			}
			blockInsts.push_back(out);
		}
		b.appendPreSSABlock(blockInsts);
	}
	b.endFunction();
	if (debugInfo || sourceLocations) {
		emitDebugData(index, trace, scratch.order, hoisted);
	}
	scratch.trim();
}

void NirTracer::SessionState::emitDebugData(uint32_t index, const FlatTrace& trace, const std::vector<uint32_t>& order,
                                            std::span<const uint8_t> hoisted) {
	const auto location = [&](const SourceLocation& at) {
		return at.isKnown() ? module.internDebugLocation(at.file, at.line, at.column) : nir::NONE;
	};
	// The region table of this function has one entry per region() call site and enclosing chain (docs/region.md), the
	// trace one per entry of a region: a region in a statically unrolled loop is entered once per iteration. The names
	// and locations are interned, so equal ids are equal attributes; a parent comes before its regions in the trace.
	std::vector<uint32_t> moduleRegions;
	moduleRegions.reserve(trace.regions.size());
	std::map<std::array<uint32_t, 3>, uint32_t> callSites;
	// `tracing.sourceLocations` alone records no regions: a module with a region table keeps functions that inlining
	// would drop, and the option must not change the code.
	const auto regions = debugInfo ? std::span(trace.regions) : std::span<const FlatRegionSpec>();
	for (const auto& spec : regions) {
		nir::RegionRecord record {index, nir::NONE, location(spec.attributes.location),
		                          spec.parent == NO_FLAT_REGION ? nir::NONE : moduleRegions[spec.parent]};
		if (spec.attributes.hasName()) {
			record.nameId = module.internDebugName(spec.attributes.name);
		}
		const auto next = static_cast<uint32_t>(module.debugRegions.size());
		const auto [callSite, isNew] = callSites.try_emplace({record.nameId, record.location, record.parent}, next);
		if (isNew) {
			module.debugRegions.push_back(record);
		}
		moduleRegions.push_back(callSite->second);
	}
	if (debugInfo) {
		module.debugFunctions.push_back(nir::DebugFunctionRecord {index, location(currentFunctionLocation), 0, 0});
	}

	// the sections are parallel to `insts`
	module.debugInstRegions.resize(module.insts.size(), nir::NONE);
	module.debugInstLocations.resize(module.insts.size(), nir::NONE);
	const auto& fn = module.functions[index];
	const auto blocks = module.functionBlocks(index);
	const auto moduleRegion = [&](FlatRegion region) {
		return region == NO_FLAT_REGION || !debugInfo ? nir::NONE : moduleRegions[region];
	};
	for (size_t i = 0; i < blocks.size() && i < order.size(); ++i) {
		// The instructions of a block are, from the end, its records in order (the parameters of the entry block and
		// the declarations a hoist adds come first and are in no region); each is in the region its record was made in.
		// A pointer constant whose declaration was hoisted is two instructions.
		const auto& ops = trace.blocks[order[i]].ops;
		const auto count = blocks[i].count;
		const auto instsOf = [&](uint32_t id) -> uint32_t {
			const auto op = trace.recs[id].op;
			if (op == static_cast<uint16_t>(NOp::BlockArg)) {
				return 0;
			}
			return op == static_cast<uint16_t>(NOp::PtrConst) && !hoisted.empty() && hoisted[id] ? 2 : 1;
		};
		uint32_t records = 0;
		for (auto id : ops) {
			records += instsOf(id);
		}
		if (records > count) {
			continue; // the numbering does not match; leave the block without a region rather than guess
		}
		uint32_t at = count - records;
		for (auto id : ops) {
			for (auto n = instsOf(id); n > 0; --n) {
				const auto inst = fn.firstInst + module.extra[blocks[i].first + at];
				module.debugInstRegions[inst] = moduleRegion(trace.regionOfRecord(id));
				if (sourceLocations) {
					module.debugInstLocations[inst] = stackOfRecord[id];
				}
				++at;
			}
		}
	}
}

namespace {

/// The call stack of @p tag, innermost frame first.
std::vector<TagAddress> addressesOf(const Tag* tag) {
	if (tag == nullptr) {
		return {};
	}
	const auto stack = tag->addresses();
	return {stack.begin(), stack.end()};
}

} // namespace

void NirTracer::SessionState::noteSourceStacks(const FlatTrace& trace, const std::vector<const Tag*>& operationTags) {
	stackOfRecord.assign(trace.recs.size(), nir::NONE);
	std::unordered_map<const Tag*, uint32_t> known;
	uint32_t current = nir::NONE;
	for (uint32_t id = 0; id < trace.recs.size(); ++id) {
		// an operation is a group of records; what merges add in between belongs to none
		if ((trace.meta[id].flags & (RecJump | RecConstant)) != 0) {
			current = nir::NONE;
		} else if ((trace.meta[id].flags & RecGroup) != 0) {
			const auto* tag = id < operationTags.size() ? operationTags[id] : nullptr;
			current = nir::NONE;
			if (tag != nullptr) {
				const auto [entry, isNew] = known.try_emplace(tag, static_cast<uint32_t>(sourceStacks.size()));
				if (isNew) {
					sourceStacks.push_back(addressesOf(tag));
				}
				current = entry->second;
			}
		}
		stackOfRecord[id] = current;
	}
}

void NirTracer::SessionState::finish() {
	for (uint32_t f = 0; f < functionStates.size(); ++f) {
		if (f >= module.functions.size()) {
			throw RuntimeException("NIR trace: a function was called but never traced");
		}
		module.functions[f].attrs = functionStates[f].attrs;
		if (functionStates[f].callee != nir::NONE) {
			auto& callee = module.callees[functionStates[f].callee];
			callee.signature = module.functions[f].signature;
			callee.attrs = functionStates[f].attrs;
		}
	}
	// only the signatures of internal callees changed after they were interned, so a module without one keeps the
	// interning tables the tracer built
	if (std::any_of(functionStates.begin(), functionStates.end(),
	                [](const auto& f) { return f.callee != nir::NONE; })) {
		module.rebuildIndexes();
	}
	if (processLocal) {
		module.module.processToken = nir::currentProcessToken();
	}
}

// ---- construction and the session -------------------------------------------------------------------------------

NirTracer::NirTracer() = default;
NirTracer::~NirTracer() = default;

NirTraceResult NirTracer::Trace(std::list<compiler::CompilableFunction>& functions, const engine::Options& options,
                                common::Arena& arena) {
	return nirTracer.traceSession(functions, options, arena);
}

NirTraceResult NirTracer::traceSession(std::list<compiler::CompilableFunction>& functions,
                                       const engine::Options& options, common::Arena& arena) {
	log::debug("Initialize NIR tracing");
	sessionState_ = std::make_unique<SessionState>();
	arena_ = &arena;
	auto& session = *sessionState_;
	session_ = this;
	parent_ = nullptr;
	stats_ = {};
	// the functions of the list get their indices up front, the entry first; the others are numbered as they are met
	for (const auto& f : functions) {
		session.indexOf(f.getName());
	}
	session.debugInfo = options.getOptionOrDefault("debug", false) || options.getOptionOrDefault("perf", false) ||
	                    options.getOptionOrDefault("perf.sample", false);
	session.sourceLocations = recordSources_ = options.getOptionOrDefault("tracing.sourceLocations", false);
	operationTags_.clear();
	// the names of the native addresses (07 §3): an engine without a namer and without `engine.pointers.buildId` leaves
	// every pointer entry process-local and pays nothing here
	const auto& symbols = options.symbolEnvironment();
	if (symbols && symbols->namer()) {
		session.namer = &symbols->namer();
	}
	session.buildId = session.namer != nullptr || options.getOptionOrDefault("engine.pointers.buildId", false);
	session.runtimeBindings = &options.getRuntimeBindings();
	setActiveTracer(this);
	syncAlive();
	ActiveTracerGuard activeTracerGuard;
	// engine.checkDeclarations: declared callees are traced through the checking thunks of DeclarationChecks.hpp
	struct DeclarationChecksGuard {
		explicit DeclarationChecksGuard(bool active) {
			compiler::setDeclarationChecksActive(active);
		}
		~DeclarationChecksGuard() {
			compiler::setDeclarationChecksActive(false);
		}
	} declarationChecksGuard(options.getOptionOrDefault("engine.checkDeclarations", false));
	setFoldStaticConstants(options.getOptionOrDefault("engine.foldStaticConstants", true));
	unwindPaused_ = options.getOptionOrDefault("tracing.unwindPausedPasses", false);
	continueAfterMerge_ = options.getOptionOrDefault("tracing.continueAfterMerge", true);
	recordCopySites_ = options.getOptionOrDefault("dump.copySites", false);
	copyTags_.clear();
	checkOperands_ = options.getOptionOrDefault("tracing.checkOperands", true);
	shortCircuit_ = options.getOptionOrDefault("tracing.shortCircuit", false);
	forceRestarts_ = options.getOptionOrDefault("tracing.forceConstructRestarts", false);
	loops_.clear();
	diagnosticsMode_ = diagnosticsMode(options);
	hotTag_ = lastBranchTag_ = lastTag_ = nullptr;
	hotFile_.clear();
	hotLine_ = 0;
	maxPasses_ = static_cast<uint64_t>(options.getOptionOrDefault("tracing.diagnostics.maxPasses", 256));
	maxReplayed_ = static_cast<uint64_t>(options.getOptionOrDefault("tracing.diagnostics.replayedOperations", 100000));

	// Every function the caller registered is an export of the module (13 §4.5), not only the first: a saved image
	// keeps exactly its exports and what they reach. The functions traced on demand are internal.
	// They have the first indices.
	const auto rootCount = session.functionIndex.size();
	std::vector<std::vector<TagAddress>> copySites;
	auto nextRoot = functions.begin();
	std::list<compiler::CompilableFunction> taken; // the function being traced, if it was met while tracing
	while (nextRoot != functions.end() || !session.functionsToTrace.empty()) {
		const bool isRoot = nextRoot != functions.end();
		if (!isRoot) {
			taken.clear();
			taken.splice(taken.begin(), session.functionsToTrace, session.functionsToTrace.begin());
		}
		const auto& currentFunction = isRoot ? *nextRoot++ : taken.front();
		const auto index = session.indexOf(currentFunction.getName());
		if (session.functionStates[index].traced) {
			log::debug("Function '{}' already traced, skipping.", currentFunction.getName());
			continue;
		}
		session.functionStates[index].traced = true;
		const bool exported = index < rootCount;
		session.currentFunctionName = currentFunction.getName();
		session.currentFunctionLocation = currentFunction.getLocation();
		auto wrapperFunc = currentFunction.getFunction();

		static thread_local FlatTrace flatTrace(session.module);
		auto& trace = flatTrace;
		trace.reset(session.module);
		TagRecorder tr(arena);
		// kept by the thread: its tables survive from one function to the next
		static thread_local PathExplorer explorer;
		explorer.reset(continueAfterMerge_, checkOperands_);
		state.emplace(TraceScope {tr, trace, explorer, options});

		if (regionState_) {
			regionState_->tagRecorders.clear();
		}
		entryBlock_ = 0;
		parent_ = nullptr;
		kind_ = ScopeKind::Function;
		optimistic_ = false;
		loops_.clear();
		try {
			runScope(wrapperFunc);
		} catch (const ConstantLoopError&) {
			state.reset();
			fail(makeDiagnostic("NAUT-T001", "constant loop",
			                    "an operation was reached again with the same call stack and the same static values, "
			                    "so the loop it is in has a condition that does not depend on a val",
			                    "use a val loop variable, or static_val to unroll", nullptr,
			                    trace.lastMerge().getTag()));
		}

		state.reset();
		if (hotTag_ != nullptr &&
		    (stats_.maxScopeIterations >= maxPasses_ || stats_.replayedOperations >= maxReplayed_)) {
			// the tags are in the arena of this iteration, which they do not outlive
			auto located = makeDiagnostic("", "", "", "", nullptr, hotTag_);
			hotFile_ = located.file;
			hotLine_ = located.line;
			hotTag_ = nullptr;
		}
		// the same holds for the tags of the copies
		for (const Tag* tag : copyTags_) {
			copySites.push_back(addressesOf(tag));
		}
		copyTags_.clear();
		if (recordSources_) {
			session.noteSourceStacks(trace, operationTags_);
			operationTags_.clear();
		}
		trace.collapseRegionSeams();
		stats_.operations += trace.recs.size() - 1;
		session.emitFunction(index, currentFunction.getName(), trace, exported);
	}
	session.finish();
	NirTraceResult result {
	    std::move(session.module), stats_, {}, std::move(copySites), std::move(session.sourceStacks)};
	{
		const auto maxPasses = maxPasses_;
		const auto maxReplayed = maxReplayed_;
		if (stats_.maxScopeIterations >= maxPasses) {
			result.diagnostics.push_back(makeDiagnostic(
			    "NAUT-T002", "path explosion",
			    "a scope of the traced code ran " + std::to_string(stats_.maxScopeIterations) +
			        " passes, one per explored path",
			    "wrap independent branches in region(), write them with If/While/For (nautilus/control_flow.hpp), or "
			    "use select",
			    nullptr, nullptr));
			locateHot(result.diagnostics.back());
		}
		const double passTime = stats_.firstRunMs + stats_.rerunMs;
		if (stats_.replayedOperations >= maxReplayed && passTime > 0 && stats_.rerunMs / passTime > 0.5) {
			result.diagnostics.push_back(makeDiagnostic(
			    "NAUT-T003", "replay share",
			    "re-runs replayed " + std::to_string(stats_.replayedOperations) + " operations and took " +
			        std::to_string(static_cast<int>(100 * stats_.rerunMs / passTime)) + "% of the tracing time",
			    "bound the replay with region(), or write the control flow with If/While/For "
			    "(nautilus/control_flow.hpp)",
			    nullptr, nullptr));
			locateHot(result.diagnostics.back());
		}
		for (const auto& diagnostic : result.diagnostics) {
			reportDiagnostic(diagnostic, diagnosticsMode_);
		}
	}
	sessionState_.reset();
	return result;
}

// ---- passes, phases and statistics -------------------------------------------------------------------------------

void NirTracer::resume() {
	staticVars.clear();
	aliveVars.reset();
	if (parent_ != nullptr) {
		activeDestructors = parent_->activeDestructors;
	} else {
		activeDestructors.clear();
	}
	paused_ = false;
	syncAlive();
}

void NirTracer::beginPass(bool rerun) {
	rerunPass_ = rerun;
	phase_ = rerun ? Phase::Follow : Phase::Record;
	phaseStart_ = passStart_ = std::chrono::steady_clock::now();
}

void NirTracer::accountPhase(std::chrono::steady_clock::time_point now) {
	if (!rerunPass_) {
		return;
	}
	const double ms = std::chrono::duration<double, std::milli>(now - phaseStart_).count();
	auto& stats = session_->stats_;
	switch (phase_) {
	case Phase::Follow:
		stats.rerunFollowMs += ms;
		break;
	case Phase::Record:
		stats.rerunRecordMs += ms;
		break;
	case Phase::Paused:
		stats.rerunPausedMs += ms;
		break;
	case Phase::None:
		break;
	}
}

void NirTracer::enterPhase(Phase phase) {
	if (phase_ == Phase::None || phase_ == phase) {
		return;
	}
	const auto now = std::chrono::steady_clock::now();
	accountPhase(now);
	phase_ = phase;
	phaseStart_ = now;
}

void NirTracer::endPass() {
	const auto now = std::chrono::steady_clock::now();
	accountPhase(now);
	const double ms = std::chrono::duration<double, std::milli>(now - passStart_).count();
	(rerunPass_ ? session_->stats_.rerunMs : session_->stats_.firstRunMs) += ms;
	phase_ = Phase::None;
}

// The tag of an operation is the chain of return addresses from the operation to this function, so it includes the
// address in this function the body is called from; peeling the loop below would give the first pass another
// call site than the later ones.
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC push_options
#pragma GCC optimize("no-peel-loops")
#endif
void NirTracer::runScope(std::function<void()>& body) {
	auto& explorer = state->explorer;
	state->tagRecorder.setRoot(__builtin_frame_address(0), __builtin_return_address(0));
	auto traceIteration = 0;
	unwindEnabled_ = session_->unwindPaused_;
	unwindThrown_ = false;
	restart_ = false;
	if (optimistic_) {
		checkpoint_ = state->trace.checkpoint(entryBlock_);
	}
#if defined(__clang__)
#pragma clang loop unroll(disable)
#endif
	while (explorer.startPass(state->trace.conds)) {
		traceIteration = traceIteration + 1;
		state->trace.setCurrentBlock(entryBlock_);
		resume();
		++session_->stats_.iterations;
		if (parent_ == nullptr) {
			beginPass(traceIteration > 1);
		}
		try {
			body();
		} catch (const PausedPass&) {
			// the pass was finished by a merge and unwound (R4); this scope's pass ends here
			unwindThrown_ = false;
		}
		if (unwindThrown_) {
			// the body returned although the pass was unwound: user code swallowed the signal (`catch (...)`). The pass
			// is paused as before (R3) and this scope does not throw again.
			unwindThrown_ = false;
			unwindEnabled_ = false;
			++session_->stats_.unwindFallbacks;
		}
		if (parent_ == nullptr) {
			endPass();
		}
		if (optimistic_ && session_->forceRestarts_) {
			restart_ = true; // the test mode: every optimistic scope starts over once, to exercise the rollback
		}
		if (restart_) {
			restartScope();
			traceIteration = 0;
			continue;
		}
		if (parent_ != nullptr) {
			traceScopeExit();
		}
		assert(staticVars.empty() && "static variable stack not empty after tracing iteration");
	}
	if (checkpoint_) {
		state->trace.release(*checkpoint_);
		checkpoint_.reset();
	}
	optimistic_ = false;
	++session_->stats_.scopes;
	if (static_cast<uint64_t>(traceIteration) > session_->stats_.maxScopeIterations) {
		session_->hotTag_ = lastBranchTag_;
	}
	session_->stats_.maxScopeIterations = std::max<uint64_t>(session_->stats_.maxScopeIterations, traceIteration);
}
#if defined(__GNUC__) && !defined(__clang__)
#pragma GCC pop_options
#endif

void NirTracer::pauseAndUnwind() {
	pause();
	if (unwindEnabled_ && std::uncaught_exceptions() == 0) {
		// R4: the rest of the pass records nothing, so leave the body instead of running it out
		unwindThrown_ = true;
		++session_->stats_.unwoundPasses;
		throw PausedPass {};
	}
}

PausedPass NirTracer::finishPass() {
	pause();
	// unlike the unwinding of a merged pass this does not depend on an option: the code after an exit must not run
	unwindThrown_ = true;
	return {};
}

Snapshot NirTracer::recordSnapshot(bool force) {
	if (optimistic_ && !force) {
		return {};
	}
	++session_->stats_.snapshots;
	return {state->tagRecorder.createTag(), hashStaticVector(staticVars) ^ aliveVars.hash()};
}

namespace {
uint32_t mixOperand(uint64_t hash, uint64_t operand) {
	const uint64_t h = (hash ^ operand) * 0x9E3779B97F4A7C15ull;
	return static_cast<uint32_t>(h >> 32) | 1u; // never 0, which states no operands
}
template <typename... Refs>
uint32_t operandsOf(Op op, const Refs&... refs) {
	uint32_t hash = static_cast<uint32_t>(op) + 1;
	((hash = mixOperand(hash, refs.ref)), ...);
	return hash;
}
uint32_t operandsOf(std::span<const TypedValueRef> refs, const void* callee = nullptr, uint32_t calleeRef = 0) {
	uint32_t hash = mixOperand(calleeRef + 1, reinterpret_cast<uintptr_t>(callee));
	for (const auto& r : refs) {
		hash = mixOperand(hash, r.ref);
	}
	return hash;
}
} // namespace

bool NirTracer::isFollowing() {
	return state->explorer.mode() != PathExplorer::Mode::Record;
}

bool NirTracer::continueAfterMerge() {
	if (state->explorer.continueAfterMerge(state->trace.recs.size())) {
		enterPhase(Phase::Follow);
		return true;
	}
	pauseAndUnwind();
	return false;
}

template <typename Operands>
TypedValueRef& NirTracer::follow(Operands&& operands) {
	if (state->explorer.mode() == PathExplorer::Mode::Continue && session_->checkOperands_ &&
	    state->trace.atOperation()) {
		checkOperands(state->trace.currentRecordId(), operands());
	}
	return follow();
}

TypedValueRef& NirTracer::follow() {
	if (state->explorer.mode() == PathExplorer::Mode::Continue &&
	    !(state->explorer.spend() && state->trace.atOperation())) {
		// nothing to flip on the way, or the body left the recording: host state that no static_val tracks differs
		// between the paths that merged. The pass ends here, as it would have at the merge.
		pauseAndUnwind();
		return dummyRef_;
	}
	++session_->stats_.replayedOperations;
	result_ = state->trace.consumeOperation();
	return result_;
}

template <typename Operands, typename OnCreation>
TypedValueRef& NirTracer::traceOperation(Operands&& operands, OnCreation&& onCreation,
                                         const OperandConstants& constants) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (isFollowing()) {
		return follow(operands);
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	const auto existing = trace.tags.find(tag);
	if (existing == nir::NONE) {
		const auto first = trace.nextId();
		auto& result = onCreation(tag);
		// without a snapshot no path gets here again
		if (session_->checkOperands_ && tag.getTag() != nullptr && first < trace.meta.size()) {
			trace.meta[first].operands = operands();
		}
		return result;
	}
	// in its own block the operation is reached by a loop that never ends, which checkTag reports
	if (session_->checkOperands_ && trace.meta[existing].block != trace.currentBlock()) {
		checkOperands(existing, operands());
	}
	trace.checkTag(tag, constants); // merges
	// already explored from here
	return continueAfterMerge() ? follow(operands) : dummyRef_;
}

void NirTracer::checkOperands(uint32_t operation, uint32_t operands) {
	const auto& recorded = state->trace.meta[operation];
	if (recorded.operands == operands || recorded.operands == 0 || operands == 0 || !session_->checkOperands_) {
		return;
	}
	fail(makeDiagnostic(
	    "NAUT-T006", "operands differ per path",
	    "two paths reach the same operation with different operands, and the trace has room for those of "
	    "one of them only",
	    "use select(c, x, y) or copy into a val (`val<T> v = c ? x : y`) instead of using `c ? x : y` or "
	    "a reference to it as an operand; do not let a traced branch change plain C++ state"));
}

// ---- recording ---------------------------------------------------------------------------------------------------

void NirTracer::noteSource(uint32_t first) {
	if (!session_->recordSources_) [[likely]] {
		return;
	}
	// not the tag of the snapshot, which an optimistic scope does not take
	auto& tags = session_->operationTags_;
	if (tags.size() <= first) {
		tags.resize(first + 1, nullptr);
	}
	tags[first] = state->tagRecorder.createTag();
}

TypedValueRef& NirTracer::finish(uint32_t first, const Snapshot& tag, TypedValueRef result) {
	state->trace.markOperation(first, &tag, result);
	noteSource(first);
	result_ = result;
	return result_;
}

TypedValueRef& NirTracer::finish(uint32_t first, const Snapshot& tag, uint32_t resultRecord, Type resultType) {
	return finish(first, tag, TypedValueRef(resultType == Type::v ? 0 : resultRecord, resultType));
}

nir::Ref NirTracer::emit(NOp op, TypeId type, uint8_t flags, uint32_t a, uint32_t b, uint32_t c) {
	return state->trace.append(nir::Inst {static_cast<uint16_t>(op), static_cast<uint8_t>(type), flags, a, b, c});
}

nir::Ref NirTracer::emitCast(nir::Ref value, uint8_t kind, TypeId to) {
	return emit(NOp::Cast, to, kind, value);
}

nir::Ref NirTracer::emitConversion(const TypedValueRef& source, Type target) {
	auto from = typeInfo(source.type);
	auto to = typeInfo(target);
	const nir::Ref value = source.ref;
	enum : uint8_t { Sext, Zext, Trunc, SiToFp, UiToFp, FpToSi, FpToUi, FpExt, FpTrunc, Bitcast, PtrToInt, IntToPtr };
	auto isInt = [](TypeId t) {
		return nir::isInteger(t);
	};
	auto width = [](TypeId t) {
		return nir::sizeOf(t);
	};
	auto& module = state->trace.module();
	if (from.id == to.id) {
		// the same representation (int32 <-> uint32, ptr <-> ptr): a new variable with the same value
		return emit(NOp::Var, to.id, 0, value);
	}
	if (from.id == TypeId::Bool && isInt(to.id)) {
		return emitCast(value, Zext, to.id);
	}
	if ((isInt(from.id) || from.isFloat) && to.id == TypeId::Bool) {
		// C++ converts to bool by comparing with zero (a NaN is true); truncation to bool is not a NIR cast
		auto zero = module.consts.intern(from.id, nir::Provenance::Literal, 0);
		return emit(NOp::Cmp, TypeId::Bool, 1 /* ne */, value, zero);
	}
	if (from.id == TypeId::Bool && to.isFloat) {
		return emitCast(emitCast(value, Zext, TypeId::I32), UiToFp, to.id);
	}
	if (isInt(from.id) && isInt(to.id)) {
		if (width(to.id) > width(from.id)) {
			return emitCast(value, from.isSigned ? Sext : Zext, to.id);
		}
		return emitCast(value, Trunc, to.id);
	}
	if (isInt(from.id) && to.isFloat) {
		return emitCast(value, from.isSigned ? SiToFp : UiToFp, to.id);
	}
	if (from.isFloat && isInt(to.id)) {
		return emitCast(value, to.isSigned ? FpToSi : FpToUi, to.id);
	}
	if (from.id == TypeId::F32 && to.id == TypeId::F64) {
		return emitCast(value, FpExt, to.id);
	}
	if (from.id == TypeId::F64 && to.id == TypeId::F32) {
		return emitCast(value, FpTrunc, to.id);
	}
	if (from.id == TypeId::Ptr && isInt(to.id)) {
		auto asInt = emitCast(value, PtrToInt, TypeId::I64);
		return to.id == TypeId::I64 ? asInt : emitCast(asInt, Trunc, to.id);
	}
	if (from.id == TypeId::Ptr && to.isFloat) {
		return emitCast(emitCast(value, PtrToInt, TypeId::I64), UiToFp, to.id);
	}
	if (isInt(from.id) && to.id == TypeId::Ptr) {
		auto wide = from.id == TypeId::I64 ? value : emitCast(value, from.isSigned ? Sext : Zext, TypeId::I64);
		return emitCast(wide, IntToPtr, TypeId::Ptr);
	}
	throw RuntimeException(
	    fmt::format("NIR trace: no NIR cast from {} to {}", toString(source.type), toString(target)));
}

namespace {
nir::Inst instruction(NOp op, TypeId type, uint32_t a, uint32_t b = 0, uint32_t c = 0) {
	return {static_cast<uint16_t>(op), static_cast<uint8_t>(type), 0, a, b, c};
}
} // namespace

TypedValueRef& NirTracer::record(const Snapshot& tag, const nir::Inst& inst, Type type, uint32_t operands) {
	const auto id = state->trace.recordOperation(inst, tag, type, operands);
	noteSource(id);
	result_ = TypedValueRef(type == Type::v ? 0 : id, type);
	return result_;
}

uint32_t NirTracer::pointerEntry(nir::PointerKind kind, const void* address, uint8_t provenance) {
	auto& session = *session_->sessionState_;
	auto& module = state->trace.module();
	if (session.namer != nullptr || session.buildId) {
		// The entry is named here, as it is created, so that its mode and provenance are final before the eligibility
		// scan and every cache key (07 §3): the namer first, then the ELF build id and offset, else mode 0.
		auto it = session.namedAddresses.find(address);
		if (it == session.namedAddresses.end()) {
			SessionState::NamedAddress named;
			std::optional<std::string> name;
			if (session.namer != nullptr && *session.namer) {
				name = (*session.namer)(address);
			}
			if (name && !name->empty()) {
				named.mode = static_cast<uint8_t>(nir::PointerMode::PortableByName);
				named.nameId = module.internName(*name);
			} else if (const auto location = session.buildId ? process::locateInElf(address) : std::nullopt) {
				named.mode = static_cast<uint8_t>(nir::PointerMode::PortableBuildId);
				named.nameId = module.internName(location->buildId);
				named.address = location->offset;
			}
			it = session.namedAddresses.emplace(address, named).first;
		}
		if (it->second.mode != 0) {
			// a portable traced address is `Literal`; the other kinds carry no provenance (13 §4.7)
			const uint8_t portableProvenance = static_cast<uint8_t>(nir::Provenance::Literal);
			return module.internPointer(nir::PointerRecord {static_cast<uint8_t>(kind), it->second.mode,
			                                                portableProvenance, 0, it->second.nameId,
			                                                it->second.address, 0});
		}
	}
	session.processLocal = true;
	return module.internPointer(
	    nir::PointerRecord {static_cast<uint8_t>(kind), 0, provenance, 0, 0, reinterpret_cast<uintptr_t>(address), 0});
}

uint32_t NirTracer::pointerEntry(nir::PointerKind kind, std::string_view name) {
	auto& module = state->trace.module();
	return module.internPointer(
	    nir::PointerRecord {static_cast<uint8_t>(kind), static_cast<uint8_t>(nir::PointerMode::PortableByName),
	                        static_cast<uint8_t>(nir::Provenance::Literal), 0, module.internName(name), 0, 0});
}

uint32_t NirTracer::signatureOf(Type result, const std::vector<TypedValueRef>& arguments) {
	std::vector<nir::TypeWord> params;
	params.reserve(arguments.size());
	for (const auto& a : arguments) {
		params.push_back(typeWord(a.type));
	}
	return state->trace.module().internSignature(typeWord(result), params);
}

uint32_t NirTracer::externalCallee(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
                                   FunctionAttributes fnAttrs) {
	SessionState::CalleeCacheEntry* entry = nullptr;
	// four bits per argument type (a core Type has fewer than sixteen values; a call that passes a value of an
	// extension type is not cached)
	uint64_t types = 0;
	uint8_t typeBits = 0;
	if (arguments.size() <= SessionState::CALLEE_CACHE_MAX_ARGUMENTS) {
		for (const auto& a : arguments) {
			types = (types << 4) | static_cast<uint64_t>(a.type);
			typeBits |= static_cast<uint8_t>(a.type);
		}
	}
	if (arguments.size() <= SessionState::CALLEE_CACHE_MAX_ARGUMENTS && typeBits < 16) {
		const auto attrs = attrBits(fnAttrs);
		const uint64_t h = (reinterpret_cast<uintptr_t>(fptn) * 0x9E3779B97F4A7C15ull) ^
		                   (types * 0xC2B2AE3D27D4EB4Full) ^ (static_cast<uint64_t>(attrs) << 7) ^
		                   static_cast<uint64_t>(resultType);
		auto& cache = session_->sessionState_->calleeCache;
		if (cache == nullptr) {
			cache = std::make_unique<std::array<SessionState::CalleeCacheEntry, SessionState::CALLEE_CACHE_SIZE>>();
		}
		entry = &(*cache)[(h >> 24) % SessionState::CALLEE_CACHE_SIZE];
		if (entry->callee != nir::NONE && entry->target == fptn && entry->argumentTypes == types &&
		    entry->attrs == attrs && entry->resultType == static_cast<uint8_t>(resultType) &&
		    entry->argumentCount == arguments.size()) {
			return entry->callee;
		}
		entry->target = fptn;
		entry->argumentTypes = types;
		entry->attrs = attrs;
		entry->resultType = static_cast<uint8_t>(resultType);
		entry->argumentCount = static_cast<uint8_t>(arguments.size());
		entry->callee = nir::NONE;
	}
	nir::CalleeRecord record {};
	record.kind = static_cast<uint8_t>(nir::CalleeKind::External);
	record.signature = signatureOf(resultType, arguments);
	record.attrs = attrBits(fnAttrs);
	record.target = pointerEntry(nir::PointerKind::Callee, fptn, 0);
	const auto callee = state->trace.module().internCallee(record);
	if (entry != nullptr) {
		entry->callee = callee;
	}
	return callee;
}

uint32_t NirTracer::importedCallee(std::string_view moduleName, std::string_view functionName, Type resultType,
                                   const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) {
	auto& module = state->trace.module();
	auto& index = session_->sessionState_->importIndex;
	const auto moduleId = module.internName(moduleName);
	const auto functionId = module.internName(functionName);
	const auto signature = signatureOf(resultType, arguments);
	const auto attrs = attrBits(fnAttrs);
	// an import is one (module, function): the function of a module that is imported twice states one signature and
	// one set of assumptions, or the module would not link against one export
	const auto key = (static_cast<uint64_t>(moduleId) << 32) | functionId;
	auto it = index.find(key);
	if (it == index.end()) {
		it = index.emplace(key, module.addImport(nir::ImportRecord {moduleId, functionId, signature, attrs})).first;
	} else if (module.imports[it->second].signature != signature || module.imports[it->second].attrs != attrs) {
		throw RuntimeException(fmt::format("NIR trace: '{}'.'{}' is imported twice with a different signature or "
		                                   "different assumed attributes",
		                                   moduleName, functionName));
	}
	nir::CalleeRecord record {};
	record.kind = static_cast<uint8_t>(nir::CalleeKind::Imported);
	record.target = it->second;
	record.signature = signature;
	record.attrs = attrs;
	return module.internCallee(record);
}

TypedValueRef& NirTracer::traceImportedCall(std::string_view moduleName, std::string_view functionName, Type resultType,
                                            const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation(
	    [&] { return operandsOf(arguments); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    const auto first = state->trace.nextId();
		    const auto callee = importedCallee(moduleName, functionName, resultType, arguments, fnAttrs);
		    // no capture thunk: the engine bridges exceptions between Nautilus frames itself (13 §5.7)
		    return recordCallRecord(first, tag, callee, true, resultType, arguments, fnAttrs, false, nullptr);
	    });
}

uint32_t NirTracer::internalCallee(uint32_t functionIndex) {
	auto& session = *session_->sessionState_;
	if (session.functionStates[functionIndex].callee == nir::NONE) {
		// the signature and the attributes are those of the function, which is only known when it is traced: they are
		// written in when the session ends (SessionState::finish)
		nir::CalleeRecord record {};
		record.kind = static_cast<uint8_t>(nir::CalleeKind::Internal);
		record.target = functionIndex;
		session.module.callees.push_back(record);
		session.functionStates[functionIndex].callee = static_cast<uint32_t>(session.module.callees.size() - 1);
	}
	return session.functionStates[functionIndex].callee;
}

uint32_t NirTracer::cleanupList() {
	auto& module = state->trace.module();
	if (activeDestructors.empty()) {
		// nearly every call: nothing to destroy, and no list to put together on the heap
		constexpr uint32_t none[] = {0};
		return module.addExtra(none);
	}
	std::vector<uint32_t> list;
	list.reserve(1 + 2 * activeDestructors.size());
	list.push_back(static_cast<uint32_t>(activeDestructors.size()));
	// destruction order (13 §3.4): the reverse of the order the objects were registered in
	for (auto it = activeDestructors.rbegin(); it != activeDestructors.rend(); ++it) {
		const auto& d = *it;
		nir::CalleeRecord record {};
		record.kind = static_cast<uint8_t>(nir::CalleeKind::External);
		record.target = pointerEntry(nir::PointerKind::Destructor, d.ptr, 0);
		nir::TypeWord param[] = {nir::makeTypeWord(TypeId::Ptr)};
		record.signature = module.internSignature(nir::makeTypeWord(TypeId::Void), param);
		record.attrs = nir::AttrNoUnwind;
		list.push_back(module.internCallee(record));
		list.push_back(d.address.ref);
	}
	return module.addExtra(list);
}

// ---- the traced operations ---------------------------------------------------------------------------------------

TypedValueRef& NirTracer::registerFunctionArgument(Type type, size_t index) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (parent_ != nullptr) {
		throw RuntimeException("Invalid region()" + describeCurrentFunction() +
		                       ": a region body has no arguments of its own.");
	}
	auto& trace = state->trace;
	if (trace.parameters.size() <= index) {
		trace.parameters.resize(index + 1, 0);
	}
	if (trace.parameters[index] == 0) {
		nir::Inst inst {};
		inst.op = static_cast<uint16_t>(NOp::BlockArg);
		inst.type = static_cast<uint8_t>(typeInfo(type).id);
		inst.a = static_cast<uint32_t>(index);
		const auto id = trace.addParameter(inst, type);
		trace.parameters[index] = id;
	}
	result_ = TypedValueRef(trace.parameters[index], type);
	return result_;
}

TypedValueRef& NirTracer::traceConstant(Type type, const ConstantLiteral& value) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (isFollowing()) {
		return follow();
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	auto& module = trace.module();
	const auto existing = trace.tags.find(tag);
	const auto first = trace.nextId();
	const auto info = typeInfo(type);

	nir::Ref created;
	if (info.id == TypeId::Ptr) {
		// a traced pointer is never a constant: it is a ptr.const of a pointers entry (01 §6)
		auto address = std::get<void*>(value);
		if (address == nullptr) {
			created = emit(NOp::PtrConst, TypeId::Ptr, 0, nir::NONE);
		} else {
			const auto entry = pointerEntry(nir::PointerKind::TracedAddress, address,
			                                static_cast<uint8_t>(nir::Provenance::RawProcessValue));
			created = emit(NOp::PtrConst, TypeId::Ptr, 0, entry);
		}
		if (existing != nir::NONE) {
			// the same call site reached on another path: a write onto the variable the first visit made (#95)
			const auto original = TypedValueRef(trace.meta[existing].result, type);
			emit(NOp::Assign, TypeId::Void, 0, original.ref, created);
			return finish(first, tag, original);
		}
		return finish(first, tag, created, type);
	}
	const auto constant = module.consts.intern(info.id, nir::Provenance::Literal, literalBits(value));
	if (existing != nir::NONE) {
		const auto original = TypedValueRef(trace.meta[existing].result, type);
		emit(NOp::Assign, TypeId::Void, 0, original.ref, constant);
		return finish(first, tag, original);
	}
	return record(tag, instruction(NOp::Var, info.id, constant), type);
}

TypedValueRef NirTracer::constantOperand(Type type, uint64_t bits) {
	if (paused_ || isFollowing()) {
		return {nir::CONST_BIT, type}; // some constant: the operation is recorded already
	}
	return {state->trace.module().consts.intern(typeInfo(type).id, nir::Provenance::Literal, bits), type};
}

TypedValueRef& NirTracer::traceAlloca(size_t size, size_t align) {
	return traceOperation([] { return 0u; },
	                      [&, size, align](Snapshot& tag) -> TypedValueRef& {
		                      auto& trace = state->trace;
		                      const auto first = trace.nextId();
		                      const auto index = static_cast<uint32_t>(trace.allocas.size());
		                      trace.allocas.push_back({static_cast<uint32_t>(size), static_cast<uint32_t>(align)});
		                      const auto id = emit(NOp::Alloca, TypeId::Ptr, 0, index);
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

TypedValueRef& NirTracer::traceCopy(TypedValueRef ref) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const bool explicitCopy = std::exchange(nextCopyExplicit_, false);
	if (isFollowing()) {
		return follow([&] { return operandsOf(ASSIGN, ref); });
	}
	++(explicitCopy ? session_->stats_.copiesExplicit : session_->stats_.copiesConstruct);
	if (session_->recordCopySites_) [[unlikely]] {
		session_->copyTags_.push_back(state->tagRecorder.createTag());
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	if (const auto existing = trace.tags.find(tag); existing != nir::NONE) {
		const auto first = trace.nextId();
		// This copy's call site was already reached by a different path (the other arm of a native `c ? a : b`): the
		// source differs per path, so this is no control-flow merge. It writes the new source onto the variable of the
		// first visit (#95), and the value of the copy stays that variable.
		const auto original = TypedValueRef(trace.meta[existing].result, ref.type);
		emit(NOp::Assign, TypeId::Void, 0, original.ref, ref.ref);
		trace.meta[first].operands = operandsOf(ASSIGN, ref);
		return finish(first, tag, original);
	}
	return record(tag, instruction(NOp::Var, typeInfo(ref.type).id, ref.ref), ref.type, operandsOf(ASSIGN, ref));
}

namespace {

/// How a binary operation of the tracing interface is written in NIR.
struct BinaryOperation {
	enum Kind : uint8_t {
		Special, ///< see `specialBinaryInst`
		Result,  ///< one instruction of the result type
		Fixed,   ///< one instruction of the type `type`
	};
	NOp op = NOp::Add;
	Kind kind = Special;
	TypeId type = TypeId::Void;
	uint8_t flags = 0;
};

constexpr auto binaryOperations = [] {
	std::array<BinaryOperation, static_cast<size_t>(FUNC_ADDR) + 1> table {};
	table[ADD] = {NOp::Add, BinaryOperation::Result};
	table[SUB] = {NOp::Sub, BinaryOperation::Result};
	table[MUL] = {NOp::Mul, BinaryOperation::Result};
	table[LSH] = {NOp::Shl, BinaryOperation::Result};
	table[RSH] = {NOp::Shr, BinaryOperation::Special};
	table[DIV] = {NOp::Div, BinaryOperation::Special};
	table[MOD] = {NOp::Rem, BinaryOperation::Special};
	table[BAND] = {NOp::BAnd, BinaryOperation::Special};
	table[BOR] = {NOp::BOr, BinaryOperation::Special};
	table[BXOR] = {NOp::BXor, BinaryOperation::Special};
	// the flags of a comparison are its predicate
	table[EQ] = {NOp::Cmp, BinaryOperation::Fixed, TypeId::Bool, 0};
	table[NEQ] = {NOp::Cmp, BinaryOperation::Fixed, TypeId::Bool, 1};
	table[LT] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 2};
	table[LTE] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 3};
	table[GT] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 4};
	table[GTE] = {NOp::Cmp, BinaryOperation::Special, TypeId::Bool, 5};
	table[AND] = {NOp::And, BinaryOperation::Fixed, TypeId::Bool};
	table[OR] = {NOp::Or, BinaryOperation::Fixed, TypeId::Bool};
	table[STORE] = {NOp::Store, BinaryOperation::Fixed, TypeId::Void};
	return table;
}();

} // namespace

inline nir::Inst NirTracer::binaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	const auto operation = op < binaryOperations.size() ? binaryOperations[op] : BinaryOperation {};
	const auto type = operation.kind == BinaryOperation::Fixed ? operation.type : typeInfo(resultType).id;
	if (operation.kind == BinaryOperation::Special || type == TypeId::Ptr) [[unlikely]] {
		return specialBinaryInst(op, resultType, left, right);
	}
	return {static_cast<uint16_t>(operation.op), static_cast<uint8_t>(type), operation.flags, left.ref, right.ref, 0};
}

nir::Inst NirTracer::specialBinaryInst(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	const auto operation = op < binaryOperations.size() ? binaryOperations[op] : BinaryOperation {};
	const auto result = typeInfo(resultType);
	nir::Inst inst {
	    static_cast<uint16_t>(operation.op), static_cast<uint8_t>(result.id), operation.flags, left.ref, right.ref, 0};
	switch (op) {
	case LT:
	case LTE:
	case GT:
	case GTE: {
		inst.type = static_cast<uint8_t>(TypeId::Bool);
		const auto operand = typeInfo(left.type);
		inst.flags |= nir::isInteger(operand.id) && !operand.isSigned ? 8 : 0; // an order of unsigned values
		break;
	}
	case ADD:
	case SUB:
		// pointer arithmetic takes a 64-bit byte offset
		if (result.id == TypeId::Ptr) {
			if (const auto offset = typeInfo(right.type); offset.id != TypeId::I64) {
				inst.b = emitCast(right.ref, offset.isSigned ? 0 : 1, TypeId::I64);
			}
		}
		break;
	case RSH:
		inst.flags = result.isSigned ? 0 : 1; // 1: logical
		break;
	case DIV:
	case MOD:
		if (!result.isFloat) {
			// an integer division is checked until the conversion proves its divisor safe: it carries the cleanup list
			// of the destructors that are live here (13 §5.10)
			inst.flags = static_cast<uint8_t>((result.isSigned ? 0 : 1) | 2);
			inst.c = cleanupList();
		}
		break;
	case BAND:
	case BOR:
	case BXOR:
		// val<bool>'s `&`, `|` and `^` combine two values of a 0/1 domain: NIR has no bitwise operation on `bool`
		if (resultType == Type::b) {
			inst.op = static_cast<uint16_t>(op == BAND ? NOp::And : op == BOR ? NOp::Or : NOp::Cmp);
			inst.flags = op == BXOR ? 1 /* ne */ : 0;
		}
		break;
	default:
		if (operation.kind == BinaryOperation::Special) {
			throw RuntimeException(fmt::format("NIR trace: {} is not a binary operation", toString(op)));
		}
		break;
	}
	return inst;
}

TypedValueRef& NirTracer::traceBinaryOp(Op op, Type resultType, TypedValueRef left, TypedValueRef right) {
	const OperandConstants constants {nir::isConstRef(left.ref) ? left.ref : nir::NONE,
	                                  nir::isConstRef(right.ref) ? right.ref : nir::NONE};
	return traceOperation(
	    [&]() __attribute__((always_inline)) {
		    // paths may have different constants, which their merge takes care of
		    return operandsOf(op, constants.a == nir::NONE ? left : TypedValueRef(nir::CONST_BIT, left.type),
		                      constants.b == nir::NONE ? right : TypedValueRef(nir::CONST_BIT, right.type));
	    },
	    [&](const Snapshot& tag) -> TypedValueRef& {
		    const auto first = state->trace.nextId();
		    const auto inst = binaryInst(op, resultType, left, right);
		    const auto type = op == STORE ? Type::v : resultType;
		    if (state->trace.nextId() != first) [[unlikely]] {
			    return finish(first, tag, state->trace.append(inst), type); // a conversion and the operation
		    }
		    return record(tag, inst, type);
	    },
	    constants);
}

TypedValueRef& NirTracer::traceUnaryOp(Op op, Type resultType, TypedValueRef input) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation(
	    [&] { return operandsOf(op, input); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    const auto first = state->trace.nextId();
		    nir::Ref id = 0;
		    switch (op) {
		    case NOT:
			    return record(tag, instruction(NOp::Not, TypeId::Bool, input.ref), resultType);
		    case NEGATE: {
			    auto t = typeInfo(resultType);
			    id = emit(t.isFloat ? NOp::FNeg : NOp::BNot, t.id, 0, input.ref);
			    break;
		    }
		    case CAST:
			    id = emitConversion(input, resultType);
			    break;
		    case LOAD:
			    return record(tag, instruction(NOp::Load, typeInfo(resultType).id, input.ref), resultType);
		    default:
			    throw RuntimeException(fmt::format("NIR trace: {} is not a unary operation", toString(op)));
		    }
		    return finish(first, tag, id, resultType);
	    });
}

TypedValueRef& NirTracer::traceTernaryOp(Op op, Type resultType, TypedValueRef a, TypedValueRef b, TypedValueRef c) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation(
	    [&] { return operandsOf(op, a, b, c); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    if (op != SELECT) {
			    throw RuntimeException(fmt::format("NIR trace: {} is not a ternary operation", toString(op)));
		    }
		    return record(tag, instruction(NOp::Select, typeInfo(resultType).id, a.ref, b.ref, c.ref), resultType);
	    });
}

void NirTracer::traceReturnOperation(Type resultType, TypedValueRef ref) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	if (parent_ != nullptr) {
		throw RuntimeException("Invalid region()" + describeCurrentFunction() +
		                       ": a region body returns void and cannot return from the enclosing "
		                       "function; assign to a val<T> captured by reference instead.");
	}
	if (state->explorer.mode() == PathExplorer::Mode::Continue) {
		pause(); // a pass that went on after a merge reached the end of the function
		return;
	}
	if (isFollowing()) {
		follow();
		return;
	}
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	const auto first = trace.nextId();
	emit(NOp::Ret, TypeId::Void, 0, ref.type == Type::v ? nir::NONE : ref.ref);
	// the type of what is returned is kept on the record, for the signature
	trace.markOperation(first, &tag, TypedValueRef(0, ref.type == Type::v ? resultType : ref.type));
	noteSource(first);
	if (ref.type == Type::v) {
		trace.meta[first].type = Type::v;
	}
	trace.returns.push_back(first);
}

void NirTracer::traceAssignment(TypedValueRef target, TypedValueRef source, Type) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	const auto operands = [&] {
		return operandsOf(ASSIGN, target, source);
	};
	if (isFollowing()) {
		follow(operands);
		return;
	}
	++session_->stats_.copiesAssign;
	auto tag = recordSnapshot();
	auto& trace = state->trace;
	// A tag match does not by itself prove this assignment re-enters a loop or an if/else merge: the same call-stack
	// shape can be reached while assigning a different target (two sibling arguments of one call, two slots of an
	// array assigned in one loop, #382). Only an assignment of the same target at the same tag is a re-entry.
	if (const auto existing = trace.tags.find(tag); existing != nir::NONE) {
		const auto& record = trace.recs[existing];
		if (record.op != static_cast<uint16_t>(NOp::Assign) || record.a != target.ref) {
			const auto first = trace.nextId();
			emit(NOp::Assign, TypeId::Void, 0, target.ref, source.ref);
			trace.markOperation(first, &tag, TypedValueRef(0, Type::v));
			noteSource(first);
			return;
		}
		if (trace.meta[existing].block != trace.currentBlock()) {
			checkOperands(existing, operands());
		}
		trace.checkTag(tag); // merges
		if (continueAfterMerge()) {
			follow(operands);
		}
		return;
	}
	noteSource(trace.recordOperation(instruction(NOp::Assign, TypeId::Void, target.ref, source.ref), tag, Type::v,
	                                 operands()));
}

bool NirTracer::traceBool(TypedValueRef value, double probability) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		// in passive mode, return false to guarantee loop termination
		return false;
	}
	if (optimistic_) {
		// an implicit branch in a scope that records without snapshots: the scope starts over with them (01 §5.2)
		requestRestart();
		return false;
	}
	auto& trace = state->trace;
	const bool recording = !isFollowing();
	// The snapshot of an open branch that a pass reaches after a merge is compared with the one it was recorded with,
	// and a tag holds the address of this call, so both have to come from one place in the machine code too. A
	// condition around the call lets a compiler copy it per path (clang 22 does): it is unconditional.
	const Snapshot tag = branchSnapshot(needsBranchSnapshot());
	if (recording && trace.checkTag(tag)) {
		// two new blocks, one per direction, and the branch that ends the current one
		const auto trueBlock = trace.createBlock();
		trace.blocks[trueBlock].preds.push_back(trace.currentBlock());
		const auto falseBlock = trace.createBlock();
		trace.blocks[falseBlock].preds.push_back(trace.currentBlock());
		const auto condIndex = static_cast<uint32_t>(trace.conds.size());
		trace.conds.push_back({probabilityWord(probability), falseBlock});
		const auto first = trace.nextId();
		emit(NOp::CondBr, TypeId::Void, 0, value.ref, trueBlock, condIndex);
		trace.markOperation(first, &tag, TypedValueRef(0, Type::v));
		noteSource(first);
		trace.meta[first].operands = operandsOf(JMP, value);
		lastBranchTag_ = tag.getTag();
		state->explorer.recorded(trace.conds, condIndex);
		trace.setCurrentBlock(trueBlock);
		return true;
	}
	// a merge with a recorded branch, whose directions the pass may still flip, or a branch of the followed path
	if (recording && !continueAfterMerge()) {
		return false;
	}
	if (state->explorer.mode() == PathExplorer::Mode::Continue && trace.atBranch()) {
		checkOperands(trace.currentRecordId(), operandsOf(JMP, value));
	}
	const auto direction = followBranch(tag);
	if (!direction) {
		pauseAndUnwind();
		return false;
	}
	const auto& branch = trace.currentRecord();
	trace.setCurrentBlock(*direction ? branch.b : trace.conds[branch.c].falseBlock);
	return *direction;
}

// ---- `&&` and `||`
// ---------------------------------------------------------------------------------------------------
//
// The operators of `val<T>` are overloads, so C++ evaluates both operands while it traces; what must not happen is that
// the compiled code does. The left operand tells the tracer when it is done (`traceShortCircuit`, a copy of it: the
// marker), the operator tells it when the right one is (`traceShortCircuitEnd`), and everything recorded in between
// belongs to the right operand. The tracer puts that under a branch on the marker, by splitting the block behind the
// marker. Both sides of that branch exist after the one pass that recorded the right operand, so it costs no pass,
// unlike a branch that native control flow makes (`traceBool`).
//
// Most right operands are a comparison or two. Those are evaluated whatever the left operand is, and the operator is
// the `and` or `or` it was before: a branch would cost more than it skips, here and in the compiled code.

namespace {
/// The most records of a right operand that are evaluated without need. A longer one is worth a branch.
constexpr uint32_t MAX_SPECULATED_RECORDS = 8;
} // namespace

bool NirTracer::speculatesShortCircuit(uint32_t marker) const {
	const auto& trace = state->trace;
	const auto next = trace.nextId();
	if (marker == 0 || marker >= next || trace.recs[marker].op != static_cast<uint16_t>(NOp::Var)) {
		// no marker to split at: a pass that left the recording (host state that no static_val tracks)
		return true;
	}
	const auto block = trace.currentBlock();
	if (trace.meta[marker].block != block || next - marker - 1 > MAX_SPECULATED_RECORDS) {
		return false; // control flow in the right operand, or a long one
	}
	for (auto id = marker + 1; id < next; ++id) {
		const auto& record = trace.recs[id];
		if (trace.meta[id].block != block) {
			return false;
		}
		if (record.op == static_cast<uint16_t>(NOp::Var)) {
			continue;
		}
		if (record.op == static_cast<uint16_t>(NOp::Assign)) {
			// a variable of the right operand itself; one that is older is seen by the code after the operator
			if (record.a <= marker) {
				return false;
			}
			continue;
		}
		// NIR defines every pure operation for all operands (06 §4): none faults, none is undefined
		const auto* info = nir::coreOpInfo(record.op);
		if (info == nullptr || (info->flags & nir::OpPure) == 0) {
			return false;
		}
	}
	return true;
}

TypedValueRef& NirTracer::traceShortCircuit(TypedValueRef left) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (!session_->shortCircuit_) {
		// the operator is the `and` or `or` of both operands, and the left one needs no mark
		result_ = left;
		return result_;
	}
	// A snapshot, like any operation: a path that reaches the operator again merges here, in front of the branch.
	auto& result = traceOperation([&] { return operandsOf(ASSIGN, left); },
	                              [&](Snapshot& tag) -> TypedValueRef& {
		                              const auto first = state->trace.nextId();
		                              const auto id = emit(NOp::Var, TypeId::Bool, 0, left.ref);
		                              return finish(first, tag, id, Type::b);
	                              });
	if (!paused_ && isFollowing()) {
		state->trace.enterShortCircuit();
	}
	return result;
}

TypedValueRef& NirTracer::traceShortCircuitEnd(Op op, TypedValueRef marker, TypedValueRef right, double probability) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	if (!session_->shortCircuit_) {
		return traceBinaryOp(op, Type::b, marker, right);
	}
	const auto operands = [&] {
		return operandsOf(op, marker, right);
	};
	if (isFollowing()) {
		return follow(operands);
	}
	// No snapshot: the marker has one. A path that records here came past the marker without a merge, so this is
	// either the first time the operator is recorded or another path through a right operand with a native branch, and
	// neither could merge here. That leaves the operator at one snapshot, which is what an `and` costs.
	const Snapshot untagged;
	auto& trace = state->trace;
	if (speculatesShortCircuit(marker.ref)) {
		const auto first = trace.nextId();
		// the left operand itself, which nothing assigned since the marker copied it
		const auto left =
		    marker.ref != 0 && marker.ref < first && trace.recs[marker.ref].op == static_cast<uint16_t>(NOp::Var)
		        ? trace.recs[marker.ref].a
		        : marker.ref;
		const auto id = emit(op == AND ? NOp::And : NOp::Or, TypeId::Bool, 0, left, right.ref);
		trace.meta[id].operands = operands();
		return finish(first, untagged, id, Type::b);
	}
	// The marker is the variable of the result: the left operand where the right one is skipped. A right operand with
	// a native branch gets here once per path through it; the first one splits. The others record on, and merge where
	// their state is the recorded one again, like any two paths.
	const bool split = !trace.isShortCircuit(marker.ref);
	const auto join = split ? trace.splitShortCircuit(marker.ref, op == AND, probabilityWord(probability)) : 0;
	const auto first = trace.nextId();
	emit(NOp::Assign, TypeId::Void, 0, marker.ref, right.ref);
	trace.meta[first].operands = operands();
	finish(first, untagged, TypedValueRef(marker.ref, Type::b));
	if (split) {
		++session_->stats_.shortCircuits;
		jumpTo(join);
		trace.setCurrentBlock(join);
	}
	return result_;
}

__attribute__((noinline)) bool NirTracer::needsBranchSnapshot() {
	auto& trace = state->trace;
	const auto mode = state->explorer.mode();
	return mode == PathExplorer::Mode::Record || (mode == PathExplorer::Mode::Continue && trace.atBranch() &&
	                                              !trace.conds[trace.currentRecord().c].falseExplored);
}

__attribute__((noinline)) Snapshot NirTracer::branchSnapshot(bool needed) {
	return needed ? recordSnapshot() : Snapshot();
}

std::optional<bool> NirTracer::followBranch(const Snapshot& tag) {
	auto& trace = state->trace;
	auto& explorer = state->explorer;
	++session_->stats_.replayedOperations;
	bool direction = false;
	if (explorer.mode() == PathExplorer::Mode::Replay) {
		const auto& branch = trace.currentRecord();
		assert(branch.op == static_cast<uint16_t>(NOp::CondBr));
		direction = explorer.replay(trace.conds, branch.c);
	} else {
		if (!trace.atBranch()) {
			return std::nullopt;
		}
		const auto cond = trace.currentRecord().c;
		if (trace.conds[cond].falseExplored) {
			if (!explorer.pass(trace.conds, cond, direction)) {
				return std::nullopt;
			}
		} else {
			// The false side is recorded from here on, so the state has to be the one the branch was recorded in. It is
			// after a merge, unless host state that no static_val tracks sent the body another way since: then the
			// branch waits for its replay.
			if (trace.tags.find(tag) != trace.currentRecordId()) {
				return std::nullopt;
			}
			direction = explorer.flip(trace.conds, cond);
		}
	}
	if (explorer.mode() == PathExplorer::Mode::Record) {
		enterPhase(Phase::Record);
	}
	return direction;
}

TypedValueRef& NirTracer::traceCall(void* fptn, Type resultType, const std::vector<TypedValueRef>& arguments,
                                    FunctionAttributes fnAttrs) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation([&] { return operandsOf(arguments, fptn); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto first = state->trace.nextId();
		                      const auto callee = externalCallee(fptn, resultType, arguments, fnAttrs);
		                      return recordCallRecord(first, tag, callee, false, resultType, arguments, fnAttrs, true,
		                                              nullptr);
	                      });
}

TypedValueRef& NirTracer::traceCallWithExceptionHandling(void* fptn, Type resultType,
                                                         const std::vector<TypedValueRef>& arguments,
                                                         FunctionAttributes fnAttrs, void* captureFunc) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation([&] { return operandsOf(arguments, fptn); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto first = state->trace.nextId();
		                      const auto callee = externalCallee(fptn, resultType, arguments, fnAttrs);
		                      return recordCallRecord(first, tag, callee, true, resultType, arguments, fnAttrs, true,
		                                              captureFunc);
	                      });
}

TypedValueRef& NirTracer::traceIndirectCall(const TypedValueRef& fnPtrRef, Type resultType,
                                            const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs,
                                            void* captureFunc) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation([&] { return operandsOf(arguments, nullptr, fnPtrRef.ref); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      return recordIndirectCall(tag, false, fnPtrRef, resultType, arguments, fnAttrs,
		                                                captureFunc);
	                      });
}

TypedValueRef& NirTracer::traceIndirectCallWithExceptionHandling(const TypedValueRef& fnPtrRef, Type resultType,
                                                                 const std::vector<TypedValueRef>& arguments,
                                                                 FunctionAttributes fnAttrs, void* captureFunc) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	return traceOperation([&] { return operandsOf(arguments, nullptr, fnPtrRef.ref); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      return recordIndirectCall(tag, true, fnPtrRef, resultType, arguments, fnAttrs,
		                                                captureFunc);
	                      });
}

TypedValueRef& NirTracer::recordCallRecord(uint32_t first, const Snapshot& tag, uint32_t callee, bool exceptionHandling,
                                           Type resultType, const std::vector<TypedValueRef>& arguments,
                                           FunctionAttributes fnAttrs, bool external, void* captureFunc) {
	const bool mayThrow = exceptionHandling && !fnAttrs.noUnwind;
	// [argument count, arguments, cleanup list or NO_UNWIND, capture thunk]; a call with few arguments needs no heap
	uint32_t inlineWords[24];
	std::vector<uint32_t> heapWords;
	uint32_t* words = inlineWords;
	if (arguments.size() + 3 > std::size(inlineWords)) {
		heapWords.resize(arguments.size() + 3);
		words = heapWords.data();
	}
	size_t used = 0;
	words[used++] = static_cast<uint32_t>(arguments.size());
	for (const auto& a : arguments) {
		words[used++] = a.ref;
	}
	uint32_t thunk = nir::NONE;
	if (mayThrow) {
		words[used++] = cleanupList();
		if (external) {
			if (captureFunc == nullptr) {
				throw RuntimeException("NIR trace: a may-throw external call has no capture thunk");
			}
			thunk = pointerEntry(nir::PointerKind::CaptureThunk, captureFunc, 0);
		}
	} else {
		words[used++] = nir::NO_UNWIND;
	}
	words[used++] = thunk;
	const auto id = emit(NOp::Call, typeInfo(resultType).id, 0, callee, 0,
	                     state->trace.module().addExtra(std::span<const uint32_t>(words, used)));
	return finish(first, tag, id, resultType);
}

TypedValueRef& NirTracer::recordIndirectCall(const Snapshot& tag, bool exceptionHandling, const TypedValueRef& fnPtrRef,
                                             Type resultType, const std::vector<TypedValueRef>& arguments,
                                             FunctionAttributes fnAttrs, void* captureFunc) {
	auto& trace = state->trace;
	const auto first = trace.nextId();
	const auto signature = signatureOf(resultType, arguments);
	const bool mayThrow = exceptionHandling && !fnAttrs.noUnwind;
	std::vector<uint32_t> words;
	words.push_back(static_cast<uint32_t>(arguments.size()));
	for (const auto& a : arguments) {
		words.push_back(a.ref);
	}
	uint32_t thunk = nir::NONE;
	if (mayThrow) {
		words.push_back(cleanupList());
		if (captureFunc == nullptr) {
			throw RuntimeException("NIR trace: a may-throw indirect call has no capture thunk");
		}
		thunk = pointerEntry(nir::PointerKind::CaptureThunk, captureFunc, 0);
	} else {
		words.push_back(nir::NO_UNWIND);
	}
	words.push_back(thunk);
	words.push_back(attrBits(fnAttrs));
	const auto id =
	    emit(NOp::CallIndirect, typeInfo(resultType).id, 0, fnPtrRef.ref, signature, trace.module().addExtra(words));
	return finish(first, tag, id, resultType);
}

uint32_t NirTracer::nautilusFunctionIndex(const NautilusFunctionDefinition* definition,
                                          const std::function<void()>& fwrapper, FunctionAttributes fnAttrs,
                                          bool takesAddress) {
	auto& session = *session_->sessionState_;
	uint32_t index;
	if (const auto it = session.registeredFunctions.find(definition); it != session.registeredFunctions.end()) {
		index = it->second;
	} else {
		// registered for tracing on first sight, by its name (two functions of one name get distinct ones)
		std::string name = definition->name();
		if (session.usedFunctionNames.contains(name)) {
			const std::string base = name;
			uint32_t suffix = 1;
			do {
				++suffix;
				name = base + "_" + std::to_string(suffix);
			} while (session.usedFunctionNames.contains(name));
			log::warn("Two distinct NautilusFunctions are named '{}'; tracing the second as '{}'. Give them distinct "
			          "names to keep generated code readable.",
			          base, name);
		}
		session.usedFunctionNames.insert(name);
		index = session.indexOf(name);
		session.registeredFunctions.emplace(definition, index);
		session.functionsToTrace.push_back(
		    compiler::CompilableFunction(name, fwrapper, definition->attributes(), definition, definition->location()));
	}
	// what every call of the function states is what the function may be assumed to guarantee; taking the address
	// makes no promise
	session.noteCallAttributes(index, takesAddress ? 0u : attrBits(fnAttrs));
	return index;
}

TypedValueRef& NirTracer::traceNautilusCall(const NautilusFunctionDefinition* definition,
                                            const std::function<void()>& fwrapper, Type resultType,
                                            const std::vector<TypedValueRef>& arguments, FunctionAttributes fnAttrs) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const auto function = nautilusFunctionIndex(definition, fwrapper, fnAttrs, false);
	return traceOperation([&] { return operandsOf(arguments); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto first = state->trace.nextId();
		                      return recordCallRecord(first, tag, internalCallee(function), false, resultType,
		                                              arguments, fnAttrs, false, nullptr);
	                      });
}

TypedValueRef& NirTracer::traceNautilusCallWithExceptionHandling(const NautilusFunctionDefinition* definition,
                                                                 const std::function<void()>& fwrapper, Type resultType,
                                                                 const std::vector<TypedValueRef>& arguments,
                                                                 FunctionAttributes fnAttrs) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const auto function = nautilusFunctionIndex(definition, fwrapper, fnAttrs, false);
	return traceOperation([&] { return operandsOf(arguments); },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto first = state->trace.nextId();
		                      return recordCallRecord(first, tag, internalCallee(function), true, resultType, arguments,
		                                              fnAttrs, false, nullptr);
	                      });
}

TypedValueRef& NirTracer::traceNautilusFunctionPtr(const NautilusFunctionDefinition* definition,
                                                   const std::function<void()>& fwrapper) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const auto function = nautilusFunctionIndex(definition, fwrapper, {}, true);
	return traceOperation([] { return 0u; },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      const auto first = state->trace.nextId();
		                      const auto id = emit(NOp::FuncAddr, TypeId::Ptr, 0, internalCallee(function));
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

TypedValueRef& NirTracer::traceExtOp(uint16_t opcode, uint8_t resultType, std::span<const TypedValueRef> inputs,
                                     std::span<const uint32_t> immediates, uint8_t flags) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return dummyRef_;
	}
	const auto* info = ext::ExtensionRegistry::instance().op(opcode);
	if (info == nullptr) {
		throw RuntimeException(fmt::format("NIR trace: extension operation {} is not registered", opcode));
	}
	// the type of the `val` that receives the result
	const bool extensionResult = nir::isExtension(static_cast<TypeId>(resultType));
	if (extensionResult && ext::ExtensionRegistry::instance().type(resultType) == nullptr) {
		throw RuntimeException(fmt::format("NIR trace: the result type of '{}' is not registered", info->name));
	}
	Type valType = extensionResult ? extensionType(resultType) : Type::v;
	bool known = extensionResult || resultType == static_cast<uint8_t>(TypeId::Void);
	for (auto t : {Type::b, Type::i8, Type::i16, Type::i32, Type::i64, Type::ui8, Type::ui16, Type::ui32, Type::ui64,
	               Type::f32, Type::f64, Type::ptr}) {
		if (known) {
			break;
		}
		if (static_cast<uint8_t>(typeInfo(t).id) == resultType) {
			valType = t;
			known = true;
			break; // signed before unsigned: the TypeId does not say, and the caller knows its C++ type
		}
	}
	if (!known) {
		throw RuntimeException(fmt::format("NIR trace: '{}' has no result type {}", info->name, resultType));
	}
	return traceOperation(
	    [&] { return operandsOf(inputs, nullptr, opcode); },
	    [&](Snapshot& tag) -> TypedValueRef& {
		    auto& trace = state->trace;
		    const auto first = trace.nextId();
		    // each field takes the next input or immediate, a list field all that are left as the words of its payload
		    size_t nextInput = 0, nextImmediate = 0;
		    const auto input = [&] {
			    if (nextInput >= inputs.size()) {
				    throw RuntimeException(fmt::format("NIR trace: '{}' is missing operands", info->name));
			    }
			    return inputs[nextInput++].ref;
		    };
		    const auto immediate = [&] {
			    if (nextImmediate >= immediates.size()) {
				    throw RuntimeException(fmt::format("NIR trace: '{}' is missing an immediate", info->name));
			    }
			    return immediates[nextImmediate++];
		    };
		    uint32_t fields[3] = {0, 0, 0};
		    const ext::FieldKind kinds[3] = {info->shape.a, info->shape.b, info->shape.c};
		    for (int f = 0; f < 3; ++f) {
			    switch (kinds[f]) {
			    case ext::FieldKind::Unused:
				    break;
			    case ext::FieldKind::Value:
			    case ext::FieldKind::Const:
				    fields[f] = input();
				    break;
			    case ext::FieldKind::Imm:
				    fields[f] = immediate();
				    break;
			    case ext::FieldKind::List: {
				    const auto& prefix = info->shape.prefix;
				    const auto& group = info->shape.group;
				    std::vector<uint32_t> words {0};
				    while (nextInput < inputs.size() || nextImmediate < immediates.size()) {
					    const size_t at = words.size() - 1;
					    const bool isImmediate =
					        at < prefix.size()
					            ? prefix[at] == ext::WordKind::Imm
					            : !group.empty() && group[(at - prefix.size()) % group.size()] == ext::WordKind::Imm;
					    words.push_back(isImmediate ? immediate() : input());
				    }
				    words[0] = static_cast<uint32_t>(words.size() - 1);
				    fields[f] = trace.module().addExtra(words);
				    break;
			    }
			    }
		    }
		    if (nextInput != inputs.size() || nextImmediate != immediates.size()) {
			    throw RuntimeException(fmt::format("NIR trace: '{}' got more operands than its shape has", info->name));
		    }
		    const auto id =
		        emit(static_cast<NOp>(opcode), static_cast<TypeId>(resultType), flags, fields[0], fields[1], fields[2]);
		    return finish(first, tag, id, valType);
	    });
}

TypedValueRef NirTracer::extensionConstant(uint8_t type, std::span<const std::byte> bytes) {
	if (paused_) {
		return dummyRef_;
	}
	const auto* info = ext::ExtensionRegistry::instance().type(type);
	if (info == nullptr || bytes.size() != info->size) {
		throw RuntimeException(
		    fmt::format("NIR trace: {} bytes are not a constant of the type {}", bytes.size(), type));
	}
	const auto ref = state->trace.module().consts.internBytes(static_cast<TypeId>(type), nir::Provenance::Literal,
	                                                          bytes, std::min<uint32_t>(info->align, 16));
	return {ref, extensionType(type)};
}

std::span<const std::byte> NirTracer::bytesOfConstant(const TypedValueRef& ref) const {
	if (paused_ || !nir::isConstRef(ref.ref)) {
		return {};
	}
	const auto& constants = state->trace.module().consts;
	const auto& constant = constants.at(nir::constIndexOf(ref.ref));
	const auto* info = ext::ExtensionRegistry::instance().type(constant.type);
	return info == nullptr ? std::span<const std::byte> {} : constants.wideBytes(constant, info->size);
}

TypedValueRef& NirTracer::traceData(std::span<const std::byte> bytes, size_t align) {
	return traceOperation([] { return 0u; },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      auto& trace = state->trace;
		                      const auto first = trace.nextId();
		                      const auto index = trace.module().internData(bytes, static_cast<uint32_t>(align));
		                      const auto id = emit(NOp::DataAddr, TypeId::Ptr, 0, index);
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

TypedValueRef& NirTracer::traceBinding(std::string_view name, size_t size, size_t align) {
	return traceOperation([] { return 0u; },
	                      [&](Snapshot& tag) -> TypedValueRef& {
		                      auto& trace = state->trace;
		                      auto& session = *session_->sessionState_;
		                      const auto first = trace.nextId();
		                      auto it = session.bindingIndex.find(std::string(name));
		                      if (it == session.bindingIndex.end()) {
			                      const auto index = trace.module().addBinding(
			                          trace.module().internName(name), TypeId::Void, static_cast<uint32_t>(size),
			                          static_cast<uint32_t>(align));
			                      it = session.bindingIndex.emplace(std::string(name), index).first;
		                      }
		                      const auto id = emit(NOp::BindAddr, TypeId::Ptr, 0, it->second);
		                      return finish(first, tag, id, Type::ptr);
	                      });
}

TypedValueRef& NirTracer::traceRuntimeBinding(const runtime_binding::Entry& entry) {
	// The handle must be the registration of this module's snapshot, not a registry that happens to use the same
	// name, type and address: the check runs even while the trace is paused, so a foreign handle fails on the first
	// pass.
	const auto* bindings = session_->sessionState_->runtimeBindings;
	const runtime_binding::Entry* found = nullptr;
	if (bindings != nullptr) {
		const auto it = bindings->entries().find(entry.identity);
		found = it == bindings->entries().end() ? nullptr : it->second.get();
	}
	if (found != &entry) {
		throw std::invalid_argument("The runtime binding '" + entry.identity +
		                            "' does not belong to the runtime bindings of the module being traced "
		                            "(ModuleOptions::setRuntimeBindings)");
	}
	return traceBinding(entry.identity, entry.size, entry.align);
}

// ---- destructors, static and alive variables --------------------------------------------------------------------

void NirTracer::registerDestructor(const TypedValueRef& address, void* destructor) {
	activeDestructors.push_back(Destructor {address, destructor});
}

void NirTracer::unregisterDestructor(const TypedValueRef& address) {
	auto it = std::find_if(activeDestructors.rbegin(), activeDestructors.rend(),
	                       [&](const Destructor& destructor) { return destructor.address == address; });
	if (it != activeDestructors.rend()) {
		activeDestructors.erase(std::next(it).base());
	}
}

void NirTracer::transferDestructor(const TypedValueRef& from, const TypedValueRef& to) {
	auto it = std::find_if(activeDestructors.rbegin(), activeDestructors.rend(),
	                       [&](const Destructor& destructor) { return destructor.address == from; });
	if (it != activeDestructors.rend()) {
		it->address = to;
	}
}

void NirTracer::allocateValRef(ValueRef ref) {
	if (paused_) {
		return;
	}
	aliveVars.increment(ref);
}

void NirTracer::freeValRef(ValueRef ref) {
	if (paused_) {
		return;
	}
	if (parent_ != nullptr && !aliveVars.isAlive(ref)) {
		// A value created outside this region and released inside it is counted by the scope that allocated it.
		for (auto* scope = parent_; scope != nullptr; scope = scope->parent_) {
			if (scope->aliveVars.isAlive(ref)) {
				scope->aliveVars.decrement(ref);
				return;
			}
		}
	}
	aliveVars.decrement(ref);
}

void NirTracer::pushStaticVal(void* valPtr, size_t size) {
	// the stack is kept in passive mode too: the destructors of static values pushed before it pop after
	staticVars.emplace_back(valPtr, size);
}

void NirTracer::popStaticVal() {
	staticVars.pop_back();
}

// ---- regions -----------------------------------------------------------------------------------------------------

std::string NirTracer::describeCurrentFunction() const {
	const auto& session = *session_->sessionState_;
	if (session.currentFunctionName.empty()) {
		return {};
	}
	std::string description = " in function '" + session.currentFunctionName + "'";
	if (session.currentFunctionLocation.isKnown()) {
		description += " (registered at " + session.currentFunctionLocation.toString() + ")";
	}
	return description;
}

NirTracer::RegionScopeState& NirTracer::regionState() {
	if (!regionState_) {
		regionState_ = std::make_unique<RegionScopeState>();
	}
	return *regionState_;
}

NirTracer& NirTracer::acquireChildScope() {
	auto& region = regionState();
	if (!region.childScope) {
		region.childScope = std::make_unique<NirTracer>();
	}
	return *region.childScope;
}

void NirTracer::initRegionScope(NirTracer& parent, uint32_t entry, uint32_t exit, TagRecorder& recorder,
                                const RegionAttributes& attributes) {
	parent_ = &parent;
	session_ = parent.session_;
	entryBlock_ = entry;
	kind_ = ScopeKind::Region;
	optimistic_ = false;
	lastBranchTag_ = nullptr; // of the scope before, maybe of another compilation, whose tags are gone
	paused_ = false;
	staticVars.clear();
	aliveVars.reset();
	auto& region = regionState();
	region.exitBlock = exit;
	region.attributes = attributes;
	region.exitSnapshot.reset();
	region.explorer.reset(session_->continueAfterMerge_, session_->checkOperands_);
	state.emplace(TraceScope {recorder, parent.state->trace, region.explorer, parent.state->options});
}

void NirTracer::traceScopeExit() {
	if (paused_ || isFollowing()) {
		return;
	}
	if (kind_ == ScopeKind::LoopHeader) {
		return; // the pass ended in the branch on the loop condition
	}
	auto& region = regionState();
	// only an error needs the name: building it costs more than the exit of a small region
	auto whatIsLeft = [&]() -> std::string {
		return kind_ == ScopeKind::Region ? "region() " + region.attributes.toString() : "construct";
	};
	// Nothing created inside a region may outlive it (docs/region.md); the arms and bodies of explicit constructs obey
	// the same rule.
	if (aliveVars.size() > 0) {
		std::string escaped;
		aliveVars.forEachAlive([&escaped](uint32_t ref, uint32_t) {
			escaped += (escaped.empty() ? "" : ", ") + std::string("$") + std::to_string(ref);
		});
		fail(makeDiagnostic("NAUT-T004", "value escapes " + whatIsLeft(),
		                    "a value created inside the body outlives it (" + escaped + ")",
		                    "carry the value out through a val<T> declared outside the body and assigned to inside it",
		                    kind_ == ScopeKind::Region ? &region.attributes.location : nullptr, session_->lastTag_));
	}
	auto& trace = state->trace;
	if (optimistic_) {
		// no snapshot: nothing in this scope can merge with another pass
		jumpTo(region.exitBlock);
		return;
	}
	auto snapshot = recordSnapshot();
	if (!region.exitSnapshot.has_value()) {
		region.exitSnapshot = snapshot;
	} else if (*region.exitSnapshot != snapshot) {
		fail(makeDiagnostic("NAUT-T004", "state differs at the end of " + whatIsLeft(),
		                    "the state alive at the end of the body differs between the paths through it, so what "
		                    "escapes the body would depend on which path was explored last",
		                    "build the escaping value on every path (assigning to a val<T> declared outside the body "
		                    "merges across branches)",
		                    kind_ == ScopeKind::Region ? &region.attributes.location : nullptr, session_->lastTag_));
	}
	if (!trace.checkTag(snapshot)) {
		// this pass's tail was merged with an earlier pass's exit: the pass is over
		pause();
		return;
	}
	trace.addPred(region.exitBlock, trace.currentBlock());
	trace.addJump(region.exitBlock, &snapshot);
}

bool NirTracer::skipRecordedScope() {
	// The region or construct is found by the entry block the recorded path enters here, not by a snapshot of the call
	// site: no frame walk (R2).
	auto& trace = state->trace;
	if (!trace.seekBlock([&](uint32_t block) { return trace.blocks[block].scopeExit != nir::NONE; })) {
		return false;
	}
	trace.setCurrentBlock(trace.blocks[trace.currentBlock()].scopeExit);
	return true;
}

void NirTracer::traceRegion(std::function<void()>& regionFunction, const RegionAttributes& attributes) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	auto& trace = state->trace;

	Snapshot key;
	if (!isFollowing()) {
		// a region is an operation to its enclosing scope and a function to its own body: identified at its call site
		key = recordSnapshot(true);
		// if it exists, the same region call site in the same state: a loop around the region; checkTag has merged
		if (!trace.checkTag(key) && !continueAfterMerge()) {
			return;
		}
	}
	if (isFollowing()) {
		// memoized replay: the body was fully explored when it was first reached, so it is skipped
		if (!skipRecordedScope()) {
			if (state->explorer.mode() == PathExplorer::Mode::Continue) {
				pauseAndUnwind(); // see `follow`
				return;
			}
			throw RuntimeException("Invalid region() " + attributes.toString() + describeCurrentFunction() +
			                       ": replaying a recorded path reached a region() call site that was not recorded "
			                       "there.");
		}
		return;
	}

	auto entry = trace.createBlock();
	auto exit = trace.createBlock();
	trace.addPred(entry, trace.currentBlock());
	trace.addJump(entry, &key);
	trace.setCurrentBlock(entry);

	auto& recorder = session_->regionState().tagRecorders.emplace_back(*session_->arena_);
	auto& child = acquireChildScope();
	child.initRegionScope(*this, entry, exit, recorder, attributes);

	auto regionIndex = trace.addRegion(attributes, entry);
	auto enclosingRegion = trace.setCurrentRegion(regionIndex);
	setActiveTracer(&child);
	child.syncAlive();
	try {
		child.runScope(regionFunction);
	} catch (...) {
		setActiveTracer(this);
		syncAlive();
		trace.setCurrentRegion(enclosingRegion);
		throw;
	}
	setActiveTracer(this);
	syncAlive();
	trace.setCurrentRegion(enclosingRegion);

	// the body may have released or re-keyed destructors this scope registered; take the updated list back
	activeDestructors = std::move(child.activeDestructors);

	if (trace.blocks[exit].preds.empty()) {
		throw RuntimeException("Invalid region() " + attributes.toString() + describeCurrentFunction() +
		                       ": no path through the region body reached its end, so the enclosing function cannot "
		                       "continue after it.");
	}

	child.state.reset();
	trace.setCurrentBlock(exit);
	trace.blocks[entry].scopeExit = exit;
}

// ---- the control flow of the explicit constructs, recorded by the tracer and by `FunctionRecorder` ------------------

void NirTracer::emitBranch(const TypedValueRef& condition, double probability, uint32_t trueBlock, uint32_t falseBlock,
                           const Snapshot* tag) {
	auto& trace = state->trace;
	const auto condIndex = static_cast<uint32_t>(trace.conds.size());
	trace.conds.push_back({probabilityWord(probability), falseBlock});
	const auto first = trace.nextId();
	emit(NOp::CondBr, TypeId::Void, 0, condition.ref, trueBlock, condIndex);
	trace.markOperation(first, tag, TypedValueRef(0, Type::v));
	trace.addPred(trueBlock, trace.currentBlock());
	trace.addPred(falseBlock, trace.currentBlock());
}

void NirTracer::jumpTo(uint32_t target) {
	auto& trace = state->trace;
	trace.addPred(target, trace.currentBlock());
	trace.addJump(target, nullptr);
}

// ---- explicit control flow (01 §5) ---------------------------------------------------------------------------------
//
// An `If` or a loop is memoized like a region: the scope that meets it records its entry block, and a replay that
// enters that block skips to the construct's exit. Its arms, header, body and step are scopes of their own that run
// once per explored path through them; they record optimistically (no snapshots, no tag-map entries) until an implicit
// branch restarts them.

void NirTracer::initConstructScope(NirTracer& parent, uint32_t entry, uint32_t exit, TagRecorder& recorder,
                                   ScopeKind kind) {
	parent_ = &parent;
	session_ = parent.session_;
	entryBlock_ = entry;
	kind_ = kind;
	optimistic_ = true;
	restart_ = false;
	checkpoint_.reset();
	lastBranchTag_ = nullptr; // of the scope before, maybe of another compilation, whose tags are gone
	paused_ = false;
	staticVars.clear();
	aliveVars.reset();
	auto& region = regionState();
	region.exitBlock = exit;
	region.attributes = {};
	region.exitSnapshot.reset();
	region.explorer.reset(session_->continueAfterMerge_, session_->checkOperands_);
	state.emplace(TraceScope {recorder, parent.state->trace, region.explorer, parent.state->options});
}

void NirTracer::runConstructScope(std::function<void()>& scopeBody, uint32_t entry, uint32_t exit, ScopeKind kind) {
	auto& recorder = session_->regionState().tagRecorders.emplace_back(*session_->arena_);
	auto& child = acquireChildScope();
	child.initConstructScope(*this, entry, exit, recorder, kind);
	setActiveTracer(&child);
	child.syncAlive();
	try {
		child.runScope(scopeBody);
	} catch (...) {
		setActiveTracer(this);
		syncAlive();
		throw;
	}
	setActiveTracer(this);
	syncAlive();
	// the scope may have released or re-keyed destructors this scope registered; take the updated list back
	activeDestructors = std::move(child.activeDestructors);
	child.state.reset();
}

void NirTracer::requestRestart() {
	restart_ = true;
	pauseAndUnwind();
}

void NirTracer::restartScope() {
	state->trace.rollback(*checkpoint_);
	checkpoint_.reset();
	optimistic_ = false;
	restart_ = false;
	auto& region = regionState();
	region.exitSnapshot.reset();
	region.explorer.reset(session_->continueAfterMerge_, session_->checkOperands_);
	// the restarting pass is paused, and not an explored path
	--session_->stats_.iterations;
	++session_->stats_.constructRestarts;
}

void NirTracer::traceIf(const TypedValueRef& condition, double probability, std::function<void()>& thenArm,
                        std::function<void()>& elseArm) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	auto& trace = state->trace;
	Snapshot key;
	if (!isFollowing()) {
		// the construct is an operation to its enclosing scope: the one snapshot it takes is the memo key
		key = recordSnapshot(true);
		if (!trace.checkTag(key) && !continueAfterMerge()) {
			return;
		}
	}
	if (isFollowing()) {
		if (!skipRecordedScope()) {
			if (state->explorer.mode() == PathExplorer::Mode::Continue) {
				// every path through the construct left it, so the recording ends in it and the pass does too
				throw finishPass();
			}
			throw RuntimeException("Invalid If()" + describeCurrentFunction() +
			                       ": replaying a recorded path reached an If() that was not recorded there.");
		}
		return;
	}
	++session_->stats_.constructs;
	const auto entry = trace.createBlock();
	const auto exit = trace.createBlock();
	const auto thenBlock = trace.createBlock();
	const auto elseBlock = trace.createBlock();
	trace.addPred(entry, trace.currentBlock());
	trace.addJump(entry, &key);
	trace.setCurrentBlock(entry);
	emitBranch(condition, probability, thenBlock, elseBlock, nullptr);

	runConstructScope(thenArm, thenBlock, exit, ScopeKind::Arm);
	runConstructScope(elseArm, elseBlock, exit, ScopeKind::Arm);

	trace.setCurrentBlock(exit);
	if (trace.blocks[exit].preds.empty()) {
		// every path through the arms left non-locally: the code after the construct is unreachable
		throw finishPass();
	}
	trace.blocks[entry].scopeExit = exit;
}

void NirTracer::traceLoop(std::function<void()>& header, std::function<void()>& body, std::function<void()>* step) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	auto& trace = state->trace;
	Snapshot key;
	if (!isFollowing()) {
		key = recordSnapshot(true);
		if (!trace.checkTag(key) && !continueAfterMerge()) {
			return;
		}
	}
	if (isFollowing()) {
		if (!skipRecordedScope()) {
			if (state->explorer.mode() == PathExplorer::Mode::Continue) {
				// every path through the construct left it, so the recording ends in it and the pass does too
				throw finishPass();
			}
			throw RuntimeException("Invalid loop" + describeCurrentFunction() +
			                       ": replaying a recorded path reached a loop that was not recorded there.");
		}
		return;
	}
	++session_->stats_.constructs;
	const auto headerBlock = trace.createBlock();
	const auto bodyBlock = trace.createBlock();
	const auto exitBlock = trace.createBlock();
	const auto stepBlock = step != nullptr ? trace.createBlock() : headerBlock;
	trace.addPred(headerBlock, trace.currentBlock());
	trace.addJump(headerBlock, &key);

	auto& child = acquireChildScope();
	auto& frames = session_->loops_;
	frames.push_back(LoopFrame {exitBlock, stepBlock, bodyBlock, &child, activeDestructors.size(), true});
	const auto depth = frames.size();
	try {
		runConstructScope(header, headerBlock, nir::NONE, ScopeKind::LoopHeader);
		frames.back().inHeader = false;
		runConstructScope(body, bodyBlock, stepBlock, ScopeKind::LoopBody);
		if (step != nullptr && !trace.blocks[stepBlock].preds.empty()) {
			runConstructScope(*step, stepBlock, headerBlock, ScopeKind::LoopStep);
		}
	} catch (...) {
		frames.erase(frames.begin() + static_cast<std::ptrdiff_t>(depth - 1), frames.end());
		throw;
	}
	frames.pop_back();

	trace.setCurrentBlock(exitBlock);
	if (trace.blocks[exitBlock].preds.empty()) {
		throw finishPass();
	}
	trace.blocks[headerBlock].scopeExit = exitBlock;
}

void NirTracer::traceLoopCondition(const TypedValueRef& condition, double probability) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	auto& frames = session_->loops_;
	if (kind_ != ScopeKind::LoopHeader || frames.empty() || !frames.back().inHeader) {
		throw RuntimeException("The condition of a loop was reported outside the loop's header" +
		                       describeCurrentFunction());
	}
	if (isFollowing()) {
		return; // only a pass that goes on after a merge gets here, and it ends with the header
	}
	const auto frame = frames.back();
	auto& trace = state->trace;
	auto tag = recordSnapshot();
	if (!trace.checkTag(tag)) {
		pauseAndUnwind();
		return;
	}
	emitBranch(condition, probability, frame.bodyBlock, frame.exitBlock, &tag);
}

uint32_t NirTracer::destructorCallee(void* destructor) {
	auto& module = state->trace.module();
	nir::CalleeRecord record {};
	record.kind = static_cast<uint8_t>(nir::CalleeKind::External);
	record.target = pointerEntry(nir::PointerKind::Destructor, destructor, 0);
	nir::TypeWord param[] = {nir::makeTypeWord(TypeId::Ptr)};
	record.signature = module.internSignature(nir::makeTypeWord(TypeId::Void), param);
	record.attrs = nir::AttrNoUnwind;
	return module.internCallee(record);
}

void NirTracer::emitExitDestructors(size_t depth) {
	// the owned values above the target's depth die on the exit path, last registered first, as native control flow
	// destroys them; the list itself is not changed (01 §5.1)
	auto& module = state->trace.module();
	for (size_t i = activeDestructors.size(); i > depth; --i) {
		const auto& d = activeDestructors[i - 1];
		const uint32_t words[] = {1, d.address.ref, nir::NO_UNWIND, nir::NONE};
		emit(NOp::Call, TypeId::Void, 0, destructorCallee(d.ptr), 0, module.addExtra(words));
	}
}

void NirTracer::requireNoRegionBetween(const NirTracer* target, const char* what) const {
	for (const NirTracer* scope = this; scope != target; scope = scope->parent_) {
		if (scope == nullptr) {
			fail(makeDiagnostic("NAUT-T005", "invalid exit", fmt::format("{} is not inside the loop it leaves", what),
			                    "Break and Continue need an enclosing explicit loop"));
		}
		if (scope->kind_ == ScopeKind::Region) {
			fail(makeDiagnostic("NAUT-T005", "invalid exit",
			                    fmt::format("{} would leave a region() body, which keeps its single exit", what),
			                    "do the exit outside the region, or use a val<bool> flag",
			                    &scope->regionState_->attributes.location));
		}
	}
}

void NirTracer::recordLoopExit(bool isBreak) {
	const char* what = isBreak ? "Break()" : "Continue()";
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	auto& frames = session_->loops_;
	if (frames.empty()) {
		fail(makeDiagnostic("NAUT-T005", "invalid exit", fmt::format("{} outside of an explicit loop", what),
		                    "Break and Continue need an enclosing While or For"));
	}
	const auto frame = frames.back();
	if (frame.inHeader) {
		fail(makeDiagnostic("NAUT-T005", "invalid exit", fmt::format("{} in the condition of a loop", what),
		                    "leave the loop from its body"));
	}
	if (isFollowing()) {
		return; // a pass that goes on after a merge: the exit is recorded
	}
	requireNoRegionBetween(frame.bodyScope, what);
	emitExitDestructors(frame.destructorDepth);
	jumpTo(isBreak ? frame.exitBlock : frame.continueBlock);
}

void NirTracer::traceBreak() {
	recordLoopExit(true);
	throw finishPass();
}

void NirTracer::traceContinue() {
	recordLoopExit(false);
	throw finishPass();
}

void NirTracer::recordReturn(Type resultType, const TypedValueRef& ref) {
	if (paused_) {
		++session_->stats_.pausedOperations;
		return;
	}
	for (const NirTracer* scope = this; scope != nullptr; scope = scope->parent_) {
		if (scope->kind_ == ScopeKind::Region) {
			fail(makeDiagnostic("NAUT-T005", "invalid exit",
			                    "Return() would leave a region() body, which keeps its single exit",
			                    "return after the region, or use a val<bool> flag"));
		}
	}
	if (isFollowing()) {
		return;
	}
	auto& trace = state->trace;
	emitExitDestructors(0);
	const auto first = trace.nextId();
	emit(NOp::Ret, TypeId::Void, 0, ref.type == Type::v ? nir::NONE : ref.ref);
	trace.markOperation(first, nullptr, TypedValueRef(0, ref.type == Type::v ? resultType : ref.type));
	if (ref.type == Type::v) {
		trace.meta[first].type = Type::v;
	}
	trace.returns.push_back(first);
}

void NirTracer::traceExplicitReturn(Type resultType, const TypedValueRef& ref) {
	recordReturn(resultType, ref);
	throw finishPass();
}

void NirTracer::invalidExit(const std::string& message, const std::string& hint, const SourceLocation& at) {
	fail(makeDiagnostic("NAUT-T005", "invalid exit", message, hint, &at));
}

} // namespace nautilus::tracing::nirtrace

namespace nautilus::tracing::nirtrace {

TracingDiagnostic NirTracer::makeDiagnostic(const char* code, std::string title, std::string message, std::string hint,
                                            const SourceLocation* at, const Tag* tag) const {
	TracingDiagnostic diagnostic {code, title, std::move(message), std::move(hint), {}, 0, {}};
	const auto& session = *session_->sessionState_;
	diagnostic.function = session.currentFunctionName;
	bool located = false;
	if (at != nullptr && at->isKnown()) {
		diagnostic.file = at->file;
		diagnostic.line = at->line;
		located = true;
	}
	if (!located && tag != nullptr) {
		SourceLocationResolver resolver;
		if (const auto* frame = findUserFrame(addressesOf(tag), resolver)) {
			diagnostic.file = frame->file;
			diagnostic.line = frame->line;
			located = true;
		}
	}
	if (!located && session.currentFunctionLocation.isKnown()) {
		diagnostic.file = session.currentFunctionLocation.file;
		diagnostic.line = session.currentFunctionLocation.line;
	}
	return diagnostic;
}

void NirTracer::locateHot(TracingDiagnostic& diagnostic) const {
	if (!hotFile_.empty()) {
		diagnostic.file = hotFile_;
		diagnostic.line = hotLine_;
	}
}

void NirTracer::fail(const TracingDiagnostic& diagnostic) const {
	reportDiagnostic(diagnostic, session_->diagnosticsMode_);
	// The exception unwinds the traced function and runs the destructors of its `val` objects, which trace. On a path
	// that has left the recording one of them fails again (NAUT-T006), and an exception out of a destructor ends the
	// process. The scopes are paused instead: nothing that runs until the compilation has failed is recorded.
	for (auto* scope = const_cast<NirTracer*>(this); scope != nullptr; scope = scope->parent_) {
		scope->paused_ = true;
	}
	const_cast<NirTracer*>(this)->syncAlive();
	throw RuntimeException(diagnostic.toText());
}

} // namespace nautilus::tracing::nirtrace
