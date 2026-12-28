#include "nautilus/tracing/nir/NirTracerParts.hpp"

// The tracer: a finished trace becomes a function of the module (layout of the blocks, records to instructions,
// debug data).

namespace nautilus::tracing::nirtrace {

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
		out.endBlock(trace.blocks[block].loop);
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
		b.appendPreSSABlock(blockInsts, trace.blocks[order[i]].loop);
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

} // namespace nautilus::tracing::nirtrace
