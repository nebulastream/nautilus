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
	/// The header of the innermost loop that @p b is in, or NONE. (Loops with different headers are nested or apart,
	/// so the innermost is the smallest.) A walk over the loops: for the few blocks that ask.
	uint32_t innermostLoop(uint32_t b) const {
		uint32_t innermost = NONE;
		for (const auto h : headers) {
			if (innermost != NONE && loopSize(h) >= loopSize(innermost)) {
				continue;
			}
			const auto begin = body.begin() + bodyBegin[h], end = body.begin() + bodyEnd[h];
			if (h == b || std::find(begin, end, b) != end) {
				innermost = h;
			}
		}
		return innermost;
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
	/// What `loop.attributes` instructions said, with the block each is in (13 §4.3.1). `emit` gives it to the headers.
	struct LoopNote {
		uint32_t block, attributes;
	};
	std::vector<LoopNote> loopNotes_;
	std::vector<uint32_t> loopSaid_; // by block: what the notes say of the loop it heads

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
	       emitOrder_.capacity() * 4 + loopNotes_.capacity() * sizeof(LoopNote) + loopSaid_.capacity() * 4 +
	       isVariable_.capacity() + succ_.capacityBytes() + preds_.capacityBytes() + cfg_.capacityBytes() +
	       liveCfg_.capacityBytes() + currentDef_.capacityBytes() + lastDef_.capacity() * sizeof(Definition) +
	       layoutIndex_.capacity() * 4 + (definitionStart_.capacity() + definitions_.capacity()) * 4 +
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

#include "ConversionCfg.inc.hpp"
#include "ConversionEmission.inc.hpp"
#include "ConversionInstructions.inc.hpp"
#include "ConversionSsa.inc.hpp"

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
	loopNotes_.clear();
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
	currentDef_.reset(size_t(rec_->blockCount) * 4);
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
