#include "LoopFunctions.hpp"
#include "VectorWriter.hpp"
#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <algorithm>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace nautilus::wasm::detail {
namespace {

using nir::CastKind;
using nir::NONE;
using nir::Ref;
using nir::TypeId;
using N = nir::Op;
using passes::MBlock;
using passes::MInst;
using passes::MutableFunction;
using passes::WordList;

/// Where a list of values is in the memory that the loop and its caller share.
class Slots {
public:
	template <class Values>
	explicit Slots(const Values& values) {
		for (const auto& value : values) {
			offsets_.push_back(size_);
			size_ += std::max(8u, VectorWriter::memoryBytes(value.type));
		}
	}
	uint32_t operator[](size_t i) const {
		return offsets_[i];
	}
	uint32_t size() const {
		return size_;
	}

private:
	std::vector<uint32_t> offsets_;
	uint32_t size_ = 0;
};

/// The locations and names of an instruction that is made for another one.
struct Origin {
	uint32_t location = NONE;
	uint32_t region = NONE;
};

/// The type of a parameter: narrow integers have zeros above them, as everywhere in the lowering.
nir::TypeWord typeWord(TypeId type) {
	const bool narrow = type == TypeId::Bool || type == TypeId::I8 || type == TypeId::I16;
	return nir::makeTypeWord(type, narrow ? nir::ExtKind::Zext : nir::ExtKind::None);
}

/// Writes a new block of `fn`.
class BlockWriter {
public:
	BlockWriter(MutableFunction& fn, nir::Module& out, Origin origin, uint32_t uid)
	    : fn_(fn), out_(out), origin_(origin) {
		block_.uid = uid;
	}
	BlockWriter(MutableFunction& fn, nir::Module& out, Origin origin)
	    : BlockWriter(fn, out, origin, fn.freshBlockUid()) {
	}

	uint32_t uid() const {
		return block_.uid;
	}
	Ref parameter(TypeId type, uint32_t uid) {
		return add(N::BlockArg, type, block_.argCount(), 0, 0, 0, {}, uid);
	}
	Ref parameter(TypeId type) {
		return parameter(type, fn_.freshUid());
	}
	Ref add(N op, TypeId type, uint32_t a, uint32_t b = 0, uint32_t c = 0, uint8_t flags = 0, WordList list = {}) {
		return add(op, type, a, b, c, flags, std::move(list), fn_.freshUid());
	}
	Ref add(N op, TypeId type, uint32_t a, uint32_t b, uint32_t c, uint8_t flags, WordList list, uint32_t uid) {
		return add(static_cast<uint16_t>(op), type, a, b, c, flags, std::move(list), uid);
	}
	Ref add(uint16_t op, TypeId type, uint32_t a, uint32_t b, uint32_t c, uint8_t flags, WordList list, uint32_t uid) {
		MInst mi;
		mi.inst.op = op;
		mi.inst.type = static_cast<uint8_t>(type);
		mi.inst.flags = flags;
		mi.inst.a = a;
		mi.inst.b = b;
		mi.inst.c = c;
		mi.list = std::move(list);
		mi.uid = uid;
		mi.location = origin_.location;
		mi.region = origin_.region;
		block_.insts.push_back(std::move(mi));
		return uid;
	}
	Ref constant(TypeId type, uint64_t bits) {
		return out_.consts.intern(type, nir::Provenance::AuditedInvariant, bits);
	}
	Ref address(Ref slots, uint32_t offset) {
		return offset == 0 ? slots : add(N::Add, TypeId::Ptr, slots, constant(TypeId::I64, offset));
	}
	void store(Ref slots, uint32_t offset, TypeId type, Ref value) {
		const Ref to = address(slots, offset);
		const bool vector = VectorWriter::isVector(type);
		add(vector ? VectorWriter::storeOperation() : static_cast<uint16_t>(N::Store), TypeId::Void, to, value, 0, 0,
		    {}, fn_.freshUid());
	}
	Ref load(TypeId type, Ref slots, uint32_t offset, uint32_t uid) {
		const Ref from = address(slots, offset);
		const bool vector = VectorWriter::isVector(type);
		return add(vector ? VectorWriter::loadOperation() : static_cast<uint16_t>(N::Load), type, from, 0, 0, 0, {},
		           uid);
	}
	void ret(Ref value) {
		add(N::Ret, TypeId::Void, value);
	}
	void br(uint32_t target, const std::vector<Ref>& args = {}) {
		WordList list {static_cast<uint32_t>(args.size())};
		list.insert(list.end(), args.begin(), args.end());
		add(N::Br, TypeId::Void, target, 0, 0, 0, std::move(list));
	}
	void condBr(Ref condition, uint32_t whenTrue, const std::vector<Ref>& trueArgs, uint32_t whenFalse,
	            const std::vector<Ref>& falseArgs = {}) {
		WordList list {NONE, static_cast<uint32_t>(trueArgs.size())};
		list.insert(list.end(), trueArgs.begin(), trueArgs.end());
		list.push_back(whenFalse);
		list.push_back(static_cast<uint32_t>(falseArgs.size()));
		list.insert(list.end(), falseArgs.begin(), falseArgs.end());
		add(N::CondBr, TypeId::Void, condition, whenTrue, 0, 0, std::move(list));
	}
	/// Goes on with an empty block, after `take`.
	void begin(uint32_t uid) {
		block_ = {};
		block_.uid = uid;
	}
	MBlock take() {
		return std::move(block_);
	}
	MBlock& block() {
		return block_;
	}

private:
	MutableFunction& fn_;
	nir::Module& out_;
	Origin origin_;
	MBlock block_;
};

/// Whether an instruction in front of the condition of a loop may be done once more with the same values.
bool repeatable(const MInst& mi) {
	switch (static_cast<N>(mi.inst.op)) {
	case N::Store:
	case N::Call:
	case N::CallIndirect:
	case N::Div:
	case N::Rem:
		return false;
	default:
		return nir::isCoreOp(mi.inst.op) ||
		       (VectorWriter::writes(mi.inst.op) && !VectorWriter::writesMemory(mi.inst.op));
	}
}

class LoopOutliner {
public:
	LoopOutliner(MutableFunction& fn, nir::Module& out, std::vector<MutableFunction>& added, uint32_t nextFunction,
	             std::set<std::string>& names, uint64_t firstIterations)
	    : fn_(fn), out_(out), added_(added), nextFunction_(nextFunction), names_(names),
	      firstIterations_(firstIterations) {
	}

