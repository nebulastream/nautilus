#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/conversion/AttributeInference.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Builder.hpp"
#include "nautilus/nir/ControlFlow.hpp"
#include "nautilus/nir/Operands.hpp"
#include "nautilus/nir/Semantics.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cassert>
#include <cstring>
#include <map>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace nautilus::conversion {

using namespace nautilus::nir;

namespace {

[[noreturn]] void fail(uint32_t function, const std::string& message) {
	throw std::runtime_error("conversion of function #" + std::to_string(function) + ": " + message);
}

/// An open-addressing hash table from a 64-bit key to a 32-bit value, without deletion. `reset` keeps the memory of
/// the biggest table it has had, so that the next function of a thread starts without allocating.
class FlatMap {
public:
	/// Empties the table and makes room for about `expected` entries.
	void reset(size_t expected) {
		slots_.assign(std::max(MinSlots, std::bit_ceil(expected)), Slot {EMPTY, 0});
		count_ = 0;
	}
	/// The value of `key`, or nullptr.
	const uint32_t* find(uint64_t key) const {
		const size_t mask = slots_.size() - 1;
		for (size_t i = indexOf(key) & mask;; i = (i + 1) & mask) {
			if (slots_[i].key == key) {
				return &slots_[i].value;
			}
			if (slots_[i].key == EMPTY) {
				return nullptr;
			}
		}
	}
	void set(uint64_t key, uint32_t value) {
		if ((count_ + 1) * 2 > slots_.size()) {
			grow();
		}
		insert(key, value);
	}
	size_t capacityBytes() const {
		return (slots_.capacity() + old_.capacity()) * sizeof(Slot);
	}

private:
	struct Slot {
		uint64_t key;
		uint32_t value;
	};
	static constexpr uint64_t EMPTY = ~0ull;
	static constexpr size_t MinSlots = 32;
	static size_t indexOf(uint64_t key) {
		return static_cast<size_t>((key * 0x9E3779B97F4A7C15ull) >> 32);
	}
	void insert(uint64_t key, uint32_t value) {
		const size_t mask = slots_.size() - 1;
		size_t i = indexOf(key) & mask;
		while (slots_[i].key != EMPTY && slots_[i].key != key) {
			i = (i + 1) & mask;
		}
		count_ += slots_[i].key == EMPTY;
		slots_[i] = Slot {key, value};
	}
	[[gnu::noinline]] void grow() {
		// the two arrays take turns, so that both keep their memory
		old_.swap(slots_);
		slots_.assign(old_.size() * 2, Slot {EMPTY, 0});
		count_ = 0;
		for (const auto& s : old_) {
			if (s.key != EMPTY) {
				insert(s.key, s.value);
			}
		}
	}
	std::vector<Slot> slots_ = std::vector<Slot>(MinSlots, Slot {EMPTY, 0});
	std::vector<Slot> old_; // the table before the last growth
	size_t count_ = 0;
};

/// Appends `count` words; for the short lists of calls and branches this is cheaper than vector::insert.
inline void appendWords(std::vector<uint32_t>& to, const uint32_t* words, size_t count) {
	const auto at = to.size();
	to.resize(at + count);
	for (size_t i = 0; i < count; ++i) {
		to[at + i] = words[i];
	}
}

struct Edge {
	uint32_t from, to;
};

/// The layout of a control-flow graph: reverse postorder, with every natural loop placed contiguously where its header
/// is, and the loops it found. Irreducible regions (a retreating edge whose target does not dominate its source) keep
/// the plain reverse postorder. The object keeps its arrays between computations.
struct Layout {
	ReversePostorder rpo;
	std::vector<uint32_t> layout;
	std::vector<uint32_t> headers; // the loop headers, by block id
	/// Of a loop header: the other blocks of its loop in reverse postorder, as the slice [bodyBegin, bodyEnd) of
	/// `body`.
	std::vector<uint32_t> body, bodyBegin, bodyEnd;
	uint32_t irreducible = 0;
	DominatorTree dominators;
	/// `mark[b] == stamp` marks a member of the loop under examination; a new stamp empties the set.
	std::vector<uint32_t> mark;
	uint32_t stamp = 0;

	bool isHeader(uint32_t b) const {
		return bodyEnd[b] != NONE;
	}
	/// The number of blocks of the loop that `header` heads, which follow each other in `layout` from the header on.
	uint32_t loopSize(uint32_t header) const {
		return bodyEnd[header] - bodyBegin[header] + 1;
	}
	void compute(uint32_t n, const BlockLists& succ, const BlockLists& pred);
	size_t capacityBytes() const {
		return (layout.capacity() + headers.capacity() + body.capacity() + bodyBegin.capacity() + bodyEnd.capacity() +
		        mark.capacity() + latchHead_.capacity() + latchNext_.capacity() + latchSource_.capacity() +
		        work_.capacity() + members_.capacity() + placed_.capacity()) *
		           sizeof(uint32_t) +
		       rpo.capacityBytes() + dominators.capacityBytes();
	}

private:
	std::vector<uint8_t> placed_;
	std::vector<uint32_t> latchHead_, latchNext_, latchSource_, work_, members_;
	std::vector<std::pair<const uint32_t*, const uint32_t*>> placeStack_;
};

void Layout::compute(uint32_t n, const BlockLists& succ, const BlockLists& pred) {
	rpo.compute(n, succ);
	dominators.compute(rpo, pred);

	// back edges (the target dominates the source) head the natural loops
	latchHead_.assign(n, NONE);
	latchNext_.clear();
	latchSource_.clear();
	irreducible = 0;
	for (auto s : rpo.blocks) {
		for (auto t : succ[s]) {
			if (rpo.index[t] > rpo.index[s]) {
				continue;
			}
			if (dominators.dominates(t, s)) {
				latchSource_.push_back(s);
				latchNext_.push_back(latchHead_[t]);
				latchHead_[t] = static_cast<uint32_t>(latchSource_.size() - 1);
			} else {
				++irreducible;
			}
		}
	}
	headers.clear();
	body.clear();
	bodyBegin.assign(n, 0);
	bodyEnd.assign(n, NONE);
	mark.assign(n, 0);
	stamp = 0;
	for (uint32_t h = 0; h < n; ++h) {
		if (latchHead_[h] == NONE) {
			continue;
		}
		headers.push_back(h);
		// the loop: the header, and everything that reaches a latch without passing the header
		const uint32_t s = ++stamp;
		mark[h] = s;
		work_.clear();
		members_.clear();
		for (auto l = latchHead_[h]; l != NONE; l = latchNext_[l]) {
			if (mark[latchSource_[l]] != s) {
				mark[latchSource_[l]] = s;
				work_.push_back(latchSource_[l]);
			}
		}
		while (!work_.empty()) {
			auto b = work_.back();
			work_.pop_back();
			members_.push_back(b);
			for (auto p : pred[b]) {
				if (rpo.index[p] != NONE && mark[p] != s) {
					mark[p] = s;
					work_.push_back(p);
				}
			}
		}
		std::sort(members_.begin(), members_.end(),
		          [&](uint32_t a, uint32_t b) { return rpo.index[a] < rpo.index[b]; });
		bodyBegin[h] = static_cast<uint32_t>(body.size());
		body.insert(body.end(), members_.begin(), members_.end());
		bodyEnd[h] = static_cast<uint32_t>(body.size());
	}

	// layout: reverse postorder, with each natural loop placed contiguously where its header is
	placed_.assign(n, 0);
	layout.clear();
	placeStack_.clear();
	placeStack_.push_back({rpo.blocks.data(), rpo.blocks.data() + rpo.blocks.size()});
	while (!placeStack_.empty()) {
		auto& top = placeStack_.back();
		if (top.first == top.second) {
			placeStack_.pop_back();
			continue;
		}
		const auto b = *top.first++;
		if (placed_[b]) {
			continue;
		}
		placed_[b] = 1;
		layout.push_back(b);
		if (isHeader(b)) {
			placeStack_.push_back({body.data() + bodyBegin[b], body.data() + bodyEnd[b]});
		}
	}
}

/// One function: layout (§3.1), Braun's SSA construction with an explicit stack (§3 step 1) and the emission into the
/// output module. Values during the conversion are `Ref`s: a temporary id (an instruction or block parameter this
/// converter made) or a constant reference. Temporaries become instruction ids when the function is emitted.
///
/// The object is reused for the functions of a module and for the modules of a thread: every table is a flat array
/// that `run` empties and refills, and the arrays keep their memory.
class FunctionConverter {
public:
	/// Binds the converter to a module; `functions` and `callees` are its tables with the attributes the pre-pass
	/// derived.
	void bind(const Module& pre, const std::vector<FunctionRecord>& functions, const std::vector<CalleeRecord>& callees,
	          Module& out, ConversionStatistics& stats, bool optimize, bool countExceptions, bool useExtensionTraits) {
		pre_ = &pre;
		functions_ = &functions;
		callees_ = &callees;
		out_ = &out;
		stats_ = &stats;
		optimize_ = optimize;
		countExceptions_ = countExceptions;
		takesFunctionAddress_.reset();
		useExtensionTraits_ = useExtensionTraits;
	}
	void run(uint32_t function);
	/// The memory the tables hold between runs.
	size_t retainedBytes() const;
	/// Gives the memory back.
	void release();

private:
	const Module& pre() const {
		return *pre_;
	}
	Module& out() const {
		return *out_;
	}
	ConversionStatistics& stats() const {
		return *stats_;
	}
	const std::vector<CalleeRecord>& callees() const {
		return *callees_;
	}

	// ---- the pre-SSA function ---------------------------------------------------------------------------------

	std::span<const uint32_t> blockIds(uint32_t b) const {
		return {pre().extra.data() + blocks_[b].first, blocks_[b].count};
	}
	const Inst& terminator(uint32_t b) const {
		return insts_[blockIds(b).back()];
	}
	void reset(uint32_t function);
	/// A branch whose sides do nothing but set the same bool, one to true and the other to false, and go to the same
	/// block: `val<bool> f = a[i] == b[i];` where the compare gives a plain `bool` that was traced both ways.
	struct BoolDiamond {
		uint32_t join = NONE, variable = NONE;
		bool negated = false; ///< the bool is false where the condition is true
		uint32_t onTrue = NONE, onFalse = NONE;
	};
	[[gnu::noinline]] BoolDiamond boolDiamond(const Inst& branch) const;
	/// Whether block `b` is as short as a side of a bool diamond: what most branches fail.
	bool maySetBool(uint32_t b) const {
		return b < n_ && blocks_[b].count - 2u <= 1;
	}
	void analyze();
	void buildCfg();
	void invertSuccessors();
	bool mergeLoopHeaders();
	void orderBlocks();

	// ---- SSA construction --------------------------------------------------------------------------------------

	enum class Kind : uint8_t { Inst, Phi, Param };

	/// What a temporary is. The hot data in 32 bytes; the variable-length parts live in `words_` and the side tables.
	struct Temp {
		Inst inst {}; // Inst: the instruction, operands as Refs
		uint32_t block = NONE;
		/// Inst: the index in `calls_` for a call and a checked division, the first of the (consecutive) edges of a
		/// terminator, the index in `calls_` of the payload list of an extension operation; Phi, Param: the index in
		/// `phiInfo_`.
		uint32_t aux = NONE;
		Kind kind = Kind::Inst;
		TypeId type = TypeId::Void;
		bool tested = false; // whether a conditional branch depends on the value
	};
	/// A call's operand list and the words after its unwind entry (in `words_`), and the unwind of a call or a checked
	/// division: NO_UNWIND, NO_CLEANUP or a pad (padBase + index, resolved when emitted).
	struct CallInfo {
		uint32_t list = 0, listCount = 0, tail = 0, tailCount = 0;
		uint32_t unwind = NO_UNWIND;
		bool usesPad = false;
	};
	/// A phi or entry parameter: the variable, one operand per incoming edge in registration order (a slice of `words_`
	/// reserved when the block is sealed), the phis that use it, and its links in the lists of its block.
	struct PhiInfo {
		uint32_t variable = NONE;
		uint32_t ops = 0, opsCount = 0;
		uint32_t nextInBlock = NONE;                 // the next phi of the block, in creation order
		uint32_t nextIncomplete = NONE;              // the next phi of the block that waits for the seal
		uint32_t usersHead = NONE, usersTail = NONE; // the phis that have this one as an operand, in `phiUsers_`
	};
	struct PhiUser {
		uint32_t phi, next;
	};
	/// What the conversion knows of a block while it works.
	struct BlockState {
		uint32_t phiHead = NONE, phiTail = NONE;               // phis in creation order (block 0: the parameters first)
		uint32_t incompleteHead = NONE, incompleteTail = NONE; // phis that wait for the seal
		uint32_t incomingCount = 0;                            // live edges that entered the block
		uint32_t bodyBegin = 0, bodyEnd = 0;                   // the temporaries of the instructions in `bodyAll_`
		uint32_t pending = 0;                                  // static predecessors not converted yet
		uint32_t epochAtEnd = 0, writesAtEnd = 0;              // the memory epoch and `writes_` where the block ends
		uint32_t finalPhis = 0;
		bool sealed = false, visited = false, emitted = false;
	};

	struct Pad {
		std::vector<std::pair<uint32_t, Ref>> entries; // destructor callee, object address
	};

