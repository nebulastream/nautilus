#include "vector/VectorsInMemory.hpp"
#include "nautilus/passes/Cfg.hpp"
#include "vector/InstEmitter.hpp"
#include "vector/VectorFunctions.hpp"
#include <algorithm>
#include <map>
#include <optional>
#include <stdexcept>
#include <unordered_map>
#include <utility>

// One call for 16 lanes costs an interpreter as much as two or three of its instructions, so what counts here is the
// number of calls. Three things make them fewer:
// - An operand that comes from a load is read where it is, if nothing writes to memory in between.
// - A result that is only stored is written to where it goes. The operation moves down to the store for it.
// - A value that a branch passes to a block argument is computed in the slot of the argument.
// The functions read all operands before they write, so a result may share the slot of an operand.

namespace nautilus::simd {

using namespace nautilus::passes;

using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;

namespace {

class VectorsInMemory {
public:
	VectorsInMemory(MutableFunction& fn, nir::Module& out) : fn_(fn), e_(out, fn) {
	}

	uint64_t run() {
		index_ = fn_.blockIndex();
		for (const auto& block : fn_.blocks) {
			auto& arguments = arguments_.emplace_back();
			for (uint32_t i = 0, count = block.argCount(); i < count; ++i) {
				arguments.push_back(block.insts[i].uid);
			}
		}
		sinkIntoStores();
		findUses();
		findSharedSlots();
		std::vector<MBlock> blocks;
		blocks.reserve(fn_.blocks.size());
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			MBlock block;
			block.uid = fn_.blocks[b].uid;
			block.flags = fn_.blocks[b].flags;
			block.loop = fn_.blocks[b].loop;
			e_.at = &block.insts;
			block_ = b;
			packed_.clear();
			auto& insts = fn_.blocks[b].insts;
			for (at_ = 0; at_ < insts.size(); ++at_) {
				visit(insts[at_], block);
			}
			blocks.push_back(std::move(block));
			for (auto& copies : edges_) {
				blocks.push_back(std::move(copies));
			}
			edges_.clear();
		}
		const bool hasNewBlocks = blocks.size() != fn_.blocks.size();
		fn_.blocks = std::move(blocks);
		if (hasNewBlocks) {
			layoutBlocks(fn_); // the block for an edge that leaves a loop is behind the loop
		}
		placeSlots();
		return expanded_;
	}

private:
	/// Where a vector is used. Positions are those after `sinkIntoStores`.
	struct Uses {
		uint32_t count = 0;
		uint32_t home = NONE;     ///< the block of the definition
		uint32_t defined = 0;     ///< its position
		uint32_t last = 0;        ///< the position of the last use
		bool elsewhere = false;   ///< whether another block uses it
		uint32_t writesAhead = 0; ///< the writes in the block before the definition
		uint32_t writesUntil = 0; ///< and before the last use
	};
	struct Slot {
		uint32_t bytes;
		Ref address;
	};
	/// A copy at the end of a block for an argument of the next one.
	struct Copy {
		Ref to, from;
		Shape shape;
	};

	MutableFunction& fn_;
	InstEmitter e_;
	std::vector<uint32_t> index_;             ///< the position of a block by its uid
	std::vector<std::vector<Ref>> arguments_; ///< of each block, by position
	std::unordered_map<Ref, Uses> uses_;
	std::unordered_map<Ref, Ref> sharing_; ///< a vector and the block argument whose slot it is computed in
	std::unordered_map<Ref, Ref> place_;   ///< the address of a vector
	std::unordered_map<Ref, Ref> values_;  ///< the bits of a mask, and what stands for a scalar result
	std::vector<Slot> slots_;
	std::map<uint32_t, std::vector<Ref>> free_; ///< the slots that no value is in, by size
	std::unordered_map<Ref, Ref> packed_;       ///< a mask and the number of lanes a packed store found in it
	std::vector<MBlock> edges_;                 ///< blocks with the copies for one edge of the current block
	Ref scratch_ = NONE;
	uint32_t block_ = 0, at_ = 0;
	uint64_t expanded_ = 0;