	bool run() {
		const passes::Cfg cfg(fn_);
		const passes::LoopNest nest(cfg);
		const auto index = fn_.blockIndex();
		std::vector<TypeId> types(fn_.nextUid, TypeId::Void);
		std::vector<uint32_t> blockOf(fn_.nextUid, NONE);
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			for (const auto& mi : fn_.blocks[b].insts) {
				types[mi.uid] = static_cast<TypeId>(mi.inst.type);
				blockOf[mi.uid] = b;
			}
		}
		std::vector<Task> tasks;
		for (uint32_t l = 0; l < nest.loops.size(); ++l) {
			if (nest.loops[l].parent == NONE) {
				if (auto task = analyze(l, cfg, nest, index, types, blockOf)) {
					tasks.push_back(std::move(*task));
				}
			}
		}
		if (tasks.empty()) {
			return false;
		}
		std::vector<std::vector<MBlock>> drivers;
		std::vector<uint32_t> taskAt(fn_.blocks.size(), NONE);
		std::vector<uint8_t> moved(fn_.blocks.size(), 0);
		for (uint32_t t = 0; t < tasks.size(); ++t) {
			taskAt[tasks[t].header] = t;
			for (const uint32_t b : tasks[t].body) {
				moved[b] = 1;
			}
			drivers.push_back(outline(tasks[t]));
		}
		std::vector<MBlock> blocks;
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			if (taskAt[b] != NONE) {
				auto& driver = drivers[taskAt[b]];
				blocks.insert(blocks.end(), std::make_move_iterator(driver.begin()),
				              std::make_move_iterator(driver.end()));
			} else if (!moved[b]) {
				blocks.push_back(std::move(fn_.blocks[b]));
			}
		}
		fn_.blocks = std::move(blocks);
		passes::layoutBlocks(fn_);
		return true;
	}