	[[gnu::always_inline]] uint32_t newTemp(Kind kind, TypeId type, uint32_t block) {
		Temp t;
		t.kind = kind;
		t.type = type;
		t.block = block;
		if (kind != Kind::Inst) {
			t.aux = static_cast<uint32_t>(phiInfo_.size());
			phiInfo_.emplace_back();
		}
		temps_.push_back(t);
		fwd_.push_back(NONE);
		return static_cast<uint32_t>(temps_.size() - 1);
	}
	bool isTemp(Ref r) const {
		return r != NONE && !isConstRef(r);
	}
	Ref resolve(Ref r) const {
		while (isTemp(r) && fwd_[r] != NONE) {
			r = fwd_[r];
		}
		return r;
	}
	PhiInfo& phiOf(uint32_t phi) {
		return phiInfo_[temps_[phi].aux];
	}
	/// The operands of a phi so far.
	std::span<const uint32_t> opsOf(uint32_t phi) const {
		const auto& info = phiInfo_[temps_[phi].aux];
		return {words_.data() + info.ops, info.opsCount};
	}
	/// Makes room for `count` operands of the phi.
	void reserveOps(uint32_t phi, size_t count) {
		auto& info = phiOf(phi);
		info.ops = static_cast<uint32_t>(words_.size());
		info.opsCount = 0;
		words_.resize(words_.size() + count);
	}
	void pushOp(uint32_t phi, Ref value) {
		auto& info = phiOf(phi);
		words_[info.ops + info.opsCount++] = value;
	}
	/// Notes that `user` has the value among its operands, if the value is a phi.
	void addPhiUser(Ref value, uint32_t user) {
		if (!isTemp(value) || temps_[value].kind != Kind::Phi) {
			return;
		}
		const auto node = static_cast<uint32_t>(phiUsers_.size());
		phiUsers_.push_back(PhiUser {user, NONE});
		auto& info = phiOf(value);
		(info.usersHead == NONE ? info.usersHead : phiUsers_[info.usersTail].next) = node;
		info.usersTail = node;
	}
	/// Appends the phi (or parameter) to the list of its block.
	void linkPhi(uint32_t block, uint32_t phi) {
		auto& state = states_[block];
		if (state.phiTail == NONE) {
			state.phiHead = phi;
		} else {
			phiOf(state.phiTail).nextInBlock = phi;
		}
		state.phiTail = phi;
	}
	static uint64_t defKey(uint32_t variable, uint32_t block) {
		return (static_cast<uint64_t>(block) << 32) | variable;
	}
	Ref getDef(uint32_t variable, uint32_t block) const {
		const auto& last = lastDef_[valueOf_[variable]];
		if (last.block == block) {
			return resolve(last.value);
		}
		const auto* v = currentDef_.find(defKey(variable, block));
		return v == nullptr ? NONE : resolve(*v);
	}
	void setDef(uint32_t variable, uint32_t block, Ref value) {
		auto& last = lastDef_[valueOf_[variable]];
		if (last.block != block && last.block != NONE) {
			currentDef_.set(defKey(variable, last.block), last.value);
		}
		last.block = block;
		last.value = value;
	}
	/// An instruction of the block, which is being converted, gives the variable the value.
	void define(uint32_t variable, uint32_t block, Ref value) {
		auto& last = lastDef_[valueOf_[variable]];
		if (last.block != block && last.block != NONE) {
			currentDef_.set(defKey(variable, last.block), last.value);
		}
		last = Definition {block, value, position_};
	}
	/// The edges that entered the block live, in registration order: a slice of the room its static in-degree gives.
	uint32_t incomingEdge(uint32_t block, uint32_t i) const {
		return incomingEdges_[preds_.start[block] + i];
	}

	Ref operand(Ref r, uint32_t block);
	Ref readVariable(uint32_t variable, uint32_t block);
	struct Frame {
		uint32_t phi, block, next;
		uint32_t chain; // the blocks the read passed on its way to the phi: from here to the end of `chainWords_`
	};
	Ref startRead(uint32_t variable, uint32_t block);
	void collectDefinitions();
	uint32_t climb(uint32_t variable, uint32_t block);
	uint32_t newPhi(uint32_t variable, uint32_t block);
	Ref tryRemoveTrivialPhi(uint32_t phi);
	void seal(uint32_t block);
	void addPhiOperands(uint32_t phi);

	void convertBlock(uint32_t b);
	void convertInstruction(uint32_t b, uint32_t id, const Inst& inst);
	void convertTerminator(uint32_t b, const Inst& inst);
	/// Sets the bool of the diamond that `branch` heads to `value`, its condition; a jump to the join is left of the
	/// branch.
	[[gnu::noinline]] void convertBoolDiamond(uint32_t b, const Inst& branch, Ref value);

	// ---- extension operations (04 §3.3): the shape of the operation says what its fields and payload words are ------
	[[gnu::noinline, gnu::cold]] void convertExtension(uint32_t b, uint32_t id, const Inst& inst);
	/// The payload list of an extension operation, its count word included; empty if it has none.
	std::span<uint32_t> payloadOf(const Temp& temp) {
		if (temp.aux == NONE) {
			return {};
		}
		const auto& info = calls_[temp.aux];
		return {words_.data() + info.list, info.listCount};
	}
	static const ext::ExtOpInfo& extensionInfo(uint16_t opcode) {
		return *ext::ExtensionRegistry::instance().op(opcode); // convertExtension rejected an unknown one
	}
	/// Whether equal instructions compute equal values and a dead one can go: the trait `Pure`, and no write.
	bool isPureExtension(const ext::ExtOpInfo& info) const {
		return useExtensionTraits_ && (info.traits & ext::TraitPure) != 0 &&
		       (info.effects == ext::EffectClass::None || info.effects == ext::EffectClass::Read);
	}
	/// What the simplification hook of the operation answers; NONE without a hook.
	Ref simplifyExtension(const ext::ExtOpInfo& info, const Inst& inst, std::span<uint32_t> payload);
	[[gnu::noinline]] uint32_t refoldExtension(uint32_t t);
	class ExtensionSimplifier;
	uint32_t makeEdge(uint32_t from, uint32_t to);
	uint32_t padFor(const std::vector<std::pair<uint32_t, Ref>>& entries);
	uint32_t convertUnwind(uint32_t b, uint32_t cleanupOffset);
	Ref simplify(Inst& inst);
	/// `(x op c1) op c2` as `x op c`, for the integer operations where that is the same value; also a pointer advanced
	/// twice.
	[[gnu::noinline]] void combineConstants(Inst& inst);
	/// Whether `(x inner c1) outer c2` is one operation with a constant.
	static bool combines(Op outer, Op inner) {
		static_assert(static_cast<int>(Op::Add) == 1 && static_cast<int>(Op::Sub) == 2);
		if (outer != inner) {
			return static_cast<unsigned>(outer) - 1 < 2 && static_cast<unsigned>(inner) - 1 < 2;
		}
		constexpr uint32_t associative = 1u << static_cast<int>(Op::Add) | 1u << static_cast<int>(Op::Sub) |
		                                 1u << static_cast<int>(Op::Mul) | 1u << static_cast<int>(Op::BAnd) |
		                                 1u << static_cast<int>(Op::BOr) | 1u << static_cast<int>(Op::BXor);
		return static_cast<unsigned>(outer) < 32 && (associative >> static_cast<unsigned>(outer) & 1) != 0;
	}
	[[gnu::noinline]] Ref simplifyDivision(Inst& inst);
	/// What the conversion can prove about the value of an integer (unsigned bounds); see `urangeOf`.
	struct URange {
		uint64_t lo, hi;
	};
	[[gnu::noinline]] URange urangeOf(Ref r, int depth) const;
	/// Whether a checked `div`/`rem` cannot throw for the operands it has: the divisor is not 0, and, signed, it is
	/// not -1 or the dividend not the minimum.
	[[gnu::noinline]] bool divisionProvenSafe(const Inst& ni, bool isUnsigned, TypeId type) const;
	/// Whether a division that always throws keeps its operands. A function whose address is taken may be the kernel of
	/// a launch, and device code cannot throw: there `x % 0` is `x` (17-gpu.md, D19), also in the functions a kernel
	/// calls, hence the whole module.
	[[gnu::noinline]] bool keepsThrowingOperands();
	/// A load from a data object at a constant offset, as the constant it reads (13 §5.8); NONE if it is not one.
	[[gnu::noinline]] Ref foldDataLoad(const Inst& inst);

	// ---- common subexpressions (M3.4) --------------------------------------------------------------------------
	// Available values are recorded with the block that computed them; a value can be used in every block that one
	// dominates. Loads and calls that read memory are keyed on the memory epoch, a number that every store and every
	// call that may write takes anew. A block goes on in the epoch in which its immediate dominator ends, if no path
	// between the two writes, and takes a new one else: a store in one arm of an if never lets the join reuse a load
	// from before it. A store makes the value it wrote available to the loads of its address. All entries of the
	// function are in one hash table.
	struct AvailKey {
		uint16_t op;
		uint8_t type, flags;
		uint32_t a, b, c, epoch;
		std::span<const uint32_t> list;
		uint64_t hash;
	};
	struct AvailEntry {
		uint64_t hash;
		uint32_t a, b, c, epoch;
		uint32_t block, value, next;
		uint32_t list, listCount; // in words_
		uint16_t op;
		uint8_t type, flags;
	};
	/// The entries with an equal key that a lookup examines, the newest first: many blocks that do not dominate each
	/// other may compute the same value.
	static constexpr uint32_t MaxAvailCandidates = 16;
	static constexpr uint32_t MaxRefoldSweeps = 3;
	void enterBlockForCse(uint32_t b);
	/// Whether an instruction of the loop that `header` heads may write memory.
	bool loopWrites(uint32_t header);
	/// Whether the pre-SSA core instruction may write memory that a load or a call reads.
	bool mayWrite(const Inst& inst) const {
		const auto op = static_cast<Op>(inst.op);
		constexpr uint32_t ReadsOnly = AttrNoArgWrite | AttrNoOtherWrite;
		return op == Op::Store || op == Op::CallIndirect ||
		       (op == Op::Call && !(inst.a < callees().size() && (callees()[inst.a].attrs & ReadsOnly) == ReadsOnly));
	}
	static bool mayWrite(const ext::ExtOpInfo& info) {
		return info.effects == ext::EffectClass::Write || info.effects == ext::EffectClass::ReadWrite;
	}
	static uint64_t hashOf(const AvailKey& k);
	Ref findAvailable(const AvailKey& key, uint32_t b) const;
	[[gnu::always_inline]] void addAvailable(const AvailKey& key, uint32_t b, Ref value);
	/// What the branches that dominate `b` decided about the condition of the branch at its end.
	std::optional<bool> knownCondition(Ref cond, uint32_t b);
	/// Makes the value a store wrote available to the loads of its address.
	[[gnu::noinline]] void addStored(const Inst& store, uint32_t b);
	[[gnu::noinline]] void growAvailable();
	/// Whether `ni` may be shared, and the key that says so; calls are keyed on their argument list.
	bool availKey(const Inst& ni, uint32_t b, std::span<const uint32_t> args, AvailKey& key) const;
	std::vector<AvailEntry> availEntries_;
	std::vector<uint32_t> availHead_; // the buckets: the first entry, NONE for none
	uint32_t nextEpoch_ = 1;
	uint32_t writes_ = 0;    // the instructions converted so far that may write
	uint32_t nextWrite_ = 0; // the first block (by layout position) from the last examined one on that may write

	TypeId typeOfRef(Ref r) const {
		return isConstRef(r) ? static_cast<TypeId>(out().consts.record(r).type) : temps_[r].type;
	}

	// ---- emission ----------------------------------------------------------------------------------------------

	/// Without extension operations in the function, the loops over its instructions do not look for them.
	template <bool Extensions>
	[[gnu::noinline]] void emit();
	/// Appends every block that only an unconditional branch enters to the block that ends in the branch.
	void mergeBlocks();
	/// The arguments a branch along `edge` passes: the live phis of its target, in order, appended to `list_`.
	void appendBranchArgs(uint32_t edge);
	/// Whether a backend without unwind tables makes the call through a capture thunk: an external callee, an
	/// intrinsic or an indirect call (a call of a function of the module needs none).
	bool needsCaptureThunk(Op op, uint32_t callee) const {
		if (op == Op::CallIndirect) {
			return true;
		}
		const auto kind =
		    callee < callees().size() ? static_cast<CalleeKind>(callees()[callee].kind) : CalleeKind::External;
		return kind == CalleeKind::External || kind == CalleeKind::Intrinsic;
	}
	/// Whether the temporary's `aux` is an index in `calls_`.
	static bool hasCallInfo(const Temp& t) {
		const auto op = static_cast<Op>(t.inst.op);
		return t.aux != NONE && (op == Op::Call || op == Op::CallIndirect || op == Op::Div || op == Op::Rem);
	}
	Ref finalRef(Ref r) const {
		r = resolve(r);
		return isTemp(r) ? finalId_[r] : r;
	}

	const Module* pre_ = nullptr;
	const std::vector<FunctionRecord>* functions_ = nullptr;
	const std::vector<CalleeRecord>* callees_ = nullptr;
	Module* out_ = nullptr;
	ConversionStatistics* stats_ = nullptr;
	bool optimize_ = true;
	bool countExceptions_ = false;
	bool useExtensionTraits_ = true;
	bool hasExtensions_ = false; // the function has an extension operation
	uint32_t f_ = 0;
	const FunctionRecord* rec_ = nullptr;
	std::span<const Inst> insts_;
	std::span<const BlockRecord> blocks_;
	/// Constant branches are folded and dead blocks dropped; off for a function with an irreducible region, where a
	/// block can be entered through an edge from a block that comes later.
	bool foldBranches_ = false;
	/// A branch of this function folded or a block was dropped.
	bool graphChanged_ = false;
	uint32_t irreducibleHere_ = 0;
	std::vector<uint32_t> emitOrder_;

	uint32_t n_ = 0;                           // blocks
	std::optional<bool> takesFunctionAddress_; // whether the module does, once a division asked for it
	std::vector<uint8_t> isVariable_;
	BlockLists succ_; // per block: the successors, in terminator order
	BlockLists preds_;
	std::vector<uint8_t>
	    orphaned_; // the blocks that nothing enters any more: of bool diamonds, empty merges; empty if there are none
	/// `mergeLoopHeaders`: a jump of the graph, by its place in `succ_`, to the merge at `header`.
	struct MergeEdge {
		uint32_t place;
		uint32_t header;
		bool back;
	};
	struct MergeBlock {
		uint32_t leadsTo = NONE; // of an empty block that several enter: the first block after it that is not one
		uint32_t entries = 0;    // the edges to the block itself
		uint32_t backEdges = 0;
		uint32_t shared = NONE; // of a header: the empty block that takes the back edges, if there are several
		bool malformed = false; // of a header
	};
	std::vector<MergeEdge> mergeEdges_;
	std::vector<MergeBlock> mergeBlocks_;
	std::vector<uint32_t> emptyMerges_;
	std::vector<std::pair<uint32_t, uint32_t>> searchStack_;
	std::vector<uint8_t> searchState_;
	Layout cfg_, liveCfg_;
	std::vector<uint32_t> layoutIndex_;
	/// Per variable (by its number, see `analyze`) the slice [definitionStart_[v], definitionStart_[v + 1]) of
	/// `definitions_`: the layout positions of the blocks that define it, ascending. Built when a read first needs it.
	std::vector<uint32_t> definitionStart_, definitions_;
	std::vector<std::pair<uint32_t, uint32_t>> definitionWork_; // (variable, position) in layout order
	uint32_t variables_ = 0;
	bool definitionsCollected_ = false;