	// ---- before the expansion -----------------------------------------------------------------------------------

	static bool writes(const nir::Inst& inst) {
		if (isVectorOp(inst.op)) {
			const auto effects = ext::ExtensionRegistry::instance().op(inst.op)->effects;
			return effects == ext::EffectClass::Write || effects == ext::EffectClass::ReadWrite;
		}
		const auto* info = nir::coreOpInfo(inst.op); // (none for the operation of another plugin)
		return static_cast<Op>(inst.op) != Op::Load && (info == nullptr || (info->flags & nir::OpPure) == 0);
	}
	[[nodiscard]] std::optional<Shape> vectorOf(Ref r) const {
		const auto shape = shapeOf(e_.typeOf(r));
		return shape && !shape->isMask() ? shape : std::nullopt;
	}

	/// Moves an operation whose result is only stored down to the store, unless something writes to memory in between.
	void sinkIntoStores() {
		std::vector<uint32_t> count(fn_.nextUid, 0);
		for (const auto& block : fn_.blocks) {
			for (const auto& mi : block.insts) {
				forEachValue(mi, [&](const Ref& r) {
					if (nir::isValueRef(r)) {
						++count[r];
					}
				});
			}
		}
		struct Definition {
			uint32_t at, writesAhead;
		};
		std::unordered_map<Ref, Definition> results; // of the block, that one instruction uses
		for (auto& block : fn_.blocks) {
			results.clear();
			std::map<uint32_t, uint32_t> moves; // from a store to the operation
			uint32_t writesAhead = 0;
			for (uint32_t i = 0; i < block.insts.size(); ++i) {
				const auto& mi = block.insts[i];
				if (mi.inst.op == opcodeOf(VOp::Store)) {
					const auto it = results.find(mi.inst.b);
					if (it != results.end() && it->second.writesAhead == writesAhead && it->second.at + 1 != i) {
						moves.emplace(i, it->second.at);
					}
				} else if (isVectorOp(mi.inst.op) && vopOf(mi.inst.op) != VOp::Load && count[mi.uid] == 1 &&
				           vectorOf(mi.uid)) {
					results.emplace(mi.uid, Definition {i, writesAhead});
				}
				writesAhead += writes(mi.inst) ? 1 : 0;
			}
			if (moves.empty()) {
				continue;
			}
			std::vector<char> moved(block.insts.size(), 0);
			for (const auto& [store, operation] : moves) {
				moved[operation] = 1;
			}
			std::vector<MInst> insts;
			insts.reserve(block.insts.size());
			for (uint32_t i = 0; i < block.insts.size(); ++i) {
				if (const auto it = moves.find(i); it != moves.end()) {
					insts.push_back(std::move(block.insts[it->second]));
				}
				if (!moved[i]) {
					insts.push_back(std::move(block.insts[i]));
				}
			}
			block.insts = std::move(insts);
		}
	}