private:
	struct Value {
		uint32_t uid;
		TypeId type;
	};
	/// An edge that leaves the loop.
	struct Exit {
		uint32_t source;          ///< the index of its block
		bool onTrue;              ///< whether it is the true edge of the `condbr`
		std::vector<uint8_t> has; ///< of `Task::outputs`: whether the value exists at the edge
	};
	struct Task {
		uint32_t header = 0, headerUid = 0;
		std::vector<uint32_t> body;                         ///< block indices in layout order
		std::vector<Value> parameters;                      ///< of the header
		std::vector<Value> inputs;                          ///< values from ahead of the loop
		std::vector<MInst> constants;                       ///< vectors of constants from there, made again
		std::vector<std::pair<uint32_t, uint32_t>> allocas; ///< the `alloca`s in the loop: the uid and the slot
		std::vector<Value> outputs;                         ///< values of the loop that are used behind it
		std::vector<Exit> exits;
		bool nested = false;  ///< there are loops in it
		bool counted = false; ///< the header ends in `condbr (i < end), <the loop>, <behind it>`
		uint64_t step = 0;    ///< the condition is `i != end`, and i grows by this much each time
		bool throws = false;  ///< something in the loop may
	};

	MutableFunction& fn_;
	nir::Module& out_;
	std::vector<MutableFunction>& added_;
	uint32_t nextFunction_;
	std::set<std::string>& names_;
	uint64_t firstIterations_;

	TypeId typeOf(Ref ref, const std::vector<TypeId>& types) const {
		return nir::isConstRef(ref) ? static_cast<TypeId>(out_.consts.record(ref).type) : types[ref];
	}

	std::optional<Task> analyze(uint32_t l, const passes::Cfg& cfg, const passes::LoopNest& nest,
	                            const std::vector<uint32_t>& index, const std::vector<TypeId>& types,
	                            const std::vector<uint32_t>& blockOf) const {
		const auto& loop = nest.loops[l];
		Task task;
		task.header = loop.header;
		task.headerUid = fn_.blocks[loop.header].uid;
		task.nested = std::any_of(loop.body.begin(), loop.body.end(), [&](uint32_t b) { return nest.loopOf[b] != l; });
		if (loop.header == 0 || loop.outsidePreds.empty()) {
			return std::nullopt;
		}
		task.body.assign(loop.body.begin(), loop.body.end());
		std::sort(task.body.begin(), task.body.end());
		const auto inside = [&](uint32_t b) {
			return cfg.reachable(b) && nest.contains(l, b);
		};

		std::vector<uint8_t> seen(types.size(), 0);
		for (const uint32_t b : task.body) {
			const auto& block = fn_.blocks[b];
			for (const auto& mi : block.insts) {
				bool allowed = true;
				if (&mi != &block.terminator()) { // the landing pads of its calls belong to the function
					passes::forEachBlock(mi, [&](const uint32_t&) { allowed = false; });
				}
				const auto op = static_cast<N>(mi.inst.op);
				const auto type = static_cast<TypeId>(mi.inst.type);
				if (!allowed || op == N::Ret || (nir::isExtension(type) && !VectorWriter::isVector(type))) {
					return std::nullopt;
				}
				task.throws |= mayThrow(mi);
				if (op == N::Alloca) { // a slot of the function: its address is made ahead of the loop
					seen[mi.uid] = 1;
					task.inputs.push_back({mi.uid, TypeId::Ptr});
					task.allocas.emplace_back(mi.uid, mi.inst.a);
				}
				passes::forEachValue(mi, [&](const Ref& ref) {
					if (nir::isValueRef(ref) && !inside(blockOf[ref]) && !seen[ref]) {
						seen[ref] = 1;
						const auto* made = definitionIn(fn_.blocks[blockOf[ref]], ref);
						if (made != nullptr && VectorWriter::isVector(types[ref]) && nir::isConstRef(made->inst.a) &&
						    made->inst.op == VectorWriter::splatOperation()) {
							task.constants.push_back(*made); // code is shorter, and faster, with a known operand
						} else {
							task.inputs.push_back({ref, types[ref]});
						}
					}
				});
			}
		}
		for (const auto& mi : fn_.blocks[loop.header].insts) {
			if (static_cast<N>(mi.inst.op) == N::BlockArg) {
				task.parameters.push_back({mi.uid, static_cast<TypeId>(mi.inst.type)});
			}
		}
		// the values of the loop that something behind it uses, also as an argument of the edge that leaves
		const auto output = [&](const Ref& ref) {
			if (nir::isValueRef(ref) && inside(blockOf[ref]) && !seen[ref]) {
				seen[ref] = 1;
				task.outputs.push_back({ref, types[ref]});
			}
		};
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			if (inside(b)) {
				const auto& last = fn_.blocks[b].terminator();
				if (static_cast<N>(last.inst.op) != N::CondBr) {
					continue; // (a `br` out of the loop would be the end of a block that is not in it)
				}
				const auto list = nir::condBrList(last.list);
				for (const bool onTrue : {true, false}) {
					if (!inside(index[onTrue ? last.inst.b : list.falseBlock()])) {
						task.exits.push_back({b, onTrue, {}});
						const auto args = onTrue ? list.trueArgs() : list.falseArgs();
						std::for_each(args.begin(), args.end(), output);
					}
				}
			} else {
				for (const auto& mi : fn_.blocks[b].insts) {
					passes::forEachValue(mi, output);
				}
			}
		}
		if (task.exits.empty()) {
			return std::nullopt; // an endless loop
		}
		for (auto& exit : task.exits) {
			for (const auto& value : task.outputs) {
				exit.has.push_back(cfg.dominates(blockOf[value.uid], exit.source));
			}
		}
		// a mask has no form in memory
		const auto fits = [](const Value& value) {
			return !nir::isExtension(value.type) || VectorWriter::memoryBytes(value.type) != 0;
		};
		if (!std::all_of(task.parameters.begin(), task.parameters.end(), fits) ||
		    !std::all_of(task.outputs.begin(), task.outputs.end(), fits)) {
			return std::nullopt;
		}
		task.step = stepOf(task, loop, index);
		task.counted = isCounted(task, index, types, blockOf, inside);
		if (task.counted && hasFewIterations(task, loop, index)) {
			return std::nullopt;
		}
		return task;
	}

	static bool mayThrow(const MInst& mi) {
		switch (static_cast<N>(mi.inst.op)) {
		case N::Call:
		case N::CallIndirect:
			return nir::callList(mi.list.data()).unwind() != nir::NO_UNWIND;
		case N::Div:
		case N::Rem:
			return nir::isInteger(static_cast<TypeId>(mi.inst.type)) && nir::isChecked(mi.inst.flags);
		default:
			return false;
		}
	}

	/// The constant that every way back to the header adds to the value that its condition compares, 0 if there is
	/// none.
	uint64_t stepOf(const Task& task, const passes::Loop& loop, const std::vector<uint32_t>& index) const {
		const auto& header = fn_.blocks[task.header];
		const auto& last = header.terminator();
		const auto* compare = static_cast<N>(last.inst.op) == N::CondBr ? definitionIn(header, last.inst.a) : nullptr;
		if (compare == nullptr) {
			return 0;
		}
		const auto position = std::find_if(task.parameters.begin(), task.parameters.end(),
		                                   [&](const Value& p) { return p.uid == compare->inst.a; }) -
		                      task.parameters.begin();
		if (static_cast<size_t>(position) == task.parameters.size()) {
			return 0;
		}
		uint64_t step = 0;
		for (const uint32_t b : loop.body) {
			const auto& branch = fn_.blocks[b].terminator();
			std::vector<Ref> next;
			if (static_cast<N>(branch.inst.op) == N::Br && index[branch.inst.a] == task.header) {
				next.push_back(branch.list[1 + position]);
			} else if (static_cast<N>(branch.inst.op) == N::CondBr) {
				const auto list = nir::condBrList(branch.list);
				if (index[branch.inst.b] == task.header) {
					next.push_back(list.trueArgs()[position]);
				}
				if (index[list.falseBlock()] == task.header) {
					next.push_back(list.falseArgs()[position]);
				}
			}
			for (const Ref ref : next) {
				const MInst* add = nullptr;
				for (const uint32_t in : loop.body) {
					add = add != nullptr ? add : definitionIn(fn_.blocks[in], ref);
				}
				if (add == nullptr || static_cast<N>(add->inst.op) != N::Add || add->inst.a != compare->inst.a ||
				    !nir::isConstRef(add->inst.b)) {
					return 0;
				}
				const uint64_t by = out_.consts.record(add->inst.b).bits;
				if (by == 0 || by > 1024 || (step != 0 && step != by)) {
					return 0;
				}
				step = by;
			}
		}
		return step;
	}

	/// Whether the condition of the loop is `i < end` or `i <= end`, or `i != end` with a known step, with a parameter
	/// i of the header and an end that does not change, and nothing ahead of it in the header may not be done twice.
	template <class Inside>
	bool isCounted(const Task& task, const std::vector<uint32_t>& index, const std::vector<TypeId>& types,
	               const std::vector<uint32_t>& blockOf, const Inside& inside) const {
		const auto& header = fn_.blocks[task.header];
		const auto& last = header.terminator();
		if (static_cast<N>(last.inst.op) != N::CondBr || !inside(index[last.inst.b]) ||
		    inside(index[nir::condBrList(last.list).falseBlock()]) || last.inst.b == header.uid ||
		    !std::all_of(header.insts.begin(), header.insts.end(), repeatable)) {
			return false;
		}
		const auto* compare = definitionIn(header, last.inst.a);
		if (compare == nullptr || static_cast<N>(compare->inst.op) != N::Cmp) {
			return false;
		}
		const auto predicate = nir::cmpPredicate(compare->inst.flags);
		const Ref i = compare->inst.a, end = compare->inst.b;
		if ((predicate != nir::CMP_LT && predicate != nir::CMP_LE && !(predicate == nir::CMP_NE && task.step != 0)) ||
		    !nir::isValueRef(i)) {
			return false;
		}
		const TypeId type = types[i];
		return (type == TypeId::I32 || type == TypeId::I64) &&
		       std::any_of(task.parameters.begin(), task.parameters.end(),
		                   [&](const Value& p) { return p.uid == i; }) &&
		       (nir::isConstRef(end) || !inside(blockOf[end]));
	}

	/// From one constant to another one, and with no loop in it: over before the engine has better code.
	bool hasFewIterations(const Task& task, const passes::Loop& loop, const std::vector<uint32_t>& index) const {
		const auto& header = fn_.blocks[task.header];
		const auto* compare = definitionIn(header, header.terminator().inst.a);
		if (task.nested || !nir::isConstRef(compare->inst.b) || loop.outsidePreds.size() != 1) {
			return false;
		}
		const auto position = std::find_if(task.parameters.begin(), task.parameters.end(),
		                                   [&](const Value& p) { return p.uid == compare->inst.a; }) -
		                      task.parameters.begin();
		const auto& entering = fn_.blocks[loop.outsidePreds[0]].terminator();
		if (static_cast<N>(entering.inst.op) != N::Br || index[entering.inst.a] != task.header) {
			return false;
		}
		const Ref start = entering.list[1 + position];
		if (!nir::isConstRef(start)) {
			return false;
		}
		const uint64_t distance = out_.consts.record(compare->inst.b).bits - out_.consts.record(start).bits;
		return distance <= firstIterations_ / 16;
	}

	static const MInst* definitionIn(const MBlock& block, Ref ref) {
		const auto found =
		    std::find_if(block.insts.begin(), block.insts.end(), [&](const MInst& mi) { return mi.uid == ref; });
		return nir::isValueRef(ref) && found != block.insts.end() ? &*found : nullptr;
	}

	/// Lets one edge of a `condbr` go to the block `to`, without arguments. Returns where it went, and with what.
	static std::pair<uint32_t, std::vector<Ref>> redirect(MInst& branch, bool onTrue, uint32_t to) {
		const auto list = nir::condBrList(std::as_const(branch.list));
		const std::vector<Ref> yes(list.trueArgs().begin(), list.trueArgs().end());
		const std::vector<Ref> no(list.falseArgs().begin(), list.falseArgs().end());
		std::pair<uint32_t, std::vector<Ref>> old {onTrue ? branch.inst.b : list.falseBlock(), onTrue ? yes : no};
		const uint32_t falseBlock = onTrue ? list.falseBlock() : to;
		if (onTrue) {
			branch.inst.b = to;
		}
		setCondBr(branch, onTrue ? std::vector<Ref> {} : yes, falseBlock, onTrue ? no : std::vector<Ref> {});
		return old;
	}
	static void setCondBr(MInst& branch, const std::vector<Ref>& yes, uint32_t falseBlock, const std::vector<Ref>& no) {
		WordList list {branch.list[0], static_cast<uint32_t>(yes.size())};
		list.insert(list.end(), yes.begin(), yes.end());
		list.push_back(falseBlock);
		list.push_back(static_cast<uint32_t>(no.size()));
		list.insert(list.end(), no.begin(), no.end());
		branch.list = std::move(list);
	}
	/// Lets the edges to `header` go to `counter`, with one more argument.
	static void countEdges(MInst& last, uint32_t header, uint32_t counter, Ref next) {
		if (static_cast<N>(last.inst.op) == N::Br) {
			if (last.inst.a == header) {
				last.inst.a = counter;
				last.list.push_back(next);
				++last.list[0];
			}
			return;
		}
		if (static_cast<N>(last.inst.op) != N::CondBr) {
			return;
		}
		const auto list = nir::condBrList(std::as_const(last.list));
		std::vector<Ref> yes(list.trueArgs().begin(), list.trueArgs().end());
		std::vector<Ref> no(list.falseArgs().begin(), list.falseArgs().end());
		uint32_t falseBlock = list.falseBlock();
		if (last.inst.b == header) {
			last.inst.b = counter;
			yes.push_back(next);
		}
		if (falseBlock == header) {
			falseBlock = counter;
			no.push_back(next);
		}
		setCondBr(last, yes, falseBlock, no);
	}

	std::string freeName() {
		const std::string base = std::string(out_.name(fn_.record.nameId)) + ".loop";
		for (uint32_t i = 0;; ++i) {
			if (std::string name = base + std::to_string(i); names_.insert(name).second) {
				return name;
			}
		}
	}

	/// Moves the loop into a function and returns the blocks that call it, the first of which has the uid of the
	/// header.
	std::vector<MBlock> outline(const Task& task) {
		const auto& headerInst = fn_.blocks[task.header].insts.front();
		const Origin origin {headerInst.location, headerInst.region};

		MutableFunction loop;
		loop.nextUid = fn_.nextUid;
		loop.nextBlockUid = fn_.nextBlockUid;
		loop.hasLocations = fn_.hasLocations;
		loop.hasRegions = fn_.hasRegions;
		std::vector<nir::TypeWord> signature {nir::makeTypeWord(TypeId::I64), nir::makeTypeWord(TypeId::Ptr)};

		// the values that come from ahead of the loop keep their names in the function
		BlockWriter entry(loop, out_, origin);
		const Ref budget = entry.parameter(TypeId::I64);
		const Ref slots = entry.parameter(TypeId::Ptr);
		for (const auto& input : task.inputs) {
			entry.parameter(input.type, input.uid);
			signature.push_back(typeWord(input.type));
		}
		std::vector<Ref> state;
		for (const auto& parameter : task.parameters) {
			state.push_back(entry.parameter(parameter.type));
			signature.push_back(typeWord(parameter.type));
		}

		for (const auto& mi : task.constants) {
			entry.add(mi.inst.op, static_cast<TypeId>(mi.inst.type), mi.inst.a, 0, 0, 0, {}, mi.uid);
		}

		const Slots parameterSlots(task.parameters), outputSlots(task.outputs);
		std::vector<MBlock> behind; // the blocks that write the results
		const auto returnAgain = [&](const std::vector<Ref>& values) {
			BlockWriter block(loop, out_, origin);
			for (uint32_t i = 0; i < values.size(); ++i) {
				block.store(slots, parameterSlots[i], task.parameters[i].type, values[i]);
			}
			block.ret(block.constant(TypeId::I32, 0));
			behind.push_back(block.take());
			return behind.back().uid;
		};

		std::vector<MBlock> body;
		std::vector<uint32_t> bodyIndex(fn_.blocks.size(), NONE);
		for (const uint32_t b : task.body) {
			bodyIndex[b] = static_cast<uint32_t>(body.size());
			body.push_back(std::move(fn_.blocks[b]));
			std::erase_if(body.back().insts, [](const MInst& mi) { return static_cast<N>(mi.inst.op) == N::Alloca; });
		}
		// where the edges go that leave the loop, before anything else changes the terminators
		std::vector<std::pair<uint32_t, std::vector<Ref>>> targets;
		for (uint32_t e = 0; e < task.exits.size(); ++e) {
			const auto& exit = task.exits[e];
			auto& last = body[bodyIndex[exit.source]].terminator();
			BlockWriter block(loop, out_, origin);
			for (uint32_t i = 0; i < task.outputs.size(); ++i) {
				if (exit.has[i] != 0) {
					block.store(slots, outputSlots[i], task.outputs[i].type, task.outputs[i].uid);
				}
			}
			block.ret(block.constant(TypeId::I32, e + 1));
			targets.push_back(redirect(last, exit.onTrue, block.uid()));
			behind.push_back(block.take());
		}

		auto& header = body[bodyIndex[task.header]];
		if (task.counted) {
			nearerEnd(entry, header, task, budget, state, loop, origin, behind, returnAgain);
			entry.br(header.uid, state);
		} else {
			// a block ahead of the header that counts
			BlockWriter counter(loop, out_, origin);
			std::vector<Ref> values;
			values.reserve(task.parameters.size());
			for (const auto& parameter : task.parameters) {
				values.push_back(counter.parameter(parameter.type));
			}
			const Ref left = counter.parameter(TypeId::I64);
			const Ref next = counter.add(N::Sub, TypeId::I64, left, counter.constant(TypeId::I64, 1));
			const Ref over = counter.add(N::Cmp, TypeId::Bool, left, counter.constant(TypeId::I64, 0), 0, nir::CMP_EQ);
			for (auto& block : body) {
				countEdges(block.terminator(), header.uid, counter.uid(), next);
			}
			counter.condBr(over, returnAgain(values), {}, header.uid, values);
			counter.block().loop = std::exchange(header.loop, 0);
			state.push_back(budget);
			entry.br(counter.uid(), state);
			body.insert(body.begin(), counter.take());
		}
		loop.blocks.push_back(entry.take());
		loop.blocks.insert(loop.blocks.end(), std::make_move_iterator(body.begin()),
		                   std::make_move_iterator(body.end()));
		loop.blocks.insert(loop.blocks.end(), std::make_move_iterator(behind.begin()),
		                   std::make_move_iterator(behind.end()));
		passes::layoutBlocks(loop);

		const uint32_t type = out_.internSignature(nir::makeTypeWord(TypeId::I32), signature);
		loop.record.nameId = out_.internName(freeName());
		loop.record.signature = type;
		loop.record.level = static_cast<uint8_t>(nir::Level::SSA);
		loop.record.visibility = static_cast<uint8_t>(nir::Visibility::Internal);
		nir::CalleeRecord callee {};
		callee.kind = static_cast<uint8_t>(nir::CalleeKind::Internal);
		callee.target = nextFunction_++;
		callee.signature = type;
		added_.push_back(std::move(loop));
		return driver(task, origin, out_.internCallee(callee), targets);
	}

	/// `limit = i < end ? i + min(end - i, budget) : end` for the header, with `budget` steps, and behind it the
	/// question whether the end was that one.
	template <class ReturnAgain>
	void nearerEnd(BlockWriter& entry, MBlock& header, const Task& task, Ref budget, const std::vector<Ref>& state,
	               MutableFunction& loop, Origin origin, std::vector<MBlock>& behind, const ReturnAgain& returnAgain) {
		auto& last = header.terminator();
		const MInst compare = *definitionIn(header, last.inst.a);
		const auto position = std::find_if(task.parameters.begin(), task.parameters.end(),
		                                   [&](const Value& p) { return p.uid == compare.inst.a; }) -
		                      task.parameters.begin();
		const Ref i = state[position], end = compare.inst.b;
		const TypeId type = task.parameters[position].type;
		Ref distance = entry.add(N::Sub, type, end, i);
		if (type != TypeId::I64) {
			distance = entry.add(N::Cast, TypeId::I64, distance, 0, 0, static_cast<uint8_t>(CastKind::Zext));
		}
		// a loop until `i == end` has to meet the nearer end, too
		const bool untilEqual = nir::cmpPredicate(compare.inst.flags) == nir::CMP_NE;
		if (untilEqual && task.step != 1) {
			budget = entry.add(N::Mul, TypeId::I64, budget, entry.constant(TypeId::I64, task.step));
		}
		const Ref near = entry.add(N::Cmp, TypeId::Bool, distance, budget, 0, nir::CMP_LT | nir::CMP_UNSIGNED);
		Ref step = entry.add(N::Select, TypeId::I64, near, distance, budget);
		if (type != TypeId::I64) {
			step = entry.add(N::Cast, type, step, 0, 0, static_cast<uint8_t>(CastKind::Trunc));
		}
		const Ref limit = entry.add(N::Add, type, i, step);
		const Ref runs = entry.add(N::Cmp, TypeId::Bool, i, end, 0, compare.inst.flags);
		const Ref nearer = entry.add(N::Select, type, runs, limit, end);

		// the loop goes on if the old condition holds
		const uint32_t exit = nir::condBrList(last.list).falseBlock();
		BlockWriter question(loop, out_, origin);
		std::vector<Ref> values;
		values.reserve(task.parameters.size());
		for (const auto& parameter : task.parameters) {
			values.push_back(parameter.uid);
		}
		const Ref goesOn = question.add(N::Cmp, TypeId::Bool, compare.inst.a, end, 0, compare.inst.flags);
		question.condBr(goesOn, returnAgain(values), {}, exit);
		nir::condBrList(last.list).falseBlock() = question.uid();
		behind.push_back(question.take());

		MInst condition = compare;
		condition.uid = loop.freshUid();
		condition.inst.b = nearer;
		last.inst.a = condition.uid;
		header.insts.insert(header.insts.end() - 1, std::move(condition));
	}

	/// The blocks of the function that call the loop until it is over.
	std::vector<MBlock> driver(const Task& task, Origin origin, uint32_t callee,
	                           const std::vector<std::pair<uint32_t, std::vector<Ref>>>& targets) {
		const Slots parameterSlots(task.parameters), outputSlots(task.outputs);
		const uint32_t slotBytes = std::max({parameterSlots.size(), outputSlots.size(), 8u});
		const auto slotsIndex = static_cast<uint32_t>(fn_.allocas.size());
		fn_.allocas.push_back({slotBytes, 8});

		std::vector<MBlock> blocks;
		BlockWriter start(fn_, out_, origin, task.headerUid);
		std::vector<Ref> state;
		state.reserve(task.parameters.size());
		for (const auto& parameter : task.parameters) {
			state.push_back(start.parameter(parameter.type));
		}
		for (const auto& [uid, slot] : task.allocas) {
			start.add(N::Alloca, TypeId::Ptr, slot, 0, 0, 0, {}, uid);
		}
		const Ref slots = start.add(N::Alloca, TypeId::Ptr, slotsIndex);
		BlockWriter call(fn_, out_, origin);
		state.push_back(
		    start.constant(TypeId::I64, task.nested ? std::min<uint64_t>(firstIterations_, 8) : firstIterations_));
		start.br(call.uid(), state);
		blocks.push_back(start.take());

		std::vector<Ref> arguments;
		arguments.reserve(task.parameters.size());
		for (const auto& parameter : task.parameters) {
			arguments.push_back(call.parameter(parameter.type));
		}
		const Ref budget = call.parameter(TypeId::I64);
		WordList list {static_cast<uint32_t>(2 + task.inputs.size() + arguments.size()), budget, slots};
		for (const auto& input : task.inputs) {
			list.push_back(input.uid);
		}
		list.insert(list.end(), arguments.begin(), arguments.end());
		list.push_back(task.throws ? nir::NO_CLEANUP : nir::NO_UNWIND);
		list.push_back(NONE);
		const Ref result = call.add(N::Call, TypeId::I32, callee, 0, 0, 0, std::move(list));
		const Ref goesOn = call.add(N::Cmp, TypeId::Bool, result, call.constant(TypeId::I32, 0), 0, nir::CMP_EQ);
		BlockWriter again(fn_, out_, origin), over(fn_, out_, origin);
		call.condBr(goesOn, again.uid(), {}, over.uid());
		blocks.push_back(call.take());

		state.clear();
		for (uint32_t i = 0; i < task.parameters.size(); ++i) {
			state.push_back(again.load(task.parameters[i].type, slots, parameterSlots[i], fn_.freshUid()));
		}
		state.push_back(again.add(N::Shl, TypeId::I64, budget, again.constant(TypeId::I64, 1)));
		again.br(call.uid(), state);
		blocks.push_back(again.take());

		// where the loop went: the first block reads its results, for all of them
		for (uint32_t i = 0; i < task.outputs.size(); ++i) {
			over.load(task.outputs[i].type, slots, outputSlots[i], task.outputs[i].uid);
		}
		for (uint32_t e = 0; e + 1 < targets.size(); ++e) {
			const Ref code = over.constant(TypeId::I32, e + 1);
			const Ref here = over.add(N::Cmp, TypeId::Bool, result, code, 0, nir::CMP_EQ);
			const uint32_t next = fn_.freshBlockUid();
			over.condBr(here, targets[e].first, targets[e].second, next);
			blocks.push_back(over.take());
			over.begin(next);
		}
		over.br(targets.back().first, targets.back().second);
		blocks.push_back(over.take());
		return blocks;
	}
};