	std::vector<Temp> temps_;
	std::vector<uint32_t> fwd_;
	uint32_t phisForwarded_ = 0; // the phis that tryRemoveTrivialPhi forwarded to another value
	std::vector<BlockState> states_;
	std::vector<uint32_t> bodyAll_; // the temporaries of the instructions, block by block, terminator last
	std::vector<uint32_t> bodySrc_; // parallel to `bodyAll_`, with debug data: the pre-SSA instruction each came from
	/// Per variable (by its number) the block it was written in last and the value; the values it has in other blocks
	/// are in `currentDef_`. Most reads and writes are in the block of the last one, and need no hash table.
	struct Definition {
		uint32_t block = NONE;
		Ref value = NONE;
		uint32_t position = 0; // in the layout, of the last block converted so far that assigns the variable
	};
	std::vector<Definition> lastDef_;
	uint32_t position_ = 0; // in the layout, of the block being converted
	FlatMap currentDef_;    // (block, variable) -> value, of a variable that was written in another block since
	std::vector<uint32_t> incomingEdges_; // per block a slice (at preds_.start) of its live incoming edge ids
	std::vector<Ref> valueOf_;            // pre-SSA instruction id -> its value, or for a variable its number
	std::vector<PhiInfo> phiInfo_;
	std::vector<PhiUser> phiUsers_;
	std::vector<CallInfo> calls_;
	std::vector<uint32_t> words_;                // the lists of calls and the operands of phis
	std::vector<uint32_t> args_, argsResolved_;  // scratch: the operands of the call being converted
	std::vector<Frame> frames_;                  // scratch of readVariable
	std::vector<uint32_t> chainWords_, phiWork_; // scratch of readVariable and tryRemoveTrivialPhi
	std::vector<Pad> pads_;
	std::map<std::vector<std::pair<uint32_t, Ref>>, uint32_t> padIndex_;
	std::vector<Edge> dynEdges_;
	std::vector<uint32_t> edgeSlot_; // per live edge: its position among the incoming edges of its target