	void findUses() {
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			uint32_t writesAhead = 0;
			const auto& insts = fn_.blocks[b].insts;
			for (uint32_t i = 0; i < insts.size(); ++i) {
				if (vectorOf(insts[i].uid)) {
					auto& uses = uses_[insts[i].uid];
					uses.home = b;
					uses.defined = i;
					uses.writesAhead = writesAhead;
				}
				writesAhead += writes(insts[i].inst) ? 1 : 0;
			}
		}
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			uint32_t writesAhead = 0;
			const auto& insts = fn_.blocks[b].insts;
			for (uint32_t i = 0; i < insts.size(); ++i) {
				forEachValue(insts[i], [&](const Ref& r) {
					const auto it = nir::isValueRef(r) ? uses_.find(r) : uses_.end();
					if (it == uses_.end()) {
						return;
					}
					auto& uses = it->second;
					++uses.count;
					if (uses.home != b) {
						uses.elsewhere = true;
					} else {
						uses.last = i;
						uses.writesUntil = writesAhead;
					}
				});
				writesAhead += writes(insts[i].inst) ? 1 : 0;
			}
		}
	}

	/// A vector that ends its block as the argument of the next one is computed in the slot of that argument, if nobody
	/// reads the old value there afterwards. (All paths from here go through the next block, which gives the argument
	/// its new value.)
	void findSharedSlots() {
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			const auto& branch = fn_.blocks[b].terminator();
			if (static_cast<Op>(branch.inst.op) != Op::Br) {
				continue;
			}
			const auto& arguments = arguments_[index_[branch.inst.a]];
			for (uint32_t i = 0; i < branch.list[0]; ++i) {
				const Ref value = branch.list[1 + i], argument = arguments[i];
				if (!nir::isValueRef(value) || !vectorOf(value)) {
					continue;
				}
				const auto& uses = uses_.at(value);
				const auto& definition = fn_.blocks[uses.home].insts[uses.defined].inst;
				if (uses.home != b || uses.elsewhere || !isVectorOp(definition.op) ||
				    vopOf(definition.op) == VOp::Load || sharing_.count(value) != 0) {
					continue;
				}
				const auto& insts = fn_.blocks[b].insts;
				const bool readLater = std::any_of(insts.begin() + uses.defined + 1, insts.end(), [&](const MInst& mi) {
					bool found = false;
					forEachValue(mi, [&](const Ref& r) { found |= r == argument; });
					return found;
				});
				if (!readLater) {
					sharing_.emplace(value, argument);
				}
			}
		}
	}

	// ---- slots --------------------------------------------------------------------------------------------------

	Ref newSlot(uint32_t bytes) {
		slots_.push_back({bytes, e_.reserve(TypeId::Ptr)});
		return slots_.back().address;
	}
	Ref scratch() {
		if (scratch_ == NONE) {
			scratch_ = newSlot(MAX_BYTES);
		}
		return scratch_;
	}
	/// The slot of a block argument.
	Ref slotOfArgument(Ref argument) {
		auto [it, isNew] = place_.emplace(argument, NONE);
		if (isNew) {
			it->second = newSlot(vectorOf(argument)->bytes());
		}
		return it->second;
	}
	void placeSlots() {
		std::vector<MInst> defs;
		for (const auto& slot : slots_) {
			fn_.allocas.push_back({slot.bytes, slot.bytes});
			MInst mi;
			mi.uid = slot.address;
			mi.inst = nir::Inst {static_cast<uint16_t>(Op::Alloca),
			                     static_cast<uint8_t>(TypeId::Ptr),
			                     0,
			                     static_cast<uint32_t>(fn_.allocas.size() - 1),
			                     0,
			                     0};
			defs.push_back(std::move(mi));
		}
		auto& insts = fn_.blocks[0].insts;
		insts.insert(insts.begin() + fn_.blocks[0].argCount(), std::make_move_iterator(defs.begin()),
		             std::make_move_iterator(defs.end()));
	}
	/// Gives back the slots of the operands that have their last use here.
	void release(const MInst& mi) {
		forEachValue(mi, [&](const Ref& r) {
			const auto it = nir::isValueRef(r) ? uses_.find(r) : uses_.end();
			if (it != uses_.end() && it->second.last == at_) {
				release(r, it->second);
			}
		});
	}
	void release(Ref r, Uses& uses) {
		if (uses.home != block_ || uses.elsewhere || sharing_.count(r) != 0) {
			return;
		}
		const auto& definition = fn_.blocks[uses.home].insts[uses.defined].inst;
		if (static_cast<Op>(definition.op) == Op::BlockArg || isReadInPlace(definition, uses)) {
			return;
		}
		uses.elsewhere = true; // (an instruction with the operand twice gives it back once)
		free_[vectorOf(r)->bytes()].push_back(place_.at(r));
	}

	/// Whether the uses of a load can read the memory it reads.
	static bool isReadInPlace(const nir::Inst& definition, const Uses& uses) {
		return definition.op == opcodeOf(VOp::Load) && !uses.elsewhere &&
		       (uses.count == 0 || uses.writesAhead == uses.writesUntil);
	}

	/// Where the result of the current instruction goes. Follows `release`.
	Ref destination(Ref result) {
		auto& insts = fn_.blocks[block_].insts;
		auto& uses = uses_.at(result);
		if (uses.count == 1 && at_ + 1 < insts.size() && insts[at_ + 1].inst.op == opcodeOf(VOp::Store) &&
		    insts[at_ + 1].inst.b == result) {
			++at_;
			++expanded_;
			return value(insts[at_].inst.a);
		}
		Ref slot = NONE;
		const auto bytes = vectorOf(result)->bytes();
		if (const auto it = sharing_.find(result); it != sharing_.end()) {
			slot = slotOfArgument(it->second);
		} else if (auto& unused = free_[bytes]; !uses.elsewhere && !unused.empty()) {
			slot = unused.back();
			unused.pop_back();
		} else {
			slot = newSlot(bytes);
		}
		if (uses.count == 0) {
			free_[bytes].push_back(slot);
		}
		place_.emplace(result, slot);
		return slot;
	}

	// ---- the expansion ------------------------------------------------------------------------------------------

	/// A scalar or the bits of a mask.
	Ref value(Ref r) const {
		const auto it = nir::isValueRef(r) ? values_.find(r) : values_.end();
		return it == values_.end() ? r : it->second;
	}
	Ref laneAddress(Ref base, uint32_t lane, TypeId elem) {
		return e_.add(base, e_.i64(static_cast<int64_t>(lane) * nir::sizeOf(elem)));
	}

	/// Calls `function` with integers and pointers.
	Ref call(void* function, const std::vector<Ref>& args, TypeId result = TypeId::Void) {
		if (function == nullptr) {
			throw std::logic_error("a vector operation has no native function");
		}
		auto& out = e_.module();
		std::vector<nir::TypeWord> params;
		std::vector<uint32_t> list {static_cast<uint32_t>(args.size())};
		for (const Ref arg : args) {
			params.push_back(nir::makeTypeWord(e_.typeOf(arg)));
			list.push_back(arg);
		}
		list.push_back(nir::NO_UNWIND);
		list.push_back(NONE);
		nir::PointerRecord pointer {};
		pointer.kind = static_cast<uint8_t>(nir::PointerKind::Callee);
		pointer.provenance = static_cast<uint8_t>(nir::Provenance::Literal);
		pointer.address = reinterpret_cast<uint64_t>(function);
		nir::CalleeRecord record {};
		record.kind = static_cast<uint8_t>(nir::CalleeKind::External);
		out.module.processToken = nir::currentProcessToken();
		record.target = out.internPointer(pointer);
		record.signature = out.internSignature(nir::makeTypeWord(result), params);
		record.attrs = nir::AttrNoUnwind | nir::AttrWillReturn;
		return e_.raw(static_cast<uint16_t>(Op::Call), result, 0, out.internCallee(record), 0, 0, std::move(list));
	}
	void copy(Ref to, Ref from, Shape shape) {
		if (to != from) {
			call(functionOf(VOp::Load, shape.elem, shape.lanes, 0), {to, from});
		}
	}

	void visit(MInst& mi, MBlock& block) {
		e_.location = mi.location;
		e_.region = mi.region;
		const auto op = static_cast<Op>(mi.inst.op);
		if (isVectorOp(mi.inst.op)) {
			++expanded_;
			expand(mi);
			return;
		}
		if (op == Op::BlockArg) {
			const auto type = static_cast<TypeId>(mi.inst.type);
			if (vectorOf(mi.uid)) {
				slotOfArgument(mi.uid);
				++expanded_;
			} else if (shapeOf(type)) {
				values_.emplace(mi.uid, e_.blockArg(TypeId::I64));
				++expanded_;
			} else {
				mi.inst.a = static_cast<uint32_t>(block.insts.size());
				block.insts.push_back(std::move(mi));
			}
			return;
		}
		if (op == Op::Br || op == Op::CondBr) {
			release(mi);
		}
		if (op == Op::Br) {
			std::vector<Copy> copies;
			std::vector<Ref> args = argumentsFor(mi.inst.a, mi.list.data() + 1, mi.list[0], copies);
			emit(std::move(copies));
			e_.br(mi.inst.a, args);
			return;
		}
		forEachValue(mi, [&](Ref& r) { r = value(r); });
		if (op == Op::CondBr) {
			const uint32_t yes = mi.list[1], no = nir::condBrList(mi.list).falseArgc();
			std::vector<uint32_t> list {mi.list[0]};
			mi.inst.b = edge(mi.inst.b, mi.list.data() + 2, yes, list);
			const size_t at = list.size();
			list.push_back(0);
			const uint32_t target = edge(nir::condBrList(mi.list).falseBlock(), mi.list.data() + 4 + yes, no, list);
			list[at] = target;
			mi.list = std::move(list);
		}
		block.insts.push_back(std::move(mi));
	}

	/// The arguments that stay values. `copies` gets those for the vectors.
	std::vector<Ref> argumentsFor(uint32_t target, const uint32_t* args, uint32_t count, std::vector<Copy>& copies) {
		std::vector<Ref> kept;
		for (uint32_t i = 0; i < count; ++i) {
			const auto shape = shapeOf(e_.typeOf(args[i]));
			if (!shape || shape->isMask()) {
				kept.push_back(value(args[i]));
				continue;
			}
			copies.push_back({slotOfArgument(arguments_[index_[target]][i]), place_.at(args[i]), *shape});
		}
		return kept;
	}
	/// Appends the arguments of an edge of a `condbr`, their number first, and returns where the edge goes: to a block
	/// of its own if there are vectors to copy.
	uint32_t edge(uint32_t target, const uint32_t* args, uint32_t count, std::vector<uint32_t>& list) {
		std::vector<Copy> copies;
		const auto kept = argumentsFor(target, args, count, copies);
		std::erase_if(copies, [](const Copy& c) { return c.to == c.from; });
		if (copies.empty()) {
			list.push_back(static_cast<uint32_t>(kept.size()));
			list.insert(list.end(), kept.begin(), kept.end());
			return target;
		}
		list.push_back(0);
		MBlock block;
		block.uid = fn_.freshBlockUid();
		auto* const before = std::exchange(e_.at, &block.insts);
		emit(std::move(copies));
		e_.br(target, kept);
		e_.at = before;
		edges_.push_back(std::move(block));
		return edges_.back().uid;
	}

	/// Copies that all read before one of them writes.
	void emit(std::vector<Copy> copies) {
		std::erase_if(copies, [](const Copy& c) { return c.to == c.from; });
		while (!copies.empty()) {
			const auto ready = std::find_if(copies.begin(), copies.end(), [&](const Copy& c) {
				return std::none_of(copies.begin(), copies.end(),
				                    [&](const Copy& other) { return other.from == c.to; });
			});
			if (ready != copies.end()) {
				copy(ready->to, ready->from, ready->shape);
				copies.erase(ready);
				continue;
			}
			// only cycles are left: one value waits aside
			const Ref aside = copies.front().to;
			copy(scratch(), aside, copies.front().shape);
			for (auto& c : copies) {
				c.from = c.from == aside ? scratch_ : c.from;
			}
		}
	}

	void expand(const MInst& mi) {
		const auto inst = mi.inst;
		const auto op = vopOf(inst.op);
		const auto type = static_cast<TypeId>(inst.type);
		const auto shape = shapeOf(type).value_or(Shape {});
		const auto all = [&](uint32_t lanes) {
			return e_.i64((int64_t {1} << lanes) - 1);
		};
		const auto mask = [&](Ref bits) {
			values_.emplace(mi.uid, bits);
		};
		const auto core = [&](Op which, Ref a, Ref b) {
			return e_.op(which, TypeId::I64, a, b);
		};
		/// A function with the result and vectors as its arguments.
		const auto onVectors = [&](std::initializer_list<Ref> operands, TypeId from = TypeId::Void) {
			std::vector<Ref> args {NONE};
			for (const Ref operand : operands) {
				args.push_back(place_.at(operand));
			}
			release(mi);
			args[0] = destination(mi.uid);
			call(functionOf(op, shape.elem, shape.lanes, inst.flags, from), args);
		};
		if (shape.isMask() && op != VOp::Cmp) {
			switch (op) {
			case VOp::Splat:
				return mask(e_.select(value(inst.a), all(shape.lanes), e_.i64(0)));
			case VOp::BAnd:
				return mask(core(Op::BAnd, value(inst.a), value(inst.b)));
			case VOp::BOr:
				return mask(core(Op::BOr, value(inst.a), value(inst.b)));
			case VOp::BXor:
				return mask(core(Op::BXor, value(inst.a), value(inst.b)));
			case VOp::BNot:
				return mask(core(Op::BXor, value(inst.a), all(shape.lanes)));
			default:
				throw std::logic_error("a mask from an operation that has none");
			}
		}
		switch (op) {
		case VOp::Splat:
		case VOp::Step: {
			const Ref scalar = value(inst.a), to = destination(mi.uid);
			e_.store(to, scalar);
			std::vector<Ref> args {to, to};
			if (op == VOp::Step) {
				args.push_back(e_.i64(static_cast<int32_t>(inst.b)));
			}
			call(functionOf(op, shape.elem, shape.lanes, 0), args);
			break;
		}
		case VOp::Add:
		case VOp::Sub:
		case VOp::Mul:
		case VOp::Div:
		case VOp::Min:
		case VOp::Max:
		case VOp::BAnd:
		case VOp::BOr:
		case VOp::BXor:
		case VOp::Shl:
		case VOp::Shr:
			onVectors({inst.a, inst.b});
			break;
		case VOp::Fma:
			onVectors({inst.a, inst.b, inst.c});
			break;
		case VOp::FNeg:
		case VOp::BNot:
			onVectors({inst.a});
			break;
		case VOp::Cmp: {
			const auto of = *shapeOf(e_.typeOf(inst.a));
			const auto predicate = static_cast<uint8_t>(nir::cmpPredicate(inst.flags)),
			           sign = static_cast<uint8_t>(inst.flags & nir::CMP_UNSIGNED);
			const bool swapped = predicate >= nir::CMP_GT; // gt and ge
			const auto direct = static_cast<uint8_t>(predicate == nir::CMP_NE ? 0
			                                         : swapped                ? predicate - 2
			                                                                  : predicate);
			const Ref a = place_.at(swapped ? inst.b : inst.a), b = place_.at(swapped ? inst.a : inst.b);
			release(mi);
			const Ref bits =
			    call(functionOf(op, of.elem, of.lanes, static_cast<uint8_t>(direct | sign)), {a, b}, TypeId::I64);
			mask(predicate == nir::CMP_NE ? core(Op::BXor, bits, all(of.lanes)) : bits);
			break;
		}
		case VOp::Select: {
			const Ref a = place_.at(inst.b), b = place_.at(inst.c);
			release(mi);
			const Ref to = destination(mi.uid);
			call(functionOf(op, shape.elem, shape.lanes, 0), {to, value(inst.a), a, b});
			break;
		}
		case VOp::Shuffle: {
			const Ref a = place_.at(inst.a), b = place_.at(inst.b);
			release(mi);
			const Ref to = destination(mi.uid);
			const auto lanes = std::as_bytes(std::span(mi.list.data() + 1, shape.lanes));
			const Ref which = e_.op(Op::DataAddr, TypeId::Ptr, e_.module().internData(lanes, alignof(uint32_t)));
			call(functionOf(op, shape.elem, shape.lanes, 0), {to, a, b, which});
			break;
		}
		case VOp::Cast: {
			const auto from = *shapeOf(e_.typeOf(inst.a));
			if (from.isMask()) {
				const Ref to = destination(mi.uid);
				call(maskToVectorFunction(shape.elem, shape.lanes), {to, value(inst.a)});
			} else {
				onVectors({inst.a}, from.elem);
			}
			break;
		}
		case VOp::Load:
			if (isReadInPlace(inst, uses_.at(mi.uid))) {
				place_.emplace(mi.uid, value(inst.a));
			} else {
				copy(destination(mi.uid), value(inst.a), shape);
			}
			break;
		case VOp::Store: {
			const Ref from = place_.at(inst.b);
			release(mi);
			copy(value(inst.a), from, *shapeOf(e_.typeOf(inst.b)));
			break;
		}
		case VOp::LoadMasked:
			call(functionOf(op, shape.elem, shape.lanes, 0), {destination(mi.uid), value(inst.a), value(inst.b)});
			break;
		case VOp::StoreMasked:
		case VOp::StorePacked: {
			const auto of = *shapeOf(e_.typeOf(inst.b));
			const Ref from = place_.at(inst.b), bits = value(inst.c);
			release(mi);
			const bool counts = op == VOp::StorePacked;
			const Ref count = call(functionOf(op, of.elem, of.lanes, 0), {value(inst.a), from, bits},
			                       counts ? TypeId::I64 : TypeId::Void);
			if (counts) {
				packed_[bits] = count;
			}
			break;
		}
		case VOp::Gather: {
			const auto positions = *shapeOf(e_.typeOf(inst.b));
			const Ref from = place_.at(inst.b);
			release(mi);
			const Ref to = destination(mi.uid);
			call(functionOf(op, shape.elem, shape.lanes, 0, positions.elem), {to, value(inst.a), from, value(inst.c)});
			break;
		}
		case VOp::Scatter: {
			const auto positions = *shapeOf(e_.typeOf(mi.list[2])), of = *shapeOf(e_.typeOf(mi.list[3]));
			const Ref where = place_.at(mi.list[2]), from = place_.at(mi.list[3]);
			release(mi);
			call(functionOf(op, of.elem, of.lanes, inst.flags, positions.elem),
			     {value(mi.list[1]), where, from, value(mi.list[4])});
			break;
		}
		case VOp::Count: {
			const Ref bits = value(inst.a);
			const auto it = packed_.find(bits);
			values_.emplace(mi.uid, it != packed_.end() ? it->second
			                                            : call(functionOf(op, TypeId::I64, 2, 0), {bits}, TypeId::I64));
			break;
		}
		case VOp::Any:
			values_.emplace(mi.uid, e_.cmp(1, value(inst.a), e_.i64(0)));
			break;
		case VOp::Reduce: {
			const auto of = *shapeOf(e_.typeOf(inst.a));
			call(functionOf(op, of.elem, of.lanes, inst.flags), {scratch(), place_.at(inst.a)});
			release(mi);
			values_.emplace(mi.uid, e_.load(type, scratch_));
			break;
		}
		case VOp::Extract: {
			const auto of = *shapeOf(e_.typeOf(inst.a));
			if (of.isMask()) {
				const Ref bit = core(Op::BAnd, value(inst.a), e_.i64(int64_t {1} << inst.b));
				values_.emplace(mi.uid, e_.cmp(1, bit, e_.i64(0)));
				break;
			}
			const Ref from = place_.at(inst.a);
			release(mi);
			values_.emplace(mi.uid, e_.load(type, laneAddress(from, inst.b, type)));
			break;
		}
		case VOp::Insert: {
			const Ref from = place_.at(inst.a);
			release(mi);
			const Ref to = destination(mi.uid);
			copy(to, from, shape);
			e_.store(laneAddress(to, inst.c, shape.elem), value(inst.b));
			break;
		}
		default: // End
			break;
		}
	}
};

} // namespace

uint64_t moveVectorsToMemory(MutableFunction& fn, nir::Module& out) {
	return VectorsInMemory(fn, out).run();
}

} // namespace nautilus::simd