/// The functions that a loop of the module calls: they are entered again and again anyway, and one more call each time
/// would cost something.
std::vector<uint8_t> calledInLoops(const nir::Module& module) {
	std::vector<uint8_t> result(module.functions.size(), 0);
	for (uint32_t f = 0; f < module.functions.size(); ++f) {
		if (!passes::hasBackEdge(module, f)) {
			continue;
		}
		const auto fn = passes::decode(module, f);
		const passes::Cfg cfg(fn);
		const passes::LoopNest nest(cfg);
		for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
			if (nest.loopOf[b] == NONE) {
				continue;
			}
			for (const auto& mi : fn.blocks[b].insts) {
				if (static_cast<N>(mi.inst.op) == N::Call) {
					const auto& callee = module.callees[mi.inst.a];
					if (callee.kind == static_cast<uint8_t>(nir::CalleeKind::Internal)) {
						result[callee.target] = 1;
					}
				}
			}
		}
	}
	return result;
}

} // namespace

std::optional<nir::Module> outlineLoops(const nir::Module& module, uint64_t firstIterations) {
	const auto count = static_cast<uint32_t>(module.functions.size());
	std::vector<uint8_t> candidates(count, 0);
	for (uint32_t f = 0; f < count; ++f) {
		candidates[f] =
		    module.functions[f].level == static_cast<uint8_t>(nir::Level::SSA) && passes::hasBackEdge(module, f);
	}
	if (std::find(candidates.begin(), candidates.end(), 1) == candidates.end()) {
		return std::nullopt;
	}
	const auto called = calledInLoops(module);
	std::set<std::string> names;
	for (const auto& function : module.functions) {
		names.emplace(module.name(function.nameId));
	}
	auto out = passes::copyForRewrite(module);
	std::vector<MutableFunction> added;
	for (uint32_t f = 0; f < count; ++f) {
		if (candidates[f] && !called[f]) {
			auto fn = passes::decode(module, f);
			if (LoopOutliner(fn, out, added, count + static_cast<uint32_t>(added.size()), names, firstIterations)
			        .run()) {
				passes::encode(fn, out);
				continue;
			}
		}
		passes::copyFunction(module, f, out);
	}
	if (added.empty()) {
		return std::nullopt;
	}
	for (const auto& function : added) {
		passes::encode(function, out);
	}
	return out;
}

} // namespace nautilus::wasm::detail