	// the emission
	std::vector<uint32_t> finalId_;
	std::vector<uint8_t> marked_;
	std::vector<uint32_t> markWork_, list_, padBlock_, padOrder_, fillPosition_;
	BlockLists liveSucc_, livePred_;
};

size_t FunctionConverter::retainedBytes() const {
	return mergeEdges_.capacity() * sizeof(MergeEdge) + mergeBlocks_.capacity() * sizeof(MergeBlock) +
	       emptyMerges_.capacity() * 4 + searchStack_.capacity() * sizeof(searchStack_[0]) + searchState_.capacity() +
	       emitOrder_.capacity() * 4 + isVariable_.capacity() + succ_.capacityBytes() + preds_.capacityBytes() +
	       cfg_.capacityBytes() + liveCfg_.capacityBytes() + currentDef_.capacityBytes() +
	       lastDef_.capacity() * sizeof(Definition) + layoutIndex_.capacity() * 4 +
	       (definitionStart_.capacity() + definitions_.capacity()) * 4 +
	       definitionWork_.capacity() * sizeof(definitionWork_[0]) + temps_.capacity() * sizeof(Temp) +
	       fwd_.capacity() * 4 + states_.capacity() * sizeof(BlockState) + bodyAll_.capacity() * 4 +
	       incomingEdges_.capacity() * 4 + valueOf_.capacity() * 4 + phiInfo_.capacity() * sizeof(PhiInfo) +
	       phiUsers_.capacity() * sizeof(PhiUser) + calls_.capacity() * sizeof(CallInfo) + words_.capacity() * 4 +
	       availEntries_.capacity() * sizeof(AvailEntry) + availHead_.capacity() * 4 +
	       dynEdges_.capacity() * sizeof(Edge) + edgeSlot_.capacity() * 4 + finalId_.capacity() * 4 +
	       marked_.capacity() +
	       (markWork_.capacity() + list_.capacity() + padBlock_.capacity() + padOrder_.capacity() +
	        fillPosition_.capacity()) *
	           4 +
	       liveSucc_.capacityBytes() + livePred_.capacityBytes();
}

void FunctionConverter::release() {
	*this = FunctionConverter();
}

bool FunctionConverter::loopWrites(uint32_t header) {
	const uint32_t first = layoutIndex_[header];
	const uint32_t end = first + cfg_.loopSize(header);
	// the headers come in layout order, so no block is examined twice
	for (nextWrite_ = std::max(nextWrite_, first); nextWrite_ < end; ++nextWrite_) {
		const auto ids = blockIds(cfg_.layout[nextWrite_]);
		if (std::any_of(ids.begin(), ids.end(), [&](uint32_t id) {
			    const auto& inst = insts_[id];
			    if (inst.op >= FIRST_EXTENSION_OP) {
				    const auto* info = ext::ExtensionRegistry::instance().op(inst.op);
				    return info == nullptr || mayWrite(*info);
			    }
			    return mayWrite(inst);
		    })) {
			return true;
		}
	}
	return false;
}

void FunctionConverter::enterBlockForCse(uint32_t b) {
	auto& state = states_[b];
	if (b != 0) {
		const uint32_t dominator = cfg_.dominators.idom(b);
		const auto& before = states_[dominator];
		const auto preds = preds_[b];
		// The blocks between the two in layout order are all that a path from the dominator can take, and in a loop
		// header those of its loop (see `climb`). Irreducible regions do not keep that order.
		if ((preds.size() == 1 && preds[0] == dominator) ||
		    (irreducibleHere_ == 0 && before.writesAtEnd == writes_ && !(cfg_.isHeader(b) && loopWrites(b)))) {
			state.epochAtEnd = before.epochAtEnd;
			return;
		}
	}
	state.epochAtEnd = nextEpoch_++;
}

Ref FunctionConverter::findAvailable(const AvailKey& key, uint32_t b) const {
	uint32_t candidates = 0;
	for (uint32_t e = availHead_[key.hash & (availHead_.size() - 1)]; e != NONE; e = availEntries_[e].next) {
		const auto& entry = availEntries_[e];
		if (entry.hash != key.hash || entry.op != key.op || entry.type != key.type || entry.flags != key.flags ||
		    entry.a != key.a || entry.b != key.b || entry.c != key.c || entry.epoch != key.epoch ||
		    entry.listCount != key.list.size() ||
		    !std::equal(key.list.begin(), key.list.end(), words_.begin() + entry.list)) {
			continue;
		}
		if (entry.block == b || cfg_.dominators.dominates(entry.block, b)) {
			return resolve(entry.value);
		}
		if (++candidates == MaxAvailCandidates) {
			break;
		}
	}
	return NONE;
}

void FunctionConverter::growAvailable() {
	// twice the buckets, and every entry chained again
	availHead_.assign(availHead_.size() * 2, NONE);
	for (uint32_t e = 0; e < availEntries_.size(); ++e) {
		auto& bucket = availHead_[availEntries_[e].hash & (availHead_.size() - 1)];
		availEntries_[e].next = bucket;
		bucket = e;
	}
}

inline void FunctionConverter::addAvailable(const AvailKey& key, uint32_t b, Ref value) {
	if (availEntries_.size() >= availHead_.size()) {
		growAvailable(); // the table is at most full
	}
	auto& bucket = availHead_[key.hash & (availHead_.size() - 1)];
	const auto listOffset = static_cast<uint32_t>(words_.size());
	appendWords(words_, key.list.data(), key.list.size());
	availEntries_.push_back(AvailEntry {key.hash, key.a, key.b, key.c, key.epoch, b, value, bucket, listOffset,
	                                    static_cast<uint32_t>(key.list.size()), key.op, key.type, key.flags});
	bucket = static_cast<uint32_t>(availEntries_.size() - 1);
}

uint64_t FunctionConverter::hashOf(const AvailKey& k) {
	constexpr uint64_t M1 = 0x9E3779B97F4A7C15ull, M2 = 0xC2B2AE3D27D4EB4Full;
	uint64_t h = (uint64_t(k.op) << 16 | uint64_t(k.type) << 8 | k.flags) * M1;
	h = (h ^ (uint64_t(k.a) << 32 | k.b)) * M2;
	h = (h ^ (uint64_t(k.c) << 32 | k.epoch)) * M1;
	for (uint32_t v : k.list) {
		h = (h ^ v) * M2;
	}
	// the low bits pick the bucket
	return h ^ (h >> 32);
}

void FunctionConverter::addStored(const Inst& store, uint32_t b) {
	const Inst load {static_cast<uint16_t>(Op::Load), static_cast<uint8_t>(typeOfRef(store.b)), 0, store.a, 0, 0};
	AvailKey key {};
	availKey(load, b, {}, key);
	addAvailable(key, b, store.b);
}

bool FunctionConverter::availKey(const Inst& ni, uint32_t b, std::span<const uint32_t> args, AvailKey& key) const {
	const auto op = static_cast<Op>(ni.op);
	const auto* info = coreOpInfo(ni.op);
	key = AvailKey {ni.op, ni.type, ni.flags, ni.a, ni.b, ni.c, 0, {}, 0};
	if (info->flags & OpPure) {
		const bool commutative = op == Op::Add || op == Op::Mul || op == Op::BAnd || op == Op::BOr || op == Op::BXor ||
		                         op == Op::And || op == Op::Or;
		if (commutative && !semantics::isFloatType(static_cast<TypeId>(ni.type)) && key.a > key.b) {
			std::swap(key.a, key.b);
		}
		key.hash = hashOf(key);
		return true;
	}
	if (op == Op::Load) {
		key.flags = 0; // the alignment does not matter for the value
		key.epoch = states_[b].epochAtEnd;
		key.hash = hashOf(key);
		return true;
	}
	if (op == Op::Call && ni.a < callees().size()) {
		// only a call that neither writes, nor throws, nor fails to return can be shared
		const auto attrs = callees()[ni.a].attrs;
		constexpr uint32_t Needed = AttrNoArgWrite | AttrNoOtherWrite | AttrNoUnwind | AttrWillReturn;
		if ((attrs & Needed) != Needed) {
			return false;
		}
		const bool reads = (attrs & (AttrNoArgRead | AttrNoOtherRead)) != (AttrNoArgRead | AttrNoOtherRead);
		key.c = 0;
		key.epoch = reads ? states_[b].epochAtEnd : 0;
		key.list = args;
		key.hash = hashOf(key);
		return true;
	}
	return false;
}

// ---- analysis -------------------------------------------------------------------------------------------------

void FunctionConverter::analyze() {
	isVariable_.assign(insts_.size(), 0);
	valueOf_.assign(insts_.size(), NONE);
	variables_ = 0;
	definitionsCollected_ = false;
	for (const auto& inst : insts_) {
		if (inst.op == static_cast<uint16_t>(Op::Assign) && inst.a < insts_.size() && !isVariable_[inst.a]) {
			isVariable_[inst.a] = 1;
			valueOf_[inst.a] = variables_++;
		}
	}
	lastDef_.assign(variables_, Definition {});
}

FunctionConverter::BoolDiamond FunctionConverter::boolDiamond(const Inst& branch) const {
	const uint32_t* list = pre().extra.data() + branch.c;
	BoolDiamond d;
	d.onTrue = branch.b;
	d.onFalse = list[1 + list[1] + 1];
	std::array<uint32_t, 2> join {}, variable {};
	std::array<bool, 2> value {};
	for (int k = 0; k < 2; ++k) {
		const uint32_t b = k == 0 ? d.onTrue : d.onFalse;
		if (!maySetBool(b)) {
			return {};
		}
		const auto ids = blockIds(b);
		const auto& set = insts_[ids[ids.size() - 2]];
		const auto& jump = insts_[ids.back()];
		const bool isAssign = set.op == static_cast<uint16_t>(Op::Assign);
		if (jump.op != static_cast<uint16_t>(Op::Br) || (!isAssign && set.op != static_cast<uint16_t>(Op::Var))) {
			return {};
		}
		variable[k] = isAssign ? set.a : ids[ids.size() - 2];
		Ref constant = isAssign ? set.b : set.a;
		if (ids.size() == 3) {
			// the constant is a `var` of its own first
			const auto& first = insts_[ids[0]];
			if (first.op != static_cast<uint16_t>(Op::Var) || !isAssign || constant != ids[0] || isVariable_[ids[0]]) {
				return {};
			}
			constant = first.a;
		}
		if (!isConstRef(constant) || static_cast<TypeId>(insts_[variable[k]].type) != TypeId::Bool) {
			return {};
		}
		value[k] = (out().consts.record(constant).bits & 1) != 0;
		join[k] = jump.a;
	}
	if (join[0] != join[1] || variable[0] != variable[1] || value[0] == value[1]) {
		return {};
	}
	d.join = join[0];
	d.variable = variable[0];
	d.negated = !value[0];
	return d;
}

void FunctionConverter::buildCfg() {
	n_ = rec_->blockCount;
	orphaned_.clear();
	succ_.clear();
	for (uint32_t b = 0; b < n_; ++b) {
		if (blocks_[b].count == 0) {
			fail(f_, "an empty block");
		}
		const auto& term = terminator(b);
		auto addSucc = [&](uint32_t to) {
			if (to >= n_) {
				fail(f_, "a branch to a block that does not exist");
			}
			succ_.items.push_back(to);
		};
		switch (static_cast<Op>(term.op)) {
		case Op::Br:
			addSucc(term.a);
			break;
		case Op::CondBr: {
			const uint32_t* list = pre().extra.data() + term.c;
			const uint32_t onFalse = list[1 + list[1] + 1]; // [prob, trueArgc, trueArgs..., falseBlk, ...]
			if (optimize_ && maySetBool(term.b) && maySetBool(onFalse)) [[unlikely]] {
				if (const auto d = boolDiamond(term); d.join != NONE) {
					// the block sets the bool itself (convertBoolDiamond); one successor says so
					addSucc(d.join);
					orphaned_.resize(n_, 0);
					orphaned_[d.onTrue] = orphaned_[d.onFalse] = 1;
					break;
				}
			}
			addSucc(term.b);
			addSucc(onFalse);
			break;
		}
		case Op::Ret:
			break;
		default:
			fail(f_, "a block does not end in a terminator");
		}
		succ_.endList();
	}
	invertSuccessors();
	if (optimize_ && mergeLoopHeaders()) {
		invertSuccessors();
	}
}

/// Gives a loop one header and one back edge if empty blocks in front of its header are all that keeps it from that.
///
/// The tracers split a block for each path that merges in it. The third path to one operation splits the merge block at
/// its start, and leaves an empty block that only the earlier paths take. In front of a loop, these can be an entry and
/// the back edge: with a later entry around the empty block, the loop has two entries, which no loop pass takes and
/// which turns off the folding of branches in the function. If the later path is a second back edge, there are two
/// loops with one body. The order in which the paths were traced means nothing, so the entries go to the header itself,
/// and back edges, if there are several, share an empty block. Returns whether an edge moved.
bool FunctionConverter::mergeLoopHeaders() {
	emptyMerges_.clear();
	for (uint32_t b = 1; b < n_; ++b) {
		if (blocks_[b].count == 1 && preds_[b].size() > 1 && terminator(b).op == static_cast<uint16_t>(Op::Br)) {
			emptyMerges_.push_back(b);
		}
	}
	if (emptyMerges_.empty()) {
		return false;
	}
	mergeBlocks_.assign(n_, MergeBlock {});
	for (auto b : emptyMerges_) {
		mergeBlocks_[b].leadsTo = succ_[b][0];
	}
	for (auto b : emptyMerges_) {
		auto to = mergeBlocks_[b].leadsTo;
		for (size_t steps = 0; mergeBlocks_[to].leadsTo != NONE; to = mergeBlocks_[to].leadsTo) {
			if (++steps > emptyMerges_.size()) {
				return false; // an endless loop of empty blocks
			}
		}
		mergeBlocks_[b].leadsTo = to;
	}
	// a depth-first search that sees the empty blocks and the block they lead to as one
	constexpr uint8_t OPEN = 1, DONE = 2;
	mergeEdges_.clear();
	searchState_.assign(n_, 0);
	searchStack_.clear();
	searchStack_.emplace_back(0, succ_.start[0]);
	searchState_[0] = OPEN;
	while (!searchStack_.empty()) {
		auto& [block, place] = searchStack_.back();
		if (place == succ_.start[block + 1]) {
			searchState_[block] = DONE;
			searchStack_.pop_back();
			continue;
		}
		const auto target = succ_.items[place];
		const auto header = mergeBlocks_[target].leadsTo == NONE ? target : mergeBlocks_[target].leadsTo;
		const bool back = searchState_[header] == OPEN;
		mergeEdges_.push_back({place, header, back});
		++(back ? mergeBlocks_[target].backEdges : mergeBlocks_[target].entries);
		++place;
		if (searchState_[header] == 0) {
			searchState_[header] = OPEN;
			searchStack_.emplace_back(header, succ_.start[header]);
		}
	}
	bool any = false;
	for (auto b : emptyMerges_) {
		const auto& empty = mergeBlocks_[b];
		auto& header = mergeBlocks_[empty.leadsTo];
		if (empty.backEdges == 0) {
			continue; // in front of the loop, or of no loop: it stays
		}
		if (empty.entries > 0 || header.backEdges > 0 || header.shared != NONE) {
			any = header.malformed = true;
		}
		if (header.shared == NONE) {
			header.shared = b;
		}
	}
	for (auto b : emptyMerges_) {
		auto& header = mergeBlocks_[mergeBlocks_[b].leadsTo];
		if (succ_[b][0] != mergeBlocks_[b].leadsTo && header.shared != NONE) {
			any = header.malformed = true; // an empty block in front of another
		}
	}
	if (!any) {
		return false;
	}
	for (auto b : emptyMerges_) {
		auto& header = mergeBlocks_[mergeBlocks_[b].leadsTo];
		if (header.malformed) {
			succ_.items[succ_.start[b]] = mergeBlocks_[b].leadsTo;
			header.backEdges += mergeBlocks_[b].backEdges; // now all of the loop
		}
	}
	for (const auto& edge : mergeEdges_) {
		const auto& header = mergeBlocks_[edge.header];
		if (!header.malformed) {
			continue;
		}
		auto& target = succ_.items[edge.place];
		if (edge.back) {
			target = header.backEdges > 1 ? header.shared : edge.header;
		} else if (mergeBlocks_[target].backEdges > 0) {
			target = edge.header;
		}
	}
	// the empty blocks that nothing enters any more
	orphaned_.resize(n_, 0);
	for (auto b : emptyMerges_) {
		const auto header = mergeBlocks_[b].leadsTo;
		stats().mergedLoopHeaders += mergeBlocks_[header].malformed && mergeBlocks_[header].shared == b;
		orphaned_[b] = mergeBlocks_[header].malformed;
	}
	return true;
}

void FunctionConverter::invertSuccessors() {
	if (orphaned_.empty()) {
		preds_.invert(n_, succ_);
		return;
	}
	// the predecessors without the blocks that only the branches of bool diamonds, or no jump any more, entered
	preds_.start.assign(n_ + 1, 0);
	for (auto to : succ_.items) {
		++preds_.start[to + 1];
	}
	for (uint32_t b = 1; b < orphaned_.size(); ++b) {
		// (a side of the diamond that another branch enters stays)
		orphaned_[b] = orphaned_[b] != 0 && preds_.start[b + 1] == 0;
	}
	for (uint32_t b = 1; b < orphaned_.size(); ++b) {
		if (orphaned_[b] != 0) {
			--preds_.start[succ_[b][0] + 1];
		}
	}
	for (uint32_t b = 0; b < n_; ++b) {
		preds_.start[b + 1] += preds_.start[b];
	}
	preds_.items.assign(preds_.start[n_], 0);
	fillPosition_.assign(preds_.start.begin(), preds_.start.end() - 1);
	for (uint32_t b = 0; b < n_; ++b) {
		if (orphaned_[b] == 0) {
			for (auto to : succ_[b]) {
				preds_.items[fillPosition_[to]++] = b;
			}
		}
	}
}

void FunctionConverter::orderBlocks() {
	cfg_.compute(n_, succ_, preds_);
	if (!preds_[0].empty()) {
		for (auto p : preds_[0]) {
			if (cfg_.rpo.index[p] != NONE) {
				fail(f_, "the entry block has a predecessor");
			}
		}
	}
	stats().irreducibleRegions += cfg_.irreducible;
	irreducibleHere_ += cfg_.irreducible;

	stats().loops += static_cast<uint32_t>(cfg_.headers.size());
	layoutIndex_.assign(n_, NONE);
	for (uint32_t i = 0; i < cfg_.layout.size(); ++i) {
		layoutIndex_[cfg_.layout[i]] = i;
	}
}

// ---- Braun's construction -------------------------------------------------------------------------------------

uint32_t FunctionConverter::newPhi(uint32_t variable, uint32_t block) {
	auto type = static_cast<TypeId>(insts_[variable].type);
	auto id = newTemp(Kind::Phi, type, block);
	phiOf(id).variable = variable;
	linkPhi(block, id);
	return id;
}

Ref FunctionConverter::operand(Ref r, uint32_t block) {
	if (r == NONE || isConstRef(r)) {
		return r;
	}
	if (r >= insts_.size()) {
		fail(f_, "an operand that is not an instruction");
	}
	if (isVariable_[r]) {
		return readVariable(r, block);
	}
	if (valueOf_[r] == NONE) {
		fail(f_, "%" + std::to_string(r) + " is used before it is defined");
	}
	return resolve(valueOf_[r]);
}

void FunctionConverter::collectDefinitions() {
	definitionsCollected_ = true;
	definitionStart_.assign(variables_ + 1, 0);
	definitionWork_.clear();
	const auto define = [&](uint32_t variable, uint32_t position) {
		const auto v = valueOf_[variable];
		++definitionStart_[v + 1];
		definitionWork_.push_back({v, position});
	};
	for (uint32_t i = 0; i < cfg_.layout.size(); ++i) {
		const auto b = cfg_.layout[i];
		for (auto id : blockIds(b)) {
			if (insts_[id].op == static_cast<uint16_t>(Op::Assign)) {
				define(insts_[id].a, i);
			} else if (isVariable_[id]) {
				define(id, i);
			}
		}
		if (!orphaned_.empty() && succ_[b].size() == 1 && terminator(b).op == static_cast<uint16_t>(Op::CondBr)) {
			define(boolDiamond(terminator(b)).variable, i);
		}
	}
	for (uint32_t v = 0; v < variables_; ++v) {
		definitionStart_[v + 1] += definitionStart_[v];
	}
	definitions_.resize(definitionWork_.size());
	fillPosition_.assign(definitionStart_.begin(), definitionStart_.end() - 1);
	for (const auto& [v, position] : definitionWork_) {
		definitions_[fillPosition_[v]++] = position;
	}
}

/// The highest dominator of `block` at whose end the variable has the value it has at the start of `block`, found
/// without a phi at the joins and loop headers on the way (`block` itself if its own start may merge values). In a
/// function without irreducible regions a path from the immediate dominator d of a block to the block runs through
/// blocks between the two in layout order, and, where the block heads a loop, through that loop: if none of them
/// defines the variable, its value is that at the end of d.
uint32_t FunctionConverter::climb(uint32_t variable, uint32_t block) {
	const auto v = valueOf_[variable];
	const uint32_t position = layoutIndex_[block];
	// The blocks before this one are converted, so if the last definition so far is before it, that is the one above.
	// Else, and where the read reaches a loop header, the list of all definitions says.
	uint32_t above = lastDef_[v].position;
	uint32_t below = NONE; // the first definition at the block or after it
	bool searched = false;
	const auto search = [&] {
		if (!definitionsCollected_) {
			collectDefinitions();
		}
		const auto first = definitions_.begin() + definitionStart_[v],
		           last = definitions_.begin() + definitionStart_[v + 1];
		const auto next = std::lower_bound(first, last, position);
		above = next == first ? NONE : next[-1];
		below = next == last ? NONE : *next;
		searched = true;
	};
	if (above >= position) {
		search();
	}
	while (block != 0) {
		const uint32_t d = cfg_.dominators.idom(block);
		if (above > layoutIndex_[d]) {
			break; // (NONE: there is no definition above, and the read fails where it always did)
		}
		if (cfg_.isHeader(block)) {
			if (!searched) {
				search();
				if (above > layoutIndex_[d]) {
					break; // a definition in a block that turned out dead
				}
			}
			if (below != NONE && below - layoutIndex_[block] < cfg_.loopSize(block)) {
				break;
			}
			++stats().invariantHeaderReads;
		}
		block = d;
		if (above == layoutIndex_[d]) {
			break;
		}
	}
	return block;
}

Ref FunctionConverter::startRead(uint32_t variable, uint32_t block) {
	const auto base = static_cast<uint32_t>(chainWords_.size());
	Ref value = NONE;
	for (;;) {
		if (auto d = getDef(variable, block); d != NONE) {
			value = d;
			break;
		}
		if (irreducibleHere_ == 0 && (!states_[block].sealed || states_[block].incomingCount > 1)) {
			// a variable that nothing defines between here and a dominator has the value it had there: no phi at the
			// joins between, nor in a loop header whose loop does not assign it
			if (const uint32_t to = climb(variable, block); to != block) {
				chainWords_.push_back(block);
				block = to;
				continue;
			}
		}
		if (!states_[block].sealed) {
			auto phi = newPhi(variable, block);
			auto& state = states_[block];
			if (state.incompleteTail == NONE) {
				state.incompleteHead = phi;
			} else {
				phiOf(state.incompleteTail).nextIncomplete = phi;
			}
			state.incompleteTail = phi;
			setDef(variable, block, phi);
			value = phi;
			break;
		}
		const auto count = states_[block].incomingCount;
		if (count == 1) {
			chainWords_.push_back(block);
			block = dynEdges_[incomingEdge(block, 0)].from;
			continue;
		}
		if (count == 0) {
			fail(f_, "%" + std::to_string(variable) + " is read before it is defined");
		}
		auto phi = newPhi(variable, block);
		reserveOps(phi, count);
		setDef(variable, block, phi);
		frames_.push_back(Frame {phi, block, 0, base});
		return NONE;
	}
	for (auto i = base; i < chainWords_.size(); ++i) {
		setDef(variable, chainWords_[i], value);
	}
	chainWords_.resize(base);
	return value;
}

Ref FunctionConverter::readVariable(uint32_t variable, uint32_t block) {
	const auto frameBase = frames_.size();
	if (Ref v = startRead(variable, block); v != NONE) {
		return v;
	}
	Ref delivered = NONE;
	while (frames_.size() > frameBase) {
		if (delivered != NONE) {
			auto& parent = frames_.back();
			pushOp(parent.phi, delivered);
			addPhiUser(delivered, parent.phi);
			++parent.next;
			delivered = NONE;
		}
		auto& f = frames_.back();
		const auto count = states_[f.block].incomingCount;
		if (f.next < count) {
			const auto from = dynEdges_[incomingEdge(f.block, f.next)].from;
			const auto var = phiOf(f.phi).variable;
			if (Ref v = startRead(var, from); v != NONE) {
				delivered = v;
			}
			continue;
		}
		const Frame done = f;
		frames_.pop_back();
		const auto var = phiOf(done.phi).variable;
		Ref value = tryRemoveTrivialPhi(done.phi);
		setDef(var, done.block, value);
		for (auto i = done.chain; i < chainWords_.size(); ++i) {
			setDef(var, chainWords_[i], value);
		}
		chainWords_.resize(done.chain);
		if (frames_.size() == frameBase) {
			return resolve(value);
		}
		delivered = value;
	}
	fail(f_, "unreachable");
}

Ref FunctionConverter::tryRemoveTrivialPhi(uint32_t phi) {
	phiWork_.clear();
	phiWork_.push_back(phi);
	Ref result = phi;
	bool first = true;
	while (!phiWork_.empty()) {
		auto p = phiWork_.back();
		phiWork_.pop_back();
		if (fwd_[p] != NONE || temps_[p].kind != Kind::Phi) {
			continue;
		}
		Ref same = NONE;
		bool trivial = true;
		for (auto op : opsOf(p)) {
			op = resolve(op);
			if (op == same || op == p) {
				continue;
			}
			if (same != NONE) {
				trivial = false;
				break;
			}
			same = op;
		}
		if (!trivial || same == NONE) {
			continue; // merges two values, or only ever sees itself
		}
		fwd_[p] = same;
		++phisForwarded_;
		++stats().removedPhis;
		if (first) {
			result = same;
		}
		const auto& from = phiOf(p);
		for (auto u = from.usersHead; u != NONE; u = phiUsers_[u].next) {
			if (phiUsers_[u].phi != p) {
				phiWork_.push_back(phiUsers_[u].phi);
			}
		}
		if (from.usersHead != NONE && isTemp(same) && temps_[same].kind == Kind::Phi) {
			// the users of `p` are users of `same` now; nobody asks for those of `p` again
			auto& to = phiOf(same);
			(to.usersHead == NONE ? to.usersHead : phiUsers_[to.usersTail].next) = from.usersHead;
			to.usersTail = from.usersTail;
		}
		first = false;
	}
	return resolve(result);
}

void FunctionConverter::addPhiOperands(uint32_t phi) {
	// the operands, one per incoming edge, in the order the edges were registered
	const auto block = temps_[phi].block;
	const auto variable = phiOf(phi).variable;
	const auto count = states_[block].incomingCount;
	reserveOps(phi, count);
	for (uint32_t i = 0; i < count; ++i) {
		auto from = dynEdges_[incomingEdge(block, i)].from;
		Ref v = readVariable(variable, from);
		pushOp(phi, v);
		addPhiUser(v, phi);
	}
	tryRemoveTrivialPhi(phi);
}

void FunctionConverter::seal(uint32_t block) {
	states_[block].sealed = true;
	auto phi = states_[block].incompleteHead;
	states_[block].incompleteHead = states_[block].incompleteTail = NONE;
	while (phi != NONE) {
		const auto next = phiOf(phi).nextIncomplete;
		addPhiOperands(phi);
		phi = next;
	}
}

// ---- instructions -----------------------------------------------------------------------------------------------

uint32_t FunctionConverter::makeEdge(uint32_t from, uint32_t to) {
	dynEdges_.push_back({from, to});
	auto id = static_cast<uint32_t>(dynEdges_.size() - 1);
	auto slot = states_[to].incomingCount++;
	incomingEdges_[preds_.start[to] + slot] = id;
	edgeSlot_.push_back(slot);
	return id;
}

uint32_t FunctionConverter::padFor(const std::vector<std::pair<uint32_t, Ref>>& entries) {
	auto it = padIndex_.find(entries);
	if (it != padIndex_.end()) {
		return it->second;
	}
	pads_.push_back(Pad {entries});
	auto index = static_cast<uint32_t>(pads_.size() - 1);
	padIndex_.emplace(entries, index);
	return index;
}

uint32_t FunctionConverter::convertUnwind(uint32_t b, uint32_t cleanupOffset) {
	const uint32_t* list = pre().extra.data() + cleanupOffset;
	if (list[0] == 0) {
		return NO_CLEANUP;
	}
	std::vector<std::pair<uint32_t, Ref>> entries;
	for (uint32_t i = 0; i < list[0]; ++i) {
		entries.emplace_back(list[1 + 2 * i], operand(list[2 + 2 * i], b));
	}
	return padFor(entries);
}

Ref FunctionConverter::simplify(Inst& ni) {
	using namespace semantics;
	const auto op = static_cast<Op>(ni.op);
	const auto type = static_cast<TypeId>(ni.type);
	auto isC = [&](Ref r) {
		return isConstRef(r);
	};
	auto bitsOf = [&](Ref r) {
		return out().consts.record(r).bits;
	};
	auto make = [&](uint64_t bits, TypeId t, std::initializer_list<Ref> from) -> Ref {
		auto provenance = Provenance::Literal;
		for (auto r : from) {
			if (isC(r)) {
				provenance = leastTrusted(provenance, static_cast<Provenance>(out().consts.record(r).provenance));
			}
		}
		return out().consts.intern(t, provenance, bits);
	};
	const bool integer = type == TypeId::I8 || type == TypeId::I16 || type == TypeId::I32 || type == TypeId::I64;
	const bool isBool = type == TypeId::Bool;

	switch (op) {
	case Op::Add:
	case Op::Sub:
	case Op::Mul:
	case Op::Div:
	case Op::Rem:
	case Op::And:
	case Op::Or:
	case Op::BAnd:
	case Op::BOr:
	case Op::BXor:
	case Op::Shl:
	case Op::Shr: {
		if (integer || type == TypeId::Ptr) {
			const Ref other = isC(ni.b) ? ni.a : isC(ni.a) ? ni.b : NONE;
			if (isTemp(other) && temps_[other].kind == Kind::Inst &&
			    combines(op, static_cast<Op>(temps_[other].inst.op))) {
				combineConstants(ni);
			}
		}
		if (type == TypeId::Ptr) {
			return isC(ni.b) && bitsOf(ni.b) == 0 ? ni.a : NONE;
		}
		if (isC(ni.a) && isC(ni.b)) {
			if (auto r = evalBinary(op, ni.flags, type, bitsOf(ni.a), bitsOf(ni.b))) {
				return make(*r, type, {ni.a, ni.b});
			}
			// a division that throws stays, as the unconditional throw (see simplifyDivision)
			return op == Op::Div || op == Op::Rem ? simplifyDivision(ni) : NONE;
		}
		if (op == Op::Div || op == Op::Rem) {
			return simplifyDivision(ni);
		}
		if (!integer && !isBool) {
			return NONE; // floats: no algebra (IEEE keeps x + 0.0 and x * 1.0 apart from x for -0.0 and NaN payloads)
		}
		const bool aZero = isC(ni.a) && canon(bitsOf(ni.a), type) == 0;
		const bool bZero = isC(ni.b) && canon(bitsOf(ni.b), type) == 0;
		const bool aOne = isC(ni.a) && canon(bitsOf(ni.a), type) == 1;
		const bool bOne = isC(ni.b) && canon(bitsOf(ni.b), type) == 1;
		const bool aOnes = isC(ni.a) && canon(bitsOf(ni.a), type) == mask(type);
		const bool bOnes = isC(ni.b) && canon(bitsOf(ni.b), type) == mask(type);
		switch (op) {
		case Op::Add:
			return bZero ? ni.a : aZero ? ni.b : NONE;
		case Op::Sub:
			return bZero ? ni.a : NONE;
		case Op::Mul:
			if (aZero || bZero) {
				return make(0, type, {ni.a, ni.b});
			}
			return bOne ? ni.a : aOne ? ni.b : NONE;
		case Op::BAnd:
			if (aZero || bZero) {
				return make(0, type, {ni.a, ni.b});
			}
			return bOnes ? ni.a : aOnes ? ni.b : NONE;
		case Op::BOr:
			if (aOnes || bOnes) {
				return make(mask(type), type, {ni.a, ni.b});
			}
			return bZero ? ni.a : aZero ? ni.b : NONE;
		case Op::BXor:
			return bZero ? ni.a : aZero ? ni.b : NONE;
		case Op::Shl:
		case Op::Shr:
			return bZero ? ni.a : NONE;
		case Op::And:
			if (aZero || bZero) {
				return make(0, type, {ni.a, ni.b});
			}
			return bOne ? ni.a : aOne ? ni.b : NONE;
		case Op::Or:
			if (aOne || bOne) {
				return make(1, type, {ni.a, ni.b});
			}
			return bZero ? ni.a : aZero ? ni.b : NONE;
		default:
			return NONE;
		}
	}
	case Op::FNeg:
	case Op::Not:
	case Op::BNot:
		if (isC(ni.a)) {
			if (auto r = evalUnary(op, type, bitsOf(ni.a))) {
				return make(*r, type, {ni.a});
			}
		}
		return NONE;
	case Op::Cmp: {
		const auto operandType = typeOfRef(ni.a);
		if (isC(ni.a) && isC(ni.b)) {
			return make(evalCompare(ni.flags, bitsOf(ni.a), bitsOf(ni.b), operandType), TypeId::Bool, {ni.a, ni.b});
		}
		// the same integer value on both sides (a float may be NaN)
		if (ni.a == ni.b && !isFloatType(operandType) && !isC(ni.a)) {
			const unsigned predicate = ni.flags & 7;
			return make(predicate == 0 || predicate == 3 || predicate == 5 ? 1 : 0, TypeId::Bool, {});
		}
		return NONE;
	}
	case Op::Select:
		if (isC(ni.a)) {
			return (bitsOf(ni.a) & 1) ? ni.b : ni.c;
		}
		return ni.b == ni.c ? ni.b : NONE;
	case Op::Cast: {
		if (isC(ni.a)) {
			const auto from = typeOfRef(ni.a);
			if (from != TypeId::Ptr && type != TypeId::Ptr) {
				if (auto r = evalCast(ni.flags & 15, bitsOf(ni.a), from, type)) {
					return make(*r, type, {ni.a});
				}
			}
		}
		return NONE;
	}
	default:
		return NONE;
	}
}

void FunctionConverter::combineConstants(Inst& ni) {
	const auto op = static_cast<Op>(ni.op);
	const bool sum = op == Op::Add || op == Op::Sub;
	// the value and the constant of `value op constant`; the constant is on the left at most of a commutative integer
	// operation (13 §5.1: a pointer is the left operand of an `add`)
	const auto split = [&](const Inst& inst, Ref& value, Ref& constant) {
		value = inst.a;
		constant = inst.b;
		if (isConstRef(value) && static_cast<Op>(inst.op) != Op::Sub && static_cast<TypeId>(inst.type) != TypeId::Ptr) {
			std::swap(value, constant);
		}
		return isTemp(value) && isConstRef(constant);
	};
	Ref outer = NONE, outerConstant = NONE, inner = NONE, innerConstant = NONE;
	if (!split(ni, outer, outerConstant)) {
		return;
	}
	const auto& from = temps_[outer].inst;
	const auto fromOp = static_cast<Op>(from.op);
	if (from.type != ni.type || !split(from, inner, innerConstant)) {
		return;
	}
	const auto first = out().consts.record(innerConstant);
	const auto second = out().consts.record(outerConstant);
	const auto type = static_cast<TypeId>(second.type);
	if (static_cast<TypeId>(first.type) != type) {
		return;
	}
	// a sum is an addition of both constants, each negated if it is subtracted
	const auto term = [&](Op o, uint64_t bits) {
		return o == Op::Sub ? uint64_t {0} - bits : bits;
	};
	const auto bits = sum ? semantics::evalBinary(Op::Add, 0, type, term(fromOp, first.bits), term(op, second.bits))
	                      : semantics::evalBinary(op, 0, type, first.bits, second.bits);
	if (!bits) {
		return;
	}
	ni.op = static_cast<uint16_t>(sum ? Op::Add : op);
	ni.a = resolve(inner);
	ni.b = out().consts.intern(
	    type, leastTrusted(static_cast<Provenance>(first.provenance), static_cast<Provenance>(second.provenance)),
	    *bits);
	++stats().combinedConstants;
}

FunctionConverter::URange FunctionConverter::urangeOf(Ref r, int depth) const {
	using namespace semantics;
	const TypeId t = typeOfRef(r);
	const uint64_t full = mask(t);
	const URange any {0, full};
	if (isConstRef(r)) {
		const auto v = canon(out().consts.record(r).bits, t);
		return {v, v};
	}
	if (!isTemp(r)) {
		return any;
	}
	r = resolve(r);
	if (isConstRef(r)) {
		const auto v = canon(out().consts.record(r).bits, t);
		return {v, v};
	}
	if (depth <= 0 || temps_[r].kind != Kind::Inst || t == TypeId::Ptr || isFloatType(t)) {
		return any;
	}
	const Inst& i = temps_[r].inst;
	auto constantAmount = [&](Ref amount, uint64_t& k) {
		if (!isConstRef(amount)) {
			return false;
		}
		k = canon(out().consts.record(amount).bits, t) % widthOf(t);
		return true;
	};
	switch (static_cast<Op>(i.op)) {
	case Op::Cast: {
		const auto from = typeOfRef(i.a);
		if (from == TypeId::Ptr || isFloatType(from)) {
			return any;
		}
		const auto ra = urangeOf(i.a, depth - 1);
		switch (i.flags & 15) {
		case 1: // zext: the same unsigned value
			return ra;
		case 0: // sext: the same value where the operand is not negative
			return ra.hi < (1ull << (widthOf(from) - 1)) ? ra : any;
		case 2: // trunc: the same value where it fits
			return ra.hi <= full ? ra : any;
		default:
			return any;
		}
	}
	case Op::BAnd: {
		const auto ra = urangeOf(i.a, depth - 1), rb = urangeOf(i.b, depth - 1);
		return {0, std::min(ra.hi, rb.hi)};
	}
	case Op::BOr: {
		// no bit is cleared, so the result is at least each operand, and below the next power of two above both
		const auto ra = urangeOf(i.a, depth - 1), rb = urangeOf(i.b, depth - 1);
		const uint64_t top = std::max(ra.hi, rb.hi);
		const uint64_t cap = top == 0 ? 0 : (~0ull >> std::countl_zero(top));
		return {std::max(ra.lo, rb.lo), cap & full};
	}
	case Op::Add: {
		const auto ra = urangeOf(i.a, depth - 1), rb = urangeOf(i.b, depth - 1);
		uint64_t lo, hi;
		if (__builtin_add_overflow(ra.lo, rb.lo, &lo) || __builtin_add_overflow(ra.hi, rb.hi, &hi) || hi > full) {
			return any; // may wrap
		}
		return {lo, hi};
	}
	case Op::Mul: {
		const auto ra = urangeOf(i.a, depth - 1), rb = urangeOf(i.b, depth - 1);
		uint64_t lo, hi;
		if (__builtin_mul_overflow(ra.lo, rb.lo, &lo) || __builtin_mul_overflow(ra.hi, rb.hi, &hi) || hi > full) {
			return any;
		}
		return {lo, hi};
	}
	case Op::Shr: {
		uint64_t k;
		if (!(i.flags & 1) || !constantAmount(i.b, k)) {
			return any;
		}
		const auto ra = urangeOf(i.a, depth - 1);
		return {ra.lo >> k, ra.hi >> k};
	}
	case Op::Shl: {
		uint64_t k;
		if (!constantAmount(i.b, k)) {
			return any;
		}
		const auto ra = urangeOf(i.a, depth - 1);
		return ra.hi <= (full >> k) ? URange {ra.lo << k, ra.hi << k} : any;
	}
	case Op::Div:
	case Op::Rem: {
		if (!(i.flags & 1)) {
			return any;
		}
		const auto ra = urangeOf(i.a, depth - 1);
		if (static_cast<Op>(i.op) == Op::Div) {
			return {0, ra.hi};
		}
		const auto rb = urangeOf(i.b, depth - 1);
		return {0, rb.hi == 0 ? ra.hi : std::min(ra.hi, rb.hi - 1)};
	}
	case Op::Select: {
		const auto rb = urangeOf(i.b, depth - 1), rc = urangeOf(i.c, depth - 1);
		return {std::min(rb.lo, rc.lo), std::max(rb.hi, rc.hi)};
	}
	default:
		return any;
	}
}

bool FunctionConverter::divisionProvenSafe(const Inst& ni, bool isUnsigned, TypeId type) const {
	using namespace semantics;
	const auto divisor = urangeOf(ni.b, 4);
	if (divisor.lo == 0) {
		return false; // may be 0
	}
	if (isUnsigned || divisor.hi < mask(type)) {
		return true; // not 0, and (signed) not -1
	}
	// the divisor may be -1: the division is still safe if the dividend cannot be the minimum
	const auto dividend = urangeOf(ni.a, 4);
	const uint64_t minimum = 1ull << (widthOf(type) - 1);
	return dividend.hi < minimum || dividend.lo > minimum;
}

/// The folding of an integer or float `div`/`rem` (D10, 06 §4): kept out of `simplify`, whose path for the other
/// operations is the hot one.
Ref FunctionConverter::simplifyDivision(Inst& ni) {
	using namespace semantics;
	const auto op = static_cast<Op>(ni.op);
	const auto type = static_cast<TypeId>(ni.type);
	auto isC = [&](Ref r) {
		return isConstRef(r);
	};
	auto bitsOf = [&](Ref r) {
		return out().consts.record(r).bits;
	};
	auto make = [&](uint64_t bits, TypeId t, std::initializer_list<Ref> from) -> Ref {
		auto provenance = Provenance::Literal;
		for (auto r : from) {
			if (isC(r)) {
				provenance = leastTrusted(provenance, static_cast<Provenance>(out().consts.record(r).provenance));
			}
		}
		return out().consts.intern(t, provenance, bits);
	};
	if (isC(ni.a) && isC(ni.b)) {
		if (auto r = evalBinary(op, ni.flags, type, bitsOf(ni.a), bitsOf(ni.b))) {
			return make(*r, type, {ni.a, ni.b});
		}
		// a division that throws stays, as the unconditional throw: the minimum divided by -1 becomes a division by 0,
		// which every backend and the folding below recognize
		if ((ni.flags & 2) && canon(bitsOf(ni.b), type) != 0 && !keepsThrowingOperands()) {
			ni.a = make(0, type, {});
			ni.b = make(0, type, {});
			++stats().throwingDivisions;
		}
		return NONE;
	}
	if (isFloatType(type)) {
		return NONE;
	}
	const bool isUnsigned = ni.flags & 1;
	if (isC(ni.b) && canon(bitsOf(ni.b), type) == 0) {
		// a divisor of 0 throws whatever the dividend is: the instruction is the unconditional throw, and
		// does not keep its dividend alive (13 §5.10; NIR 1.0 has no terminator that does not return)
		if ((ni.flags & 2) && (!isC(ni.a) || canon(bitsOf(ni.a), type) != 0) && !keepsThrowingOperands()) {
			ni.a = make(0, type, {});
			++stats().throwingDivisions;
		}
		return NONE;
	}
	if (isC(ni.b) && divisorIsAlwaysSafe(isUnsigned, type, bitsOf(ni.b))) {
		// a divisor that makes every division safe needs no check, and by 1 the division is the identity
		if (ni.flags & 2) {
			ni.flags &= ~uint8_t(2);
			++stats().uncheckedDivisions;
		}
		if (canon(bitsOf(ni.b), type) == 1) {
			return op == Op::Div ? ni.a : make(0, type, {ni.a});
		}
	} else if ((ni.flags & 2) && divisionProvenSafe(ni, isUnsigned, type)) {
		ni.flags &= ~uint8_t(2);
		++stats().uncheckedDivisions;
		++stats().provenDivisions;
	}
	return NONE;
}

bool FunctionConverter::keepsThrowingOperands() {
	if (!takesFunctionAddress_) {
		takesFunctionAddress_ = std::any_of(pre().insts.begin(), pre().insts.end(),
		                                    [](const Inst& inst) { return static_cast<Op>(inst.op) == Op::FuncAddr; });
	}
	return *takesFunctionAddress_;
}

Ref FunctionConverter::foldDataLoad(const Inst& ni) {
	using namespace semantics;
	const auto type = static_cast<TypeId>(ni.type);
	auto isC = [&](Ref r) {
		return isConstRef(r);
	};
	auto bitsOf = [&](Ref r) {
		return out().consts.record(r).bits;
	};
	auto make = [&](uint64_t bits, TypeId t, std::initializer_list<Ref>) -> Ref {
		return out().consts.intern(t, Provenance::Literal, bits);
	};
	// a load from a data object at a constant offset reads bytes the module owns (13 §5.8): `data.addr`, possibly
	// advanced by constant `add`s
	const bool scalar = type == TypeId::I8 || type == TypeId::I16 || type == TypeId::I32 || type == TypeId::I64 ||
	                    type == TypeId::F32 || type == TypeId::F64;
	if (!scalar) {
		return NONE;
	}
	uint64_t offset = 0;
	Ref base = ni.a;
	for (int depth = 0; depth < 16 && isTemp(base); ++depth) {
		base = resolve(base);
		const auto& t = temps_[base];
		if (t.kind != Kind::Inst) {
			return NONE;
		}
		if (t.inst.op == static_cast<uint16_t>(Op::DataAddr)) {
			if (t.inst.a >= out().data.size()) {
				return NONE;
			}
			const auto& object = out().data[t.inst.a];
			const uint64_t size = widthOf(type) / 8;
			if (offset > object.size || size > object.size - offset || offset % size != 0 || object.align < size) {
				return NONE; // outside the object or not aligned: undefined, so left to run
			}
			uint64_t bits = 0;
			std::memcpy(&bits, out().dataBytes.data() + object.byteOffset + offset, size);
			return make(bits, type, {});
		}
		if (t.inst.op == static_cast<uint16_t>(Op::Add) && t.type == TypeId::Ptr && isC(t.inst.b)) {
			offset += bitsOf(t.inst.b);
			base = t.inst.a;
			continue;
		}
		return NONE;
	}
	return NONE;
}

void FunctionConverter::convertInstruction(uint32_t b, uint32_t id, const Inst& inst) {
	const auto op = static_cast<Op>(inst.op);
	switch (op) {
	case Op::BlockArg:
		return; // the parameters were made with the entry block
	case Op::Var: {
		Ref value = operand(inst.a, b);
		if (isVariable_[id]) {
			define(id, b, value);
		} else {
			valueOf_[id] = value;
		}
		return;
	}
	case Op::Assign:
		define(inst.a, b, operand(inst.b, b));
		return;
	default:
		break;
	}
	const auto* info = coreOpInfo(inst.op);
	if (info == nullptr) [[unlikely]] {
		return convertExtension(b, id, inst);
	}
	Inst ni = inst;
	if (info->a == OperandKind::Value || info->a == OperandKind::ValueOpt) {
		ni.a = operand(inst.a, b);
	}
	if (info->b == OperandKind::Value) {
		ni.b = operand(inst.b, b);
	}
	if (info->c == OperandKind::Value) {
		ni.c = operand(inst.c, b);
	}
	if (optimize_) {
		if (Ref folded = op == Op::Load ? foldDataLoad(ni) : simplify(ni); folded != NONE) {
			++stats().folded;
			if (isVariable_[id]) {
				define(id, b, folded);
			} else {
				valueOf_[id] = folded;
			}
			return;
		}
	}
	AvailKey key {};
	bool shareable = false;
	if (optimize_ && op != Op::Call) {
		shareable = availKey(ni, b, {}, key);
		if (shareable) {
			if (Ref hit = findAvailable(key, b); hit != NONE) {
				++stats().cse;
				if (isVariable_[id]) {
					define(id, b, hit);
				} else {
					valueOf_[id] = hit;
				}
				return;
			}
		}
	}
	auto t = newTemp(Kind::Inst, static_cast<TypeId>(inst.type), b);
	temps_[t].inst = ni;
	switch (op) {
	case Op::Div:
	case Op::Rem:
		if (ni.flags & 2) {
			auto pad = convertUnwind(b, inst.c);
			temps_[t].aux = static_cast<uint32_t>(calls_.size());
			calls_.push_back(CallInfo {0, 0, 0, 0, pad, pad != NO_CLEANUP});
		}
		temps_[t].inst.c = 0;
		break;
	case Op::Call:
	case Op::CallIndirect: {
		const uint32_t* list = pre().extra.data() + inst.c;
		const uint32_t argc = list[0];
		args_.clear();
		for (uint32_t i = 0; i < argc; ++i) {
			args_.push_back(operand(list[1 + i], b)); // may grow temps_ and words_
		}
		const uint32_t unwind = list[1 + argc];
		// a callee that cannot throw needs no unwind entry and no cleanup (M3.5: only where the final noUnwind is
		// clear)
		const bool cannotThrow =
		    optimize_ && op == Op::Call && inst.a < callees().size() && (callees()[inst.a].attrs & AttrNoUnwind) != 0;
		CallInfo call;
		if (unwind == NO_UNWIND) {
			call.unwind = NO_UNWIND;
		} else if (cannotThrow) {
			call.unwind = NO_UNWIND;
			++stats().droppedUnwinds;
			stats().droppedCaptureThunks += needsCaptureThunk(op, inst.a);
		} else {
			auto pad = convertUnwind(b, unwind);
			call.unwind = pad;
			call.usesPad = pad != NO_CLEANUP;
		}
		const uint32_t* tail = list + 2 + argc;
		const uint32_t tailCount = op == Op::Call ? 1 : 2;
		call.list = static_cast<uint32_t>(words_.size());
		call.listCount = argc;
		appendWords(words_, args_.data(), args_.size());
		call.tail = static_cast<uint32_t>(words_.size());
		call.tailCount = tailCount;
		appendWords(words_, tail, tailCount);
		temps_[t].aux = static_cast<uint32_t>(calls_.size());
		calls_.push_back(call);
		temps_[t].inst.c = 0;
		if (cannotThrow) { // (else it cannot be shared, see availKey)
			argsResolved_.clear();
			for (auto v : args_) {
				argsResolved_.push_back(resolve(v));
			}
			shareable = availKey(ni, b, argsResolved_, key);
			if (shareable) {
				if (Ref hit = findAvailable(key, b); hit != NONE) {
					// the temporary stays out of the block's body and is never emitted
					++stats().cse;
					if (isVariable_[id]) {
						define(id, b, hit);
					} else {
						valueOf_[id] = hit;
					}
					return;
				}
			}
		}
		break;
	}
	default:
		break;
	}
	// a store, and a call that may write, start a new memory epoch, in which a load of what was stored is known
	if (optimize_ && !shareable) {
		if (mayWrite(inst)) {
			states_[b].epochAtEnd = nextEpoch_++;
			++writes_;
		}
		if (op == Op::Store) {
			addStored(ni, b);
		}
	}
	if (shareable && inst.type != static_cast<uint8_t>(TypeId::Void)) {
		addAvailable(key, b, t);
	}
	bodyAll_.push_back(t);
	if (inst.type != static_cast<uint8_t>(TypeId::Void)) {
		if (isVariable_[id]) {
			define(id, b, t);
		} else {
			valueOf_[id] = t;
		}
	}
}

void FunctionConverter::convertBoolDiamond(uint32_t b, const Inst& branch, Ref value) {
	const auto diamond = boolDiamond(branch);
	if (diamond.negated) {
		Inst negation {static_cast<uint16_t>(Op::Not), static_cast<uint8_t>(TypeId::Bool), 0, value, 0, 0};
		value = simplify(negation);
		if (value == NONE) {
			value = newTemp(Kind::Inst, TypeId::Bool, b);
			temps_[value].inst = negation;
			bodyAll_.push_back(value);
		}
	}
	define(diamond.variable, b, value);
	++stats().boolDiamonds;
}

/// The view a simplification hook has of the function.
class FunctionConverter::ExtensionSimplifier final : public ext::SimplifyContext {
public:
	explicit ExtensionSimplifier(FunctionConverter& converter) : converter_(converter) {
	}
	const Inst* definition(Ref value) const override {
		value = converter_.resolve(value);
		if (!converter_.isTemp(value) || converter_.temps_[value].kind != Kind::Inst) {
			return nullptr;
		}
		return &converter_.temps_[value].inst;
	}
	std::vector<Ref> extensionOperands(Ref value) const override {
		std::vector<Ref> result;
		value = converter_.resolve(value);
		if (converter_.isTemp(value) && converter_.temps_[value].inst.op >= FIRST_EXTENSION_OP) {
			const auto& temp = converter_.temps_[value];
			Inst copy = temp.inst;
			forEachExtensionRef(copy, converter_.payloadOf(temp).data(),
			                    [&](Ref r) { result.push_back(converter_.resolve(r)); });
		}
		return result;
	}
	std::optional<uint64_t> constant(Ref value) const override {
		if (!isConstRef(value) || isExtension(typeOf(value))) {
			return std::nullopt;
		}
		return pool().record(value).bits;
	}
	std::span<const std::byte> constantBytes(Ref value) const override {
		if (!isConstRef(value) || !isExtension(typeOf(value))) {
			return {};
		}
		const auto& record = pool().record(value);
		return pool().wideBytes(record, ext::ExtensionRegistry::instance().type(record.type)->size);
	}
	Ref makeConstant(TypeId type, uint64_t bits) override {
		return pool().intern(type, Provenance::Literal, bits);
	}
	Ref makeConstant(TypeId type, std::span<const std::byte> bytes) override {
		const auto* info = ext::ExtensionRegistry::instance().type(static_cast<uint8_t>(type));
		const std::vector<std::byte> copy(bytes.begin(), bytes.end()); // `bytes` may be a slice of the pool
		return pool().internBytes(type, Provenance::Literal, copy, std::min<uint32_t>(info->align, 16));
	}

private:
	ConstPool& pool() const {
		return converter_.out().consts;
	}
	TypeId typeOf(Ref value) const {
		return static_cast<TypeId>(pool().record(value).type);
	}
	FunctionConverter& converter_;
};

Ref FunctionConverter::simplifyExtension(const ext::ExtOpInfo& info, const Inst& inst, std::span<uint32_t> payload) {
	if (!info.simplify) {
		return NONE;
	}
	std::vector<Ref> operands;
	Inst copy = inst;
	forEachExtensionRef(copy, payload.data(), [&](Ref r) { operands.push_back(resolve(r)); });
	ExtensionSimplifier context(*this);
	context.operands = operands;
	context.flags = inst.flags;
	return info.simplify(context);
}

void FunctionConverter::convertExtension(uint32_t b, uint32_t id, const Inst& inst) {
	const auto* info = ext::ExtensionRegistry::instance().op(inst.op);
	if (info == nullptr) {
		fail(f_, "the extension operation " + std::to_string(inst.op) + ", which is not registered");
	}
	hasExtensions_ = true;
	const auto setResult = [&](Ref value) {
		if (isVariable_[id]) {
			define(id, b, value);
		} else {
			valueOf_[id] = value;
		}
	};
	Inst ni = inst;
	args_.clear();
	if (info->shape.c == ext::FieldKind::List) {
		const uint32_t* list = pre().extra.data() + inst.c;
		args_.assign(list, list + 1 + list[0]);
		ni.c = 0;
	}
	forEachExtensionRef(ni, args_.data(), [&](uint32_t& r) { r = operand(r, b); });
	forEachExtensionRef(ni, args_.data(), [&](uint32_t& r) { r = resolve(r); });
	const bool pure = optimize_ && isPureExtension(*info);
	AvailKey key {};
	if (pure) {
		if (Ref folded = simplifyExtension(*info, ni, args_); folded != NONE) {
			++stats().folded;
			return setResult(folded);
		}
		key = AvailKey {ni.op, ni.type, ni.flags, ni.a, ni.b, ni.c, 0, args_, 0};
		if ((info->traits & ext::TraitCommutative) != 0 && info->shape.a == ext::FieldKind::Value &&
		    info->shape.b == ext::FieldKind::Value && key.a > key.b) {
			std::swap(key.a, key.b);
		}
		key.epoch = info->effects == ext::EffectClass::Read ? states_[b].epochAtEnd : 0;
		key.hash = hashOf(key);
		if (Ref hit = findAvailable(key, b); hit != NONE) {
			++stats().cse;
			return setResult(hit);
		}
	} else if (mayWrite(*info)) {
		states_[b].epochAtEnd = nextEpoch_++;
		++writes_;
	}
	const auto t = newTemp(Kind::Inst, static_cast<TypeId>(inst.type), b);
	temps_[t].inst = ni;
	if (!args_.empty()) {
		CallInfo payload;
		payload.list = static_cast<uint32_t>(words_.size());
		payload.listCount = static_cast<uint32_t>(args_.size());
		appendWords(words_, args_.data(), args_.size());
		temps_[t].aux = static_cast<uint32_t>(calls_.size());
		calls_.push_back(payload);
	}
	if (pure && inst.type != static_cast<uint8_t>(TypeId::Void)) {
		addAvailable(key, b, t);
	}
	bodyAll_.push_back(t);
	if (inst.type != static_cast<uint8_t>(TypeId::Void)) {
		setResult(t);
	}
}

uint32_t FunctionConverter::refoldExtension(uint32_t t) {
	auto& temp = temps_[t];
	const auto& info = extensionInfo(temp.inst.op);
	if (!isPureExtension(info)) {
		return 0;
	}
	bool resolved = false;
	forEachExtensionRef(temp.inst, payloadOf(temp).data(), [&](uint32_t& r) {
		const auto now = resolve(r);
		resolved |= now != r;
		r = now;
	});
	if (!resolved) {
		return 0;
	}
	const Ref folded = simplifyExtension(info, temp.inst, payloadOf(temp));
	if (folded == NONE || folded == t) {
		return 0;
	}
	fwd_[t] = folded;
	++stats().refoldedInsts;
	return 1;
}

std::optional<bool> FunctionConverter::knownCondition(Ref cond, uint32_t b) {
	// how far up the dominator tree a branch on the same value is looked for
	constexpr uint32_t MaxSteps = 64;
	const auto withoutNegations = [&](Ref value, bool& negated) {
		value = resolve(value);
		while (isTemp(value) && temps_[value].kind == Kind::Inst &&
		       temps_[value].inst.op == static_cast<uint16_t>(Op::Not)) {
			value = resolve(temps_[value].inst.a);
			negated = !negated;
		}
		return value;
	};
	bool negated = false;
	cond = withoutNegations(cond, negated);
	if (!isTemp(cond)) {
		return std::nullopt;
	}
	if (!temps_[cond].tested) {
		temps_[cond].tested = true; // most conditions are tested once
		return std::nullopt;
	}
	for (uint32_t steps = 0; b != 0 && steps < MaxSteps; ++steps) {
		const uint32_t dominator = cfg_.dominators.idom(b);
		// if the edge from the dominator is the only way into the block, the block knows which way the branch went
		const auto succ = succ_[dominator];
		if (preds_[b].size() == 1 && succ.size() == 2 && succ[0] != succ[1]) {
			const auto& branch = temps_[bodyAll_[states_[dominator].bodyEnd - 1]].inst;
			bool otherNegated = false;
			if (branch.op == static_cast<uint16_t>(Op::CondBr) && withoutNegations(branch.a, otherNegated) == cond) {
				return ((succ[0] == b) != otherNegated) != negated;
			}
		}
		b = dominator;
	}
	return std::nullopt;
}

void FunctionConverter::convertTerminator(uint32_t b, const Inst& inst) {
	auto t = newTemp(Kind::Inst, TypeId::Void, b);
	temps_[t].inst = inst;
	// the successors whose edge is live: both of a conditional branch unless its condition folded
	std::array<uint32_t, 2> targets {};
	uint32_t targetCount = 0;
	uint32_t dropped = NONE;
	const auto succ = succ_[b];
	switch (static_cast<Op>(inst.op)) {
	case Op::Ret:
		temps_[t].inst.a = operand(inst.a, b);
		break;
	case Op::Br:
		targets[targetCount++] = succ[0];
		temps_[t].inst.a = succ[0];
		break;
	case Op::CondBr: {
		const uint32_t* list = pre().extra.data() + inst.c;
		auto cond = operand(inst.a, b);
		if (succ.size() == 1) [[unlikely]] {
			convertBoolDiamond(b, inst, cond);
			temps_[t].inst = Inst {static_cast<uint16_t>(Op::Br), static_cast<uint8_t>(TypeId::Void), 0, succ[0], 0, 0};
			targets[targetCount++] = succ[0];
			break;
		}
		temps_[t].inst.a = cond;
		temps_[t].inst.b = succ[0];
		temps_[t].inst.c = list[0]; // the probability
		std::optional<bool> known;
		if (foldBranches_) {
			known = isConstRef(cond) ? out().consts.record(cond).bits & 1 : knownCondition(cond, b);
		}
		if (known) {
			const bool taken = *known;
			const auto target = succ[taken ? 0 : 1];
			// the conditional branch becomes a jump to the taken target
			temps_[t].inst.op = static_cast<uint16_t>(Op::Br);
			temps_[t].inst.a = target;
			temps_[t].inst.b = 0;
			temps_[t].inst.c = 0;
			targets[targetCount++] = target;
			dropped = succ[taken ? 1 : 0];
			++stats().foldedBranches;
			graphChanged_ = true;
		} else {
			targets[targetCount++] = succ[0];
			targets[targetCount++] = succ[1];
		}
		break;
	}
	default:
		fail(f_, "not a terminator");
	}
	bodyAll_.push_back(t);
	// register the live edges; a block whose last incoming edge this was can be sealed
	for (uint32_t i = 0; i < targetCount; ++i) {
		auto e = makeEdge(b, targets[i]);
		if (i == 0) {
			temps_[t].aux = e; // the false edge, if any, is the next one
		}
	}
	for (uint32_t i = 0; i < targetCount; ++i) {
		if (--states_[targets[i]].pending == 0) {
			seal(targets[i]);
		}
	}
	if (dropped != NONE && --states_[dropped].pending == 0) {
		seal(dropped);
	}
}

void FunctionConverter::convertBlock(uint32_t b) {
	const auto ids = blockIds(b);
	states_[b].bodyBegin = static_cast<uint32_t>(bodyAll_.size());
	const bool debug = pre().hasDebugData();
	for (size_t k = 0; k + 1 < ids.size(); ++k) {
		convertInstruction(b, ids[k], insts_[ids[k]]);
		if (debug) {
			bodySrc_.resize(bodyAll_.size(), ids[k]);
		}
	}
	convertTerminator(b, insts_[ids.back()]);
	if (debug) {
		bodySrc_.resize(bodyAll_.size(), ids.back());
	}
	states_[b].bodyEnd = static_cast<uint32_t>(bodyAll_.size());
}

// ---- emission ---------------------------------------------------------------------------------------------------

void FunctionConverter::appendBranchArgs(uint32_t edge) {
	const auto to = dynEdges_[edge].to;
	if (!states_[to].emitted) {
		list_.push_back(0);
		return;
	}
	const auto countAt = list_.size();
	list_.push_back(0);
	for (auto phi = states_[to].phiHead; phi != NONE; phi = phiOf(phi).nextInBlock) {
		if (fwd_[phi] != NONE || !marked_[phi]) {
			continue;
		}
		const auto ops = opsOf(phi);
		const uint32_t slot = edgeSlot_[edge];
		list_.push_back(slot < ops.size() ? finalRef(ops[slot]) : NONE);
	}
	list_[countAt] = static_cast<uint32_t>(list_.size() - countAt - 1);
}

void FunctionConverter::mergeBlocks() {
	const bool debug = pre().hasDebugData();
	// copies [begin, end) of the bodies down to `at`, or to the end of the array
	const auto moveBody = [&](uint32_t at, uint32_t begin, uint32_t end) {
		if (at + (end - begin) > bodyAll_.size()) {
			bodyAll_.resize(at + (end - begin));
			if (debug) {
				bodySrc_.resize(at + (end - begin));
			}
		}
		for (uint32_t k = begin; k < end; ++k, ++at) {
			bodyAll_[at] = bodyAll_[k];
			if (debug) {
				bodySrc_[at] = bodySrc_[k];
			}
		}
	};
	size_t kept = 0;
	uint32_t previous = NONE; // the block before in the order, and the one that holds its instructions
	uint32_t holder = NONE;
	uint32_t sourceEnd = NONE; // where the body of the block before ended before it moved
	const auto hasPhi = [&](uint32_t b) {
		for (auto phi = states_[b].phiHead; phi != NONE; phi = phiOf(phi).nextInBlock) {
			if (fwd_[phi] == NONE) {
				return true;
			}
		}
		return false;
	};
	for (const auto b : emitOrder_) {
		auto& state = states_[b];
		// (the layout keeps a block and its only successor together, if nothing else enters that)
		const uint32_t begin = state.bodyBegin, bodyEnd = state.bodyEnd;
		if (state.incomingCount == 1 && previous != NONE && dynEdges_[incomingEdge(b, 0)].from == previous &&
		    temps_[bodyAll_[states_[holder].bodyEnd - 1]].inst.op == static_cast<uint16_t>(Op::Br) && !hasPhi(b)) {
			auto& to = states_[holder];
			if (begin != sourceEnd && to.bodyEnd != bodyAll_.size()) {
				// Folded branches changed the order of the blocks, and the bodies between the two belong to others:
				// the merged body moves to the end, where it can grow.
				const uint32_t at = static_cast<uint32_t>(bodyAll_.size());
				moveBody(at, to.bodyBegin, to.bodyEnd);
				to.bodyEnd = at + (to.bodyEnd - to.bodyBegin);
				to.bodyBegin = at;
			}
			--to.bodyEnd; // the jump
			moveBody(to.bodyEnd, begin, bodyEnd);
			to.bodyEnd += bodyEnd - begin;
			++stats().mergedBlocks;
		} else {
			emitOrder_[kept++] = b;
			holder = b;
		}
		previous = b;
		sourceEnd = bodyEnd;
	}
	emitOrder_.resize(kept);
}

template <bool Extensions>
void FunctionConverter::emit() {
	Builder builder(out());
	builder.setTrackUses(false); // nobody asks for the use counts here
	emitOrder_.clear();
	if (graphChanged_) {
		// Folded branches and dropped blocks changed the graph: a block that the static graph put into a loop may no
		// longer reach its latch and must leave the loop's range. The layout is computed again on the live edges.
		// (Without them the live edges are the static ones, and so is the layout.)
		liveSucc_.start.assign(n_ + 2, 0);
		livePred_.start.assign(n_ + 2, 0);
		for (const auto& edge : dynEdges_) {
			++liveSucc_.start[edge.from + 2];
			++livePred_.start[edge.to + 2];
		}
		for (uint32_t b = 0; b < n_; ++b) {
			liveSucc_.start[b + 2] += liveSucc_.start[b + 1];
			livePred_.start[b + 2] += livePred_.start[b + 1];
		}
		liveSucc_.items.resize(dynEdges_.size());
		livePred_.items.resize(dynEdges_.size());
		for (const auto& edge : dynEdges_) {
			liveSucc_.items[liveSucc_.start[edge.from + 1]++] = edge.to;
			livePred_.items[livePred_.start[edge.to + 1]++] = edge.from;
		}
		liveSucc_.start.resize(n_ + 1);
		livePred_.start.resize(n_ + 1);
		liveCfg_.compute(n_, liveSucc_, livePred_);
		emitOrder_.assign(liveCfg_.layout.begin(), liveCfg_.layout.end());
	} else {
		for (auto b : cfg_.layout) {
			if (states_[b].visited) {
				emitOrder_.push_back(b);
			}
		}
	}
	if (optimize_) {
		mergeBlocks();
	}
	for (uint32_t i = 0; i < emitOrder_.size(); ++i) {
		layoutIndex_[emitOrder_[i]] = i;
		states_[emitOrder_[i]].emitted = true;
	}
	auto bodyOf = [&](uint32_t b) {
		return std::span<const uint32_t>(bodyAll_.data() + states_[b].bodyBegin,
		                                 states_[b].bodyEnd - states_[b].bodyBegin);
	};

	// ---- the refold sweep: phis that became trivial when their loop was sealed leave instructions behind that now
	// have constant or equal operands; a few sweeps over the emitted blocks fold them. Without a forwarded phi no
	// operand resolves to anything but what the instruction saw when it was made, so there is nothing to refold; and
	// an instruction whose operands still resolve to themselves simplifies to what it simplified to then.
	if (optimize_ && phisForwarded_ != 0) {
		for (uint32_t sweep = 0; sweep < MaxRefoldSweeps; ++sweep) {
			uint32_t changed = 0;
			for (auto b : emitOrder_) {
				for (auto t : bodyOf(b)) {
					auto& temp = temps_[t];
					if (fwd_[t] != NONE || temp.kind != Kind::Inst) {
						continue;
					}
					const auto* info = coreOpInfo(temp.inst.op);
					if constexpr (Extensions) {
						if (info == nullptr) {
							changed += refoldExtension(t);
							continue;
						}
					}
					if (!(info->flags & OpPure)) {
						continue;
					}
					Inst ni = temp.inst;
					if (info->a == OperandKind::Value || info->a == OperandKind::ValueOpt) {
						ni.a = resolve(ni.a);
					}
					if (info->b == OperandKind::Value) {
						ni.b = resolve(ni.b);
					}
					if (info->c == OperandKind::Value) {
						ni.c = resolve(ni.c);
					}
					if (ni.a == temp.inst.a && ni.b == temp.inst.b && ni.c == temp.inst.c) {
						continue;
					}
					if (Ref folded = simplify(ni); folded != NONE && folded != t) {
						fwd_[t] = folded;
						++changed;
						++stats().refoldedInsts;
					} else {
						temp.inst = ni;
					}
				}
			}
			++stats().refoldSweeps;
			if (changed == 0) {
				break;
			}
		}
	}

	// ---- the dead-value sweep (§3.3): mark from the roots, drop what is not reached --------------------------------
	marked_.assign(temps_.size(), 0);
	markWork_.clear();
	auto mark = [&](Ref r) {
		r = resolve(r);
		if (isTemp(r) && !marked_[r]) {
			marked_[r] = 1;
			markWork_.push_back(r);
		}
	};
	if (optimize_) {
		for (auto b : emitOrder_) {
			for (auto p = states_[b].phiHead; p != NONE; p = phiOf(p).nextInBlock) {
				if (temps_[p].kind == Kind::Param) {
					mark(p);
				}
			}
			for (auto t : bodyOf(b)) {
				const auto& inst = temps_[t].inst;
				const auto* info = coreOpInfo(inst.op);
				if constexpr (Extensions) {
					if (info == nullptr) {
						if (!isPureExtension(extensionInfo(inst.op))) {
							mark(t);
						}
						continue;
					}
				}
				const bool checkedDivision =
				    (inst.op == static_cast<uint16_t>(Op::Div) || inst.op == static_cast<uint16_t>(Op::Rem)) &&
				    (inst.flags & 2);
				if ((info->flags & (OpTerminator | OpEffect)) || checkedDivision) {
					mark(t);
				}
			}
		}
		if (countExceptions_) {
			// the exception handling of the calls and checked divisions that are emitted (they are effects, so never
			// dead); a separate walk, run only when the statistics ask for it
			uint32_t callSites = 0, mayUnwind = 0, withPad = 0, thunks = 0, importThunks = 0, checkedDivisions = 0;
			for (auto b : emitOrder_) {
				for (auto t : bodyOf(b)) {
					const auto& inst = temps_[t].inst;
					const bool checkedDivision =
					    (inst.op == static_cast<uint16_t>(Op::Div) || inst.op == static_cast<uint16_t>(Op::Rem)) &&
					    (inst.flags & 2);
					if (inst.op == static_cast<uint16_t>(Op::Call) ||
					    inst.op == static_cast<uint16_t>(Op::CallIndirect)) {
						const auto& call = calls_[temps_[t].aux];
						++callSites;
						if (call.unwind != NO_UNWIND) {
							++mayUnwind;
							withPad += call.usesPad;
							if (inst.op == static_cast<uint16_t>(Op::CallIndirect)) {
								++thunks;
							} else {
								const auto kind = static_cast<CalleeKind>(callees()[inst.a].kind);
								thunks += kind == CalleeKind::External || kind == CalleeKind::Intrinsic;
								importThunks += kind == CalleeKind::Imported;
							}
						}
					} else if (checkedDivision) {
						++checkedDivisions;
					}
				}
			}
			stats().callSites += callSites;
			stats().mayUnwindCallSites += mayUnwind;
			stats().cleanupCallSites += withPad;
			stats().captureThunks += thunks;
			stats().mlirThunks += importThunks;
			stats().checkedDivisions += checkedDivisions;
		}
		while (!markWork_.empty()) {
			auto x = markWork_.back();
			markWork_.pop_back();
			const auto& temp = temps_[x];
			if (temp.kind == Kind::Phi) {
				for (auto op : opsOf(x)) {
					mark(op);
				}
				continue;
			}
			if (temp.kind != Kind::Inst) {
				continue;
			}
			const auto* info = coreOpInfo(temp.inst.op);
			if constexpr (Extensions) {
				if (info == nullptr) {
					Inst copy = temp.inst;
					forEachExtensionRef(copy, payloadOf(temp).data(), mark);
					continue;
				}
			}
			if (info->a == OperandKind::Value || info->a == OperandKind::ValueOpt) {
				mark(temp.inst.a);
			}
			if (info->b == OperandKind::Value) {
				mark(temp.inst.b);
			}
			if (info->c == OperandKind::Value) {
				mark(temp.inst.c);
			}
			if (hasCallInfo(temp)) {
				const auto& call = calls_[temp.aux];
				for (uint32_t i = 0; i < call.listCount; ++i) {
					mark(words_[call.list + i]);
				}
				if (call.usesPad) {
					for (const auto& entry : pads_[call.unwind].entries) {
						mark(entry.second);
					}
				}
			}
		}
	} else {
		std::fill(marked_.begin(), marked_.end(), 1);
	}

	// the ids of the live phis and instructions
	finalId_.assign(temps_.size(), NONE);
	uint32_t next = 0;
	for (auto b : emitOrder_) {
		uint32_t live = 0;
		for (auto phi = states_[b].phiHead; phi != NONE; phi = phiOf(phi).nextInBlock) {
			if (fwd_[phi] != NONE) {
				continue;
			}
			if (!marked_[phi]) {
				++stats().deadValues;
				continue;
			}
			++live;
			finalId_[phi] = next++;
		}
		states_[b].finalPhis = live;
		for (auto t : bodyOf(b)) {
			if (!marked_[t]) {
				++stats().deadValues;
				continue;
			}
			finalId_[t] = next++;
		}
	}
	const uint32_t blockCount = static_cast<uint32_t>(emitOrder_.size());

	// landing pads are numbered by their first use among the instructions that are emitted
	padBlock_.assign(pads_.size(), NONE);
	padOrder_.clear();
	auto padOf = [&](uint32_t pad) {
		if (padBlock_[pad] == NONE) {
			padBlock_[pad] = blockCount + static_cast<uint32_t>(padOrder_.size());
			padOrder_.push_back(pad);
		}
		return padBlock_[pad];
	};

	// every instruction but those of the landing pads, and the argument lists of calls and branches
	builder.reserve(next, words_.size() + 4 * static_cast<size_t>(blockCount));
	auto signature = rec_->signature;
	builder.beginFunction(rec_->nameId, signature, static_cast<Visibility>(rec_->visibility), Level::SSA, rec_->attrs);
	for (const auto& a : pre().functionAllocas(f_)) {
		builder.addAlloca(a.size, a.align);
	}
	// Debug data (D14): the region of an instruction is that of the pre-SSA block it was emitted from. The sections are
	// parallel to `insts`, so they grow with every block; a function that is not in a region keeps NONE.
	const bool debug = pre().hasDebugData();
	auto& debugRegions = out().debugInstRegions;
	const auto regionOfBlock = [&](uint32_t b) {
		return blocks_[b].count == 0 ? NONE : pre().regionOf(f_, pre().extra[blocks_[b].first]);
	};
	// an instruction is in the region its pre-SSA instruction was recorded in; a block parameter, in that of its block
	const auto setRegion = [&](uint32_t region) {
		debugRegions.resize(out().insts.size(), region);
	};
	// likewise its location; a block parameter has none
	const bool locations = !pre().debugInstLocations.empty();
	auto& debugLocations = out().debugInstLocations;
	for (uint32_t li = 0; li < emitOrder_.size(); ++li) {
		const auto b = emitOrder_[li];
		builder.beginBlock(static_cast<uint16_t>(states_[b].finalPhis), 0);
		++stats().blocks;
		uint32_t position = 0;
		for (auto phi = states_[b].phiHead; phi != NONE; phi = phiOf(phi).nextInBlock) {
			if (fwd_[phi] != NONE || !marked_[phi]) {
				continue;
			}
			Ref id = builder.emit(Op::BlockArg, temps_[phi].type, 0, position++);
			assert(id == finalId_[phi]);
			(void) id;
			if (debug) {
				setRegion(regionOfBlock(b));
			}
			if (temps_[phi].kind == Kind::Phi) {
				++stats().phis;
			}
		}
		const auto body = bodyOf(b);
		for (size_t position_ = 0; position_ < body.size(); ++position_) {
			const auto t = body[position_];
			if (!marked_[t]) {
				continue;
			}
			auto& temp = temps_[t];
			Inst inst = temp.inst;
			const auto op = static_cast<Op>(inst.op);
			const auto* info = coreOpInfo(inst.op);
			if (Extensions && info == nullptr) {
				const auto payload = payloadOf(temp);
				list_.assign(payload.begin(), payload.end());
				forEachExtensionRef(inst, list_.data(), [&](uint32_t& r) { r = finalRef(r); });
				if (!payload.empty()) {
					inst.c = out().addExtra(list_);
				}
			} else {
				if (info->a == OperandKind::Value || info->a == OperandKind::ValueOpt) {
					inst.a = finalRef(inst.a);
				}
				if (info->b == OperandKind::Value) {
					inst.b = finalRef(inst.b);
				}
				if (info->c == OperandKind::Value) {
					inst.c = finalRef(inst.c);
				}
			}
			auto unwindWord = [&](const Temp& tmp) {
				const auto& call = calls_[tmp.aux];
				return call.usesPad ? padOf(call.unwind) : call.unwind;
			};
			switch (op) {
			case Op::Div:
			case Op::Rem:
				if (inst.flags & 2) {
					inst.c = unwindWord(temp);
				}
				break;
			case Op::Call:
			case Op::CallIndirect: {
				const auto& call = calls_[temp.aux];
				list_.clear();
				list_.push_back(call.listCount);
				for (uint32_t i = 0; i < call.listCount; ++i) {
					list_.push_back(finalRef(words_[call.list + i]));
				}
				list_.push_back(unwindWord(temp));
				appendWords(list_, words_.data() + call.tail, call.tailCount);
				inst.c = out().addExtra(list_);
				break;
			}
			case Op::Br: {
				auto target = layoutIndex_[inst.a];
				list_.clear();
				appendBranchArgs(temp.aux);
				inst.a = target;
				inst.c = out().addExtra(list_);
				break;
			}
			case Op::CondBr: {
				auto probability = inst.c;
				list_.clear();
				list_.push_back(probability);
				appendBranchArgs(temp.aux); // [prob, trueArgc, trueArgs...]
				list_.push_back(layoutIndex_[dynEdges_[temp.aux + 1].to]);
				appendBranchArgs(temp.aux + 1);
				inst.b = layoutIndex_[inst.b];
				inst.c = out().addExtra(list_);
				break;
			}
			default:
				break;
			}
			Ref id = builder.emit(inst);
			assert(id == finalId_[t]);
			(void) id;
			++stats().instructions;
			if (debug) {
				const auto source = bodySrc_[states_[b].bodyBegin + position_];
				setRegion(pre().regionOf(f_, source));
				if (locations) {
					debugLocations.resize(out().insts.size() - 1, NONE);
					debugLocations.push_back(pre().locationOf(f_, source));
				}
			}
		}
		if (debug) {
			setRegion(regionOfBlock(b));
		}
	}
	// landing pads, in the order of their first reference
	for (auto padIndex : padOrder_) {
		const auto& pad = pads_[padIndex];
		builder.beginBlock(0, BLOCK_LANDING_PAD);
		++stats().blocks;
		++stats().landingPads;
		for (const auto& [callee, address] : pad.entries) {
			uint32_t list[] = {1, finalRef(address), NO_UNWIND, NONE};
			builder.emit(Op::Call, TypeId::Void, 0, callee, 0, out().addExtra(list));
			++stats().instructions;
		}
		builder.emit(Op::Resume, TypeId::Void, 0);
		++stats().instructions;
	}
	builder.endFunction();
	if (debug) {
		debugRegions.resize(out().insts.size(), NONE);
		out().debugInstLocations.resize(out().insts.size(), NONE);
	}
	++stats().functions;
}

void FunctionConverter::reset(uint32_t function) {
	f_ = function;
	rec_ = &(*functions_)[function];
	insts_ = pre().functionInsts(function);
	blocks_ = pre().functionBlocks(function);
	foldBranches_ = false;
	graphChanged_ = false;
	irreducibleHere_ = 0;
	phisForwarded_ = 0;
	nextEpoch_ = 1;
	writes_ = 0;
	nextWrite_ = 0;
	emitOrder_.clear();
	temps_.clear();
	fwd_.clear();
	phiInfo_.clear();
	phiUsers_.clear();
	calls_.clear();
	words_.clear();
	bodyAll_.clear();
	bodySrc_.clear();
	pads_.clear();
	padIndex_.clear();
	dynEdges_.clear();
	edgeSlot_.clear();
	frames_.clear();
	chainWords_.clear();
	currentDef_.reset(rec_->blockCount);
	availEntries_.clear();
	availHead_.assign(std::bit_ceil(std::max<size_t>(insts_.size() / 2, 16)), NONE);
}

void FunctionConverter::run(uint32_t function) {
	reset(function);
	hasExtensions_ = false;
	analyze();
	buildCfg();
	orderBlocks();

	states_.assign(n_, BlockState {});
	incomingEdges_.assign(preds_.items.size(), 0);
	for (auto b : cfg_.rpo.blocks) {
		for (auto to : succ_[b]) {
			++states_[to].pending;
		}
	}

	// the parameters are variables of the entry block like any other
	const auto ids = blockIds(0);
	for (auto id : ids) {
		const auto& inst = insts_[id];
		if (inst.op != static_cast<uint16_t>(Op::BlockArg)) {
			break;
		}
		auto t = newTemp(Kind::Param, static_cast<TypeId>(inst.type), 0);
		linkPhi(0, t);
		if (isVariable_[id]) {
			setDef(id, 0, t);
		} else {
			valueOf_[id] = t;
		}
	}
	states_[0].sealed = true;

	foldBranches_ = optimize_ && irreducibleHere_ == 0;
	for (auto b : cfg_.layout) {
		if (foldBranches_ && b != 0 && states_[b].incomingCount == 0) {
			// no live edge enters the block: it is never emitted, and its successors no longer wait for it
			++stats().deadBlocks;
			graphChanged_ = true;
			for (auto to : succ_[b]) {
				if (--states_[to].pending == 0) {
					seal(to);
				}
			}
			continue;
		}
		enterBlockForCse(b);
		states_[b].visited = true;
		position_ = layoutIndex_[b];
		convertBlock(b);
		states_[b].writesAtEnd = writes_;
	}
	for (auto b : cfg_.layout) {
		if (states_[b].visited && !states_[b].sealed) {
			fail(f_, "block ^b" + std::to_string(b) + " was never sealed");
		}
	}
	hasExtensions_ ? emit<true>() : emit<false>();
}

/// `owned` is `preSSA` if its tables may be taken, else null.
Module convertModule(const Module& preSSA, Module* owned, const ConversionOptions& options,
                     ConversionStatistics* statistics) {
	ConversionStatistics local;
	auto& stats = statistics != nullptr ? *statistics : local;
	stats = {};

	// the attribute pre-pass runs over all bodies before any function is converted (03 §3.5); it stores its bits in
	// copies of the function and callee tables, so that the input is not copied as a whole
	auto functions = preSSA.functions;
	auto callees = preSSA.callees;
	if (options.inferAttributes && options.optimize) {
		auto inferred = inferAttributes(preSSA, functions, callees);
		stats.inferredFunctions = inferred.functions;
		stats.cyclicFunctions = inferred.cyclic;
		stats.inferredNoUnwind = inferred.noUnwind;
		stats.inferredWillReturn = inferred.willReturn;
		stats.declaredFunctions = inferred.declared;
	}
	// the result shares the tables of the input and writes the bodies anew
	Module out = owned != nullptr ? owned->takeTables() : preSSA.copyTables();
	// the per-instruction debug sections are parallel to the pre-SSA instructions: the conversion writes its own
	out.debugInstRegions.clear();
	out.debugInstLocations.clear();
	out.callees = std::move(callees);
	// the signatures keep their parameter types in `extra`; the instruction lists of the pre-SSA functions do not
	// come along
	for (auto& sig : out.signatures) {
		const auto words = std::span<const uint32_t>(preSSA.extra.data() + sig.paramTypes, sig.paramCount);
		sig.paramTypes = out.addExtra(words);
	}
	// the tables of the converter are reused by the next conversion of this thread, unless a big function made them big
	static thread_local FunctionConverter converter;
	constexpr size_t RetainedBytesLimit = size_t(8) << 20;
	converter.bind(preSSA, functions, out.callees, out, stats, options.optimize, options.countExceptionHandling,
	               options.useExtensionTraits);
	try {
		for (uint32_t f = 0; f < preSSA.functions.size(); ++f) {
			if (preSSA.functions[f].level != static_cast<uint8_t>(Level::PreSSA)) {
				throw std::runtime_error("conversion of function #" + std::to_string(f) +
				                         ": it is not a pre-SSA function");
			}
			converter.run(f);
		}
	} catch (...) {
		converter.release();
		throw;
	}
	if (converter.retainedBytes() > RetainedBytesLimit) {
		converter.release();
	}
	out.rebuildIndexes();
	return out;
}

} // namespace

Module convert(const Module& preSSA, const ConversionOptions& options, ConversionStatistics* statistics) {
	return convertModule(preSSA, nullptr, options, statistics);
}

Module convert(Module&& preSSA, const ConversionOptions& options, ConversionStatistics* statistics) {
	// the debug sections of the input are read while the ones of the result are written
	return convertModule(preSSA, preSSA.hasDebugData() ? nullptr : &preSSA, options, statistics);
}

} // namespace nautilus::conversion
