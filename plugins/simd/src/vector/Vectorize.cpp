#include "nautilus/passes/Cfg.hpp"
#include "vector/InstEmitter.hpp"
#include "vector/Table.hpp"
#include "vector/VectorPasses.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <tuple>

// The loop vectorizer (docs/plans/nautilus-0.4/03-conversion-and-passes.md §5). It recognises a counted loop over the
// rows of columns and puts a loop over vectors of rows in front of it:
//
//   preheader:  rows = max(n - start, 0) rounded down to whole vectors; none: original loop
//   checks:     what the loop computes once per run; ranges that are written overlap others: original loop
//   vector loop: one step per W rows; the branches of the body are masks
//   exit:       vector states to scalars
//   original loop, from the first row the vector loop has not done
//
// Every value of the body is one of a few forms (`Val`): the same for all rows, linear in the row number (what makes an
// address a column), one value per lane, or a state that the rows update. A loop with anything else is left alone, and
// the reason is a note of the pass. The results are those of the original loop, bit by bit: float sums add their rows
// in order (a row that does not pass adds -0.0, which changes no sum), and an append writes only the rows it keeps.
//
// Stores are made after all loads of a step. That keeps the order of every pair of accesses to the same byte: ranges
// that are written are checked against all others ahead of the loop, and a gather, whose addresses are known only in
// the step, is checked against what the step writes; if it reads any of that, the original loop takes over at this row.

namespace nautilus::simd {

using namespace nautilus::passes;

using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;
using simd::Reduction;
using simd::VOp;

namespace {

/// Loops that are larger, or that need more range checks, are left alone.
constexpr size_t MAX_LOOP_INSTS = 1024, MAX_CHECKS = 64;
/// The number of rows times the bytes from one to the next must not overflow in the overlap checks.
constexpr int64_t MAX_STRIDE = 1 << 20;
/// One `state = state op value` of a row, for the rows of `mask` (NONE: all).
struct Update {
	uint32_t id = 0;
	Ref mask = NONE;
	Ref value = NONE;
	bool uniform = false; ///< `value` is a scalar that all rows add
	bool extreme = false; ///< minimum or maximum, else a sum
	Reduction reduction = Reduction::Add;
};

struct Val {
	enum Kind : uint8_t {
		Bad,
		Uniform, ///< the scalar `ref`
		Linear,  ///< base + row * perRow + state * perState + the sum of `lanes`
		Lane,    ///< the vector or mask `ref`
		State,   ///< the state after `updates`
		Compare, ///< the bool `ref predicate state`: a step towards a minimum or maximum
	};
	Kind kind = Bad;
	TypeId type = TypeId::Void; ///< the scalar type of the value
	Ref ref = NONE;
	Ref base = NONE;
	int64_t perRow = 0, perState = 0;
	std::vector<Ref> lanes {};
	uint32_t state = 0;
	uint8_t predicate = 0;
	std::vector<Update> updates {};
};

/// A range of memory that the loop reads or writes: [base + state * perState, + rows * |perRow|).
struct Range {
	Ref base = NONE;
	int64_t perRow = 0;
	uint32_t size = 0;
	int64_t perState = 0;
	uint32_t state = 0;
	bool behindStore = false; ///< a load that a row does behind a store
};

/// The address of an access that is not a column: equal keys are equal addresses in every row.
using AddressKey = std::tuple<Ref, int64_t, std::vector<Ref>>;

/// An instruction in one of the pieces of code that are put together.
struct CodeKey {
	const void* where = nullptr;
	uint32_t a = 0, b = 0, c = 0;
	uint16_t op = 0;
	uint8_t type = 0, flags = 0;
	friend bool operator==(const CodeKey&, const CodeKey&) = default;
};
uint64_t tableHash(const CodeKey& key) {
	uint64_t h =
	    reinterpret_cast<uintptr_t>(key.where) ^ (uint64_t(key.op) << 48 | uint64_t(key.type) << 40 | key.flags);
	h = (h ^ (uint64_t(key.a) << 32 | key.b)) * uint64_t(0x9E3779B97F4A7C15);
	h = (h ^ h >> 32 ^ key.c) * uint64_t(0x9E3779B97F4A7C15);
	return h;
}

/// `op` of two masks.
struct MaskParts {
	VOp op = VOp::BAnd;
	Ref a = NONE, b = NONE;
};

/// What the vectorizer remembers of a loop. One of them serves all loops of a function.
struct Memory {
	Table<CodeKey, Ref> known; ///< the instructions made so far
	Table<Ref, Val> values;
	Table<Ref, MaskParts> maskParts;              ///< the masks that maskAnd and maskOr have made
	Table<std::pair<Ref, Ref>, bool> within;      ///< the answers of within()
	Table<Ref, double> chance;                    ///< how likely a row is in a mask, where the branch says it
	Table<Ref, Ref> oneIf;                        ///< an integer vector that is 1 where the mask is set, else 0
	Table<Ref, std::pair<Ref, Ref>> valueIf;      ///< a float vector that is a value where the mask is set, else +0
	Table<Ref, std::pair<Ref, uint8_t>> extended; ///< an integer vector, what it is the extension of, and how
	Table<Ref, AddressKey> gathered;              ///< a gathered vector and where it comes from
	Table<Ref, std::pair<Ref, Ref>> sums;         ///< a vector and the two it is the sum of
	std::vector<uint32_t> used;                   ///< by uid: the round in which it was found to be used
	uint32_t round = 0;

	void clear() {
		known.clear();
		values.clear();
		maskParts.clear();
		within.clear();
		chance.clear();
		oneIf.clear();
		valueIf.clear();
		extended.clear();
		gathered.clear();
		sums.clear();
	}
};

struct Found {
	bool skip = false, filter = false, append = false, gather = false, column = false, orderedSum = false,
	     filteredSum = false, groups = false, calls = false,
	     laneByLane = false; ///< masked accesses, packed stores, gathers and ordered sums
	size_t checks = 0;
};

class LoopVectorizer {
public:
	LoopVectorizer(MutableFunction& fn, const nir::Module& m, InstEmitter& e, const VectorizeConfig& config,
	               const Cfg& cfg, const LoopNest& nest, uint32_t loop, uint32_t preheader,
	               const std::vector<uint32_t>& blockIndex, Memory& memory)
	    : fn_(fn), m_(m), e_(e), config_(config), cfg_(cfg), nest_(nest), loopIndex_(loop), loop_(nest.loops[loop]),
	      index_(blockIndex), memory_(memory), header_(fn.blocks[loop_.header]), preheader_(index_[preheader]),
	      arguments_(header_.argCount()), order_(loop_.body.begin(), loop_.body.end()) {
		std::sort(order_.begin(), order_.end(),
		          [&](uint32_t a, uint32_t b) { return cfg_.rpoNumber[a] < cfg_.rpoNumber[b]; });
	}

	/// Appends the blocks of the vector loop to `made`; false with the reasons if the loop is left alone.
	bool run(std::vector<MBlock>& made) {
		if (!findCounter() || !supported()) {
			return false;
		}
		// A round needs to know the widest value of a row, whether it adds floats in order and which ranges are written
		// while a lookup reads. The types of the loop say it nearly always, so one round does; the round itself tells
		// if they did not, and is done again.
		uint32_t widest = 0;
		bool ordered = false;
		guess(widest, ordered);
		for (uint32_t round = 0;; ++round) {
			if (round == 8) {
				bad("no number of rows per step fits"); // (not reached: every round knows more)
				return false;
			}
			lanesPerStep_ = lanesFor(widest, ordered);
			if (!recognize()) {
				return false;
			}
			const size_t windows = config_.noOverlap || !found_.gather ? 0 : stores_.size();
			if (tooWide_) {
				widest = widest_; // (more than before: this ends)
				continue;
			}
			if (lanesPerStep_ == lanesFor(widest_, found_.orderedSum) && windows_ == windows) {
				break;
			}
			widest = widest_;
			ordered = found_.orderedSum;
			windows_ = windows;
		}
		if (!judge()) {
			return false;
		}
		build(made);
		return true;
	}

	[[nodiscard]] const std::set<std::string>& reasons() const {
		return reasons_;
	}
	[[nodiscard]] std::string summary() const {
		std::string s = std::to_string(lanesPerStep_) + " rows per step";
		const auto add = [&](bool yes, const char* what) {
			s += yes ? std::string(", ") + what : "";
		};
		add(found_.filter, "filter");
		add(found_.append, "append");
		add(found_.gather, "gather");
		add(found_.groups, "group update");
		add(found_.orderedSum, "ordered float sum");
		add(found_.calls, "calls per row");
		if (found_.checks != 0) {
			s += ", " + std::to_string(found_.checks) + " overlap checks";
		}
		if (windows_ != 0) {
			s += ", conflict checks";
		}
		add(found_.skip, "skips steps without a row");
		return s;
	}

private:
	MutableFunction& fn_;
	const nir::Module& m_;
	InstEmitter& e_;
	const VectorizeConfig& config_;
	const Cfg& cfg_;
	const LoopNest& nest_;
	const uint32_t loopIndex_;
	const Loop& loop_;
	const std::vector<uint32_t>& index_;
	Memory& memory_;
	const MBlock& header_;
	uint32_t preheader_;
	const uint32_t arguments_;                                      ///< of the header; MBlock::argCount counts them
	mutable std::vector<std::pair<Ref, const MInst*>> definitions_; ///< of the loop, by uid; made when first asked
	/// The blocks of the loop in reverse post-order: a round walks these, not the function, which may have thousands
	/// of loops.
	std::vector<uint32_t> order_;

	std::set<std::string> reasons_;
	Found found_;

	// the counter: header argument `counter_` runs from `start_` while it is less than `bound_`
	uint32_t counter_ = NONE;
	Ref bound_ = NONE, start_ = NONE;
	bool unsignedCounter_ = false, bodyOnTrue_ = true;
	uint32_t compare_ = NONE; ///< the compare of the header

	uint32_t lanesPerStep_ = 0, widest_ = 0, narrowest_ = 0;
	bool tooWide_ = false; ///< a value of the round is wider than a lane may be
	size_t windows_ = 0;

	// the code of one round
	std::vector<MInst> once_, splats_, windowCode_, body_, writes_;
	MBlock head_;
	Ref row_ = NONE;
	std::vector<Ref> state_; ///< per header argument: the argument of the vector loop
	std::map<uint32_t, int64_t> induction_;
	std::vector<Range> loads_, stores_;
	std::vector<std::pair<size_t, Ref>> appendMask_; ///< per append: its store range, and its mask
	std::vector<Ref> window_;                        ///< per store range: where the step writes, as an integer
	struct GroupUpdate {
		AddressKey key;
		TypeId type;
		bool adds; ///< integers, in any order
	};
	std::vector<GroupUpdate> updated_;
	std::set<Ref> lateLoads_; ///< the loads in `once_` that a row does behind a store
	std::vector<Val> next_;
	Ref conflict_ = NONE;
	size_t headerOnce_ = 0; ///< how much of `once_` the header computes, which runs before any row
	Ref boundRef_ = NONE;
	uint32_t updateIds_ = 0;

	Val bad(const std::string& why) {
		reasons_.insert(why);
		return {};
	}

	// ---- the loop ------------------------------------------------------------------------------------------------

	const MInst* definition(Ref r) const {
		if (!nir::isValueRef(r)) {
			return nullptr;
		}
		// asked once per value the loop carries, so the body is not searched each time
		if (definitions_.empty()) {
			for (const uint32_t b : loop_.body) {
				for (const auto& mi : fn_.blocks[b].insts) {
					definitions_.emplace_back(mi.uid, &mi);
				}
			}
			std::sort(definitions_.begin(), definitions_.end());
		}
		const auto at =
		    std::lower_bound(definitions_.begin(), definitions_.end(), std::pair<Ref, const MInst*> {r, nullptr});
		return at != definitions_.end() && at->first == r ? at->second : nullptr;
	}

	Ref initial(uint32_t k) const {
		return fn_.blocks[preheader_].terminator().list[1 + k];
	}
	Ref onBackEdge(uint32_t k) const {
		return fn_.blocks[loop_.latches[0]].terminator().list[1 + k];
	}

	bool findCounter() {
		const auto& t = header_.terminator();
		const char* const notCounted = "not a counted loop";
		if (loop_.latches.size() != 1 || static_cast<Op>(t.inst.op) != Op::CondBr ||
		    static_cast<Op>(fn_.blocks[loop_.latches[0]].terminator().inst.op) != Op::Br) {
			reasons_.insert(notCounted);
			return false;
		}
		const uint32_t no = index_[nir::condBrList(t.list).falseBlock()], yes = index_[t.inst.b];
		if (inBody(yes) == inBody(no)) {
			reasons_.insert(notCounted);
			return false;
		}
		for (const uint32_t b : loop_.body) {
			for (const uint32_t s : cfg_.succs[b]) {
				if (!inBody(s) && b != loop_.header) {
					reasons_.insert("leaves the loop early");
					return false;
				}
			}
		}
		bodyOnTrue_ = inBody(yes);
		const MInst* cmp = definition(t.inst.a);
		if (cmp == nullptr || static_cast<Op>(cmp->inst.op) != Op::Cmp || cmp->inst.a == NONE) {
			reasons_.insert(notCounted);
			return false;
		}
		compare_ = cmp->uid;
		// the predicate under which the body runs, with the counter on the left
		constexpr std::array<uint8_t, 6> NEGATED {1, 0, 5, 4, 3, 2}, SWAPPED {0, 1, 4, 5, 2, 3};
		uint8_t predicate = nir::cmpPredicate(cmp->inst.flags);
		if (!bodyOnTrue_) {
			predicate = NEGATED[predicate];
		}
		for (const bool swapped : {false, true}) {
			const Ref counter = swapped ? cmp->inst.b : cmp->inst.a, bound = swapped ? cmp->inst.a : cmp->inst.b;
			const uint8_t p = swapped ? SWAPPED[predicate] : predicate;
			for (uint32_t k = 0; k < arguments_; ++k) {
				const auto type = static_cast<TypeId>(header_.insts[k].inst.type);
				int64_t step = 0;
				if (header_.insts[k].uid != counter || (type != TypeId::I64 && type != TypeId::I32) ||
				    (p != 2 && p != 1) || !advances(k, step) || step != 1) {
					continue;
				}
				counter_ = k;
				bound_ = bound;
				start_ = initial(k);
				unsignedCounter_ = nir::cmpIsUnsigned(cmp->inst.flags) || p == 1;
				return true;
			}
		}
		reasons_.insert(notCounted);
		return false;
	}

	/// Whether every round adds the constant `step` to header argument `k`.
	bool advances(uint32_t k, int64_t& step) const {
		const MInst* next = definition(onBackEdge(k));
		if (next == nullptr || static_cast<Op>(next->inst.op) != Op::Add ||
		    nir::isFloat(static_cast<TypeId>(next->inst.type))) {
			return false;
		}
		const Ref phi = header_.insts[k].uid;
		const Ref by = next->inst.a == phi ? next->inst.b : next->inst.b == phi ? next->inst.a : NONE;
		const auto c = by == NONE ? std::nullopt : e_.constOf(by);
		if (!c) {
			return false;
		}
		step = nir::semantics::sext(*c, e_.typeOf(by));
		// (also on every path: the definition dominates the latch)
		return true;
	}

	bool supported() {
		size_t count = 0;
		for (const uint32_t b : loop_.body) {
			count += fn_.blocks[b].insts.size();
		}
		if (count > MAX_LOOP_INSTS) {
			reasons_.insert("the loop is too large");
		}
		return reasons_.empty();
	}

	/// The rows of a step whose widest value has `widest` bytes.
	[[nodiscard]] uint32_t lanesFor(uint32_t widest, bool orderedSum) const {
		// a float sum is added up value by value, which wider vectors do not speed up: with 64 bytes a sum of nearly
		// all rows took 1.7 times as long
		const uint32_t bytes = orderedSum ? std::min(config_.target.bytes, 32u) : config_.target.bytes;
		return std::min(bytes / std::max(widest, 4u), simd::MAX_LANES);
	}

	/// The widest value of a row and whether floats are summed, as the instructions show it.
	void guess(uint32_t& widest, bool& orderedSum) const {
		const Ref counter = header_.insts[counter_].uid;
		const auto see = [&](TypeId t) {
			widest = std::max(widest, t == TypeId::Bool ? 1 : nir::sizeOf(elemOf(t)));
		};
		for (const uint32_t b : loop_.body) {
			for (const auto& mi : fn_.blocks[b].insts) {
				const auto op = static_cast<Op>(mi.inst.op);
				if (op == Op::Load || (op == Op::Cast && mi.inst.a != counter)) {
					see(static_cast<TypeId>(mi.inst.type));
				} else if (op == Op::Store) {
					see(e_.typeOf(mi.inst.b));
				}
			}
		}
		for (uint32_t k = 0; k < arguments_; ++k) {
			orderedSum |= nir::isFloat(static_cast<TypeId>(header_.insts[k].inst.type));
		}
	}

	// ---- emission ------------------------------------------------------------------------------------------------

	/// Emits with `make` into `where`, reusing an equal instruction that is already there.
	template <class F>
	Ref in(std::vector<MInst>& where, F&& make) {
		auto* const before = e_.at;
		e_.at = &where;
		const size_t size = where.size();
		Ref r = make();
		if (where.size() == size + 1 && where.back().list.empty()) {
			const auto& i = where.back().inst;
			const auto [known, fresh] = memory_.known.add({&where, i.a, i.b, i.c, i.op, i.type, i.flags}, r);
			if (!fresh) {
				where.pop_back();
				r = *known;
			}
		}
		e_.at = before;
		return r;
	}
	template <class F>
	Ref once(F&& make) {
		return in(once_, make);
	}
	template <class F>
	Ref body(F&& make) {
		return in(body_, make);
	}

	static TypeId elemOf(TypeId t) {
		return t == TypeId::Ptr ? TypeId::I64 : t;
	}
	/// The vector type for values of `t`; a value that is wider than a lane ends the round.
	TypeId vectorOf(TypeId t) {
		const auto elem = elemOf(t);
		if (elem != TypeId::Bool) {
			widest_ = std::max(widest_, nir::sizeOf(elem));
			narrowest_ = std::min(narrowest_, nir::sizeOf(elem));
			tooWide_ |= widest_ * lanesPerStep_ > config_.target.bytes;
		}
		return simd::typeOf(elem, lanesPerStep_);
	}
	TypeId maskType() const {
		return simd::maskOf(lanesPerStep_);
	}
	Ref asInt(Ref r) {
		return e_.typeOf(r) != TypeId::Ptr ? r : once([&] { return e_.op(Op::Cast, TypeId::I64, r, 0, 0, 10); });
	}
	Ref asPtr(Ref r) {
		return e_.typeOf(r) == TypeId::Ptr ? r : once([&] { return e_.op(Op::Cast, TypeId::Ptr, r, 0, 0, 11); });
	}
	Ref splat(Ref scalar) {
		if (e_.typeOf(scalar) == TypeId::Ptr) {
			scalar = asInt(scalar);
		}
		const auto type = vectorOf(e_.typeOf(scalar));
		return in(splats_, [&] { return e_.vop(VOp::Splat, type, scalar); });
	}
	Ref splat(TypeId t, uint64_t bits) {
		return splat(e_.constant(elemOf(t), bits));
	}
	Ref everyRow() {
		return splat(TypeId::Bool, 1);
	}
	Ref vector(VOp op, TypeId type, uint32_t a, uint32_t b = 0, uint32_t c = 0, uint8_t flags = 0) {
		return body([&] { return e_.vop(op, type, a, b, c, flags); });
	}
	Ref maskAnd(Ref a, Ref b) {
		if (a == NONE || (b != NONE && within(b, a))) {
			return b;
		}
		if (b == NONE || within(a, b)) {
			return a;
		}
		const Ref m = vector(VOp::BAnd, maskType(), a, b);
		memory_.maskParts.set(m, {VOp::BAnd, a, b});
		return m;
	}
	Ref maskOr(Ref a, Ref b) {
		if (a == NONE || b == NONE) {
			return NONE;
		}
		if (within(a, b)) {
			return b;
		}
		if (within(b, a)) {
			return a;
		}
		const Ref m = vector(VOp::BOr, maskType(), a, b);
		memory_.maskParts.set(m, {VOp::BOr, a, b});
		return m;
	}
	/// Whether the way the masks were made shows that every row of `a` is one of `b`. An update under a few filters
	/// passes a join per filter, and most of what the joins would do to its mask is nothing.
	bool within(Ref a, Ref b) {
		if (a == b) {
			return true;
		}
		if (const auto [known, fresh] = memory_.within.add({a, b}, false); !fresh) {
			return *known;
		}
		bool is = false;
		if (const auto* parts = memory_.maskParts.find(b); parts != nullptr && parts->op == VOp::BOr) {
			is = within(a, parts->a) || within(a, parts->b);
		}
		if (const auto* parts = memory_.maskParts.find(a); !is && parts != nullptr) {
			const auto& [op, x, y] = *parts;
			is = op == VOp::BAnd ? within(x, b) || within(y, b) : within(x, b) && within(y, b);
		}
		memory_.within.set({a, b}, is);
		return is;
	}
	Ref maskNot(Ref a) {
		return vector(VOp::BNot, maskType(), a);
	}

	/// row * c as a scalar of the vector loop.
	Ref rowTimes(int64_t c) {
		return c == 0 ? e_.i64(0) : body([&] { return e_.mul(row_, e_.i64(c)); });
	}

	static Val uniform(Ref r, TypeId t) {
		Val v;
		v.kind = Val::Uniform;
		v.ref = r;
		v.type = t;
		return v;
	}
	static Val lane(Ref r, TypeId t) {
		Val v = uniform(r, t);
		v.kind = Val::Lane;
		return v;
	}
	/// `x` as a sum, the form of an address.
	Val linear(const Val& x) {
		if (x.kind == Val::Linear) {
			return x;
		}
		Val r;
		r.type = x.type;
		r.kind = Val::Linear;
		if (x.kind == Val::Uniform) {
			r.base = x.ref;
		} else if (x.kind == Val::Lane && elemOf(x.type) == TypeId::I64) {
			r.lanes = {x.ref};
		} else if (x.kind == Val::State && x.updates.empty() && elemOf(x.type) == TypeId::I64) {
			r.perState = 1;
			r.state = x.state;
		} else {
			r.kind = Val::Bad;
		}
		return r;
	}

	/// The part of a linear value that is a scalar in a step: its value in the first lane without `lanes`.
	Ref scalarPart(const Val& x) {
		Ref s = rowTimes(x.perRow);
		if (x.base != NONE) {
			const Ref base = asInt(x.base);
			s = body([&] { return e_.add(base, s); });
		}
		return s;
	}

	/// The vector (or mask) of `x`.
	Ref vectorFor(const Val& x) {
		switch (x.kind) {
		case Val::Uniform:
			return splat(x.ref);
		case Val::Lane:
			return x.ref;
		case Val::Linear: {
			if (x.perState != 0) {
				break;
			}
			Ref v = NONE;
			if (x.perRow != 0) {
				Ref s = scalarPart(x);
				if (x.type == TypeId::I32) {
					s = body([&] { return e_.cast(s, TypeId::I32, 2); });
				}
				if (x.perRow != static_cast<int32_t>(x.perRow)) {
					bad("a stride of more than 2 GB");
					return NONE;
				}
				v = vector(VOp::Step, vectorOf(x.type), s, static_cast<uint32_t>(static_cast<int32_t>(x.perRow)));
			} else if (x.base != NONE) {
				v = splat(x.base);
			}
			for (const Ref l : x.lanes) {
				v = v == NONE ? l : vector(VOp::Add, vectorOf(TypeId::I64), v, l);
			}
			return v == NONE ? splat(x.type, 0) : v;
		}
		case Val::Bad:
			return NONE;
		default:
			break;
		}
		bad("a row reads a running state");
		return NONE;
	}

	// ---- one round -----------------------------------------------------------------------------------------------

	bool recognize() {
		for (auto* code : {&once_, &splats_, &windowCode_, &body_, &writes_}) {
			code->clear();
		}
		memory_.clear();
		induction_.clear();
		loads_.clear();
		stores_.clear();
		appendMask_.clear();
		narrowCursors_.clear();
		window_.clear();
		updated_.clear();
		lateLoads_.clear();
		next_.clear();
		found_ = {};
		conflict_ = NONE;
		widest_ = 0;
		narrowest_ = 8;
		tooWide_ = false;
		for (size_t i = 0; i < windows_; ++i) {
			window_.push_back(e_.reserve(TypeId::I64));
		}

		head_ = {};
		head_.uid = fn_.freshBlockUid();
		e_.at = &head_.insts;
		e_.location = e_.region = NONE;
		row_ = e_.blockArg(TypeId::I64);
		state_.assign(arguments_, NONE);
		for (uint32_t k = 0; k < arguments_; ++k) {
			const auto uid = header_.insts[k].uid;
			const auto type = static_cast<TypeId>(header_.insts[k].inst.type);
			Val v;
			v.type = type;
			int64_t step = 0;
			if (k == counter_) {
				v.kind = Val::Linear;
				v.perRow = 1;
				v.base = e_.isConst(start_, 0) ? NONE : once([&] {
					return type == TypeId::I64 ? start_ : e_.cast(start_, TypeId::I64, unsignedCounter_ ? 1 : 0);
				});
			} else if (elemOf(type) == TypeId::I64 && advances(k, step)) {
				v.kind = Val::Linear;
				v.perRow = step;
				v.base = initial(k);
				induction_[k] = step;
			} else {
				v.kind = Val::State;
				v.state = k;
				state_[k] = e_.blockArg(type);
			}
			memory_.values.set(uid, std::move(v));
		}
		walk();
		if (reasons_.empty() && !tooWide_) {
			finishStates();
		}
		if (tooWide_) {
			reasons_.clear(); // the round is done again
			return true;
		}
		if (reasons_.empty()) {
			removeDead();
		}
		return reasons_.empty();
	}

	Val valueOf(Ref r) const {
		const auto* known = nir::isValueRef(r) ? memory_.values.find(r) : nullptr;
		// what the loop does not define is the same for all rows
		return known != nullptr ? *known : uniform(r, e_.typeOf(r));
	}

	struct Edge {
		Ref mask;
		std::vector<Val> args;
	};

	using Edges = std::vector<std::vector<Edge>>; ///< into the blocks of the body, by their position in it
	/// Whether the block is in the loop. (There is no loop in it, so the innermost loop of its blocks is this one.)
	[[nodiscard]] bool inBody(uint32_t block) const {
		return nest_.loopOf[block] == loopIndex_;
	}
	[[nodiscard]] size_t inLoop(uint32_t block) const {
		return static_cast<size_t>(std::lower_bound(loop_.body.begin(), loop_.body.end(), block) - loop_.body.begin());
	}

	/// The blocks of the body in execution order, each under the mask of the rows that reach it.
	void walk() {
		struct Block {
			bool reached = false;
			Ref mask = NONE;
		};
		std::vector<Block> state(loop_.body.size());
		Edges edges(loop_.body.size());
		const uint32_t latch = loop_.latches[0];
		for (const uint32_t b : order_) {
			const auto& block = fn_.blocks[b];
			auto& here = state[inLoop(b)];
			if (b != loop_.header) {
				const auto& in = edges[inLoop(b)];
				if (in.empty()) {
					continue; // the arm of a minimum or maximum
				}
				const uint32_t above = cfg_.idom(b);
				const auto& dominator = state[inLoop(above)]; // (in the loop, as the header dominates)
				if (dominator.reached && postdominates(b, above, latch)) {
					here.mask = dominator.mask;
				} else {
					Ref m = in[0].mask;
					for (size_t i = 1; i < in.size(); ++i) {
						m = maskOr(m, in[i].mask);
					}
					here.mask = m;
				}
				for (uint32_t k = 0, count = block.argCount(); k < count; ++k) {
					memory_.values.set(block.insts[k].uid, merge(in, k));
				}
			}
			here.reached = true;
			for (const auto& mi : block.insts) {
				if (static_cast<Op>(mi.inst.op) == Op::BlockArg || &mi == &block.terminator()) {
					continue;
				}
				if (mi.uid == compare_) {
					boundRef_ = bound();
					// (its value is known in every row that runs)
					memory_.values.set(mi.uid, uniform(e_.constant(TypeId::Bool, bodyOnTrue_ ? 1 : 0), TypeId::Bool));
					continue;
				}
				e_.location = mi.location;
				e_.region = mi.region;
				row(mi, here.mask);
				if (!reasons_.empty() || tooWide_) {
					return;
				}
			}
			if (b == loop_.header) {
				headerOnce_ = once_.size();
			}
			leave(b, here.mask, edges);
			if (!reasons_.empty() || tooWide_) {
				return;
			}
		}
	}

	Ref bound() {
		const Val n = valueOf(bound_);
		if (n.kind != Val::Uniform) {
			bad("the number of rows changes in the loop");
			return NONE;
		}
		return n.ref;
	}

	/// The edges that leave block `b`.
	void leave(uint32_t b, Ref mask, Edges& edges) {
		for (const uint32_t to : cfg_.succs[b]) {
			if (inBody(to) && to != loop_.header && cfg_.rpoNumber[to] <= cfg_.rpoNumber[b]) {
				bad("a cycle with two entries");
				return;
			}
		}
		const auto& t = fn_.blocks[b].terminator();
		const auto args = [&](const WordList& list, size_t at, size_t count) {
			std::vector<Val> values;
			for (size_t k = 0; k < count; ++k) {
				values.push_back(valueOf(list[at + k]));
			}
			return values;
		};
		if (static_cast<Op>(t.inst.op) == Op::Br) {
			const uint32_t to = index_[t.inst.a];
			if (to == loop_.header) {
				next_ = args(t.list, 1, t.list[0]);
			} else {
				edges[inLoop(to)].push_back({mask, args(t.list, 1, t.list[0])});
			}
			return;
		}
		if (static_cast<Op>(t.inst.op) != Op::CondBr) {
			bad("leaves the function");
			return;
		}
		const uint32_t count = t.list[1], yes = index_[t.inst.b], no = index_[nir::condBrList(t.list).falseBlock()];
		const auto yesArgs = args(t.list, 2, count),
		           noArgs = args(t.list, 4 + count, nir::condBrList(t.list).falseArgc());
		if (b == loop_.header) {
			edges[inLoop(bodyOnTrue_ ? yes : no)].push_back({NONE, bodyOnTrue_ ? yesArgs : noArgs});
			return;
		}
		const Val condition = valueOf(t.inst.a);
		if (condition.kind == Val::Compare) {
			// `if (v < s) s = v`: both arms only choose what they pass on
			const auto arm = [&](uint32_t to, std::vector<Val> values) {
				const auto& block = fn_.blocks[to];
				if (block.insts.size() == 1 && static_cast<Op>(block.insts[0].inst.op) == Op::Br &&
				    cfg_.preds[to].size() == 1) {
					const auto& jump = block.insts[0];
					return std::pair(index_[jump.inst.a], args(jump.list, 1, jump.list[0]));
				}
				return std::pair(to, std::move(values));
			};
			auto [yesTo, yesValues] = arm(yes, yesArgs);
			auto [noTo, noValues] = arm(no, noArgs);
			if (yesTo != noTo) {
				bad("a branch depends on a running state");
				return;
			}
			for (size_t k = 0; k < yesValues.size(); ++k) {
				yesValues[k] = choose(condition, yesValues[k], noValues[k], mask);
			}
			if (yesTo == loop_.header) {
				next_ = std::move(yesValues);
			} else {
				edges[inLoop(yesTo)].push_back({mask, std::move(yesValues)});
			}
			return;
		}
		const Ref c = vectorFor(condition);
		if (c == NONE) {
			return;
		}
		if (yes == no) {
			bad("a branch to one block");
			return;
		}
		found_.filter = true;
		const Ref yesMask = maskAnd(mask, c), noMask = maskAnd(mask, maskNot(c));
		if (const auto* above = memory_.chance.find(mask); t.list[0] != UINT32_MAX && t.list[0] != 0x7FFFFFFF) {
			const double of = above == nullptr ? 1.0 : *above, chance = t.list[0] / 4294967294.0;
			memory_.chance.add(yesMask, of * chance);
			memory_.chance.add(noMask, of * (1.0 - chance));
		}
		edges[inLoop(yes)].push_back({yesMask, yesArgs});
		edges[inLoop(no)].push_back({noMask, noArgs});
	}

	/// Whether every path of a row from block `d` passes block `b`.
	bool postdominates(uint32_t b, uint32_t d, uint32_t latch) const {
		std::vector<uint32_t> work {d};
		std::vector<char> seen(loop_.body.size(), 0);
		while (!work.empty()) {
			const uint32_t x = work.back();
			work.pop_back();
			if (x == b || seen[inLoop(x)] != 0) {
				continue;
			}
			seen[inLoop(x)] = 1;
			if (x == latch) {
				return false;
			}
			for (const uint32_t s : cfg_.succs[x]) {
				if (inBody(s) && s != loop_.header) {
					work.push_back(s);
				}
			}
		}
		return true;
	}

	/// Argument `k` of a block: what the edges pass, chosen by their masks.
	Val merge(const std::vector<Edge>& in, uint32_t k) {
		const Val& first = in[0].args[k];
		if (in.size() == 1) {
			return first;
		}
		bool states = false, sameState = true, sameScalar = true;
		for (const auto& edge : in) {
			const Val& v = edge.args[k];
			if (v.kind == Val::Bad) {
				return bad("a value that is not understood");
			}
			states |= v.kind == Val::State || v.kind == Val::Compare;
			sameState &= v.kind == Val::State && v.state == first.state;
			sameScalar &= v.kind == Val::Uniform && v.ref == first.ref;
		}
		if (sameScalar) {
			return first;
		}
		if (sameState) {
			// an update that every edge has stays, the others happen where an edge that has them is taken
			Val r = first;
			r.updates.clear();
			for (const auto& edge : in) {
				for (Update u : edge.args[k].updates) {
					if (has(r, u.id)) {
						continue;
					}
					bool everywhere = true;
					for (const auto& e : in) {
						const auto* same = find(e.args[k], u.id);
						everywhere &= same != nullptr && same->mask == u.mask;
					}
					if (!everywhere) {
						Ref on = NONE;
						bool some = false;
						for (const auto& e : in) {
							if (const auto* same = find(e.args[k], u.id)) {
								const Ref here = maskAnd(same->mask, e.mask);
								on = some ? maskOr(on, here) : here;
								some = true;
							}
						}
						u.mask = on;
					}
					r.updates.push_back(u);
				}
			}
			return r;
		}
		if (states) {
			return bad("a state is set, not updated");
		}
		Ref v = vectorFor(first);
		for (size_t i = 1; i < in.size() && v != NONE; ++i) {
			const Ref other = vectorFor(in[i].args[k]);
			if (other == NONE) {
				return {};
			}
			v = other == v ? v : selectVector(in[i].mask, other, v, first.type);
		}
		return lane(v, first.type);
	}

	static const Update* find(const Val& v, uint32_t id) {
		const auto it = std::find_if(v.updates.begin(), v.updates.end(), [&](const Update& u) { return u.id == id; });
		return it == v.updates.end() ? nullptr : &*it;
	}
	static bool has(const Val& v, uint32_t id) {
		return find(v, id) != nullptr;
	}

	Ref selectVector(Ref mask, Ref yes, Ref no, TypeId type) {
		if (mask == NONE) {
			return yes;
		}
		if (type == TypeId::Bool) {
			return maskOr(maskAnd(mask, yes), maskAnd(maskNot(mask), no));
		}
		return vector(VOp::Select, vectorOf(type), mask, yes, no);
	}

	/// `mask ? value : 0`.
	Ref valueOrZero(Ref mask, Ref value, TypeId type) {
		// Where a mask is a vector of lanes it has to be extended with the value. It is less work to clear the lanes
		// ahead of the extension.
		if (const auto* narrow = memory_.extended.find(value);
		    narrow != nullptr && config_.target.isa == VectorTarget::Isa::Wasm) {
			const auto [from, kind] = *narrow;
			const auto elem = simd::shapeOf(e_.typeOf(from))->elem;
			const Ref cleared = vector(VOp::Select, vectorOf(elem), mask, from, splat(elem, 0));
			return vector(VOp::Cast, vectorOf(type), cleared, 0, 0, kind);
		}
		return vector(VOp::Select, vectorOf(type), mask, value, splat(type, 0));
	}

	/// `condition ? yes : no` where the condition compares a value with a state: a minimum or maximum, or nothing.
	Val choose(const Val& condition, const Val& yes, const Val& no, Ref mask) {
		const auto isState = [&](const Val& v) {
			return v.kind == Val::State && v.state == condition.state && v.updates.empty();
		};
		const auto isValue = [&](const Val& v) {
			return v.kind != Val::State && v.kind != Val::Compare && v.kind != Val::Bad &&
			       vectorFor(v) == condition.ref;
		};
		if (isState(yes) && isState(no)) {
			return yes;
		}
		if (yes.kind == Val::Uniform && no.kind == Val::Uniform && yes.ref == no.ref) {
			return yes;
		}
		const bool takesValue = isValue(yes) && isState(no);
		if (!takesValue && !(isState(yes) && isValue(no))) {
			return bad("a value depends on a running state");
		}
		const bool less = (condition.predicate & 7) == 2 || (condition.predicate & 7) == 3;
		const bool isUnsigned = (condition.predicate & 8) != 0;
		Val r = takesValue ? no : yes;
		Update u;
		u.id = updateIds_++;
		u.mask = mask;
		u.value = condition.ref;
		u.extreme = true;
		u.reduction = less == takesValue ? (isUnsigned ? Reduction::UMin : Reduction::SMin)
		                                 : (isUnsigned ? Reduction::UMax : Reduction::SMax);
		r.updates.push_back(u);
		return r;
	}

	// ---- one instruction -----------------------------------------------------------------------------------------

	void row(const MInst& mi, Ref mask) {
		const auto& inst = mi.inst;
		const auto op = static_cast<Op>(inst.op);
		const auto type = static_cast<TypeId>(inst.type);
		const auto set = [&](Val v) {
			v.type = type;
			memory_.values.set(mi.uid, std::move(v));
		};
		if (inst.op >= nir::FIRST_EXTENSION_OP) {
			bad("an extension operation");
			return;
		}
		switch (op) {
		case Op::Load:
			return set(load(valueOf(inst.a), type, mask));
		case Op::Store:
			return store(valueOf(inst.a), valueOf(inst.b), mask);
		case Op::Call:
			return set(call(mi, type));
		case Op::CallIndirect:
			bad("calls a native function");
			return;
		default:
			break;
		}
		std::vector<Val> ops;
		bool allUniform = true, anyState = false;
		forEachValue(mi, [&](const Ref& r) {
			ops.push_back(valueOf(r));
			allUniform &= ops.back().kind == Val::Uniform;
			anyState |= ops.back().kind == Val::State || ops.back().kind == Val::Compare;
		});
		if ((op == Op::Div || op == Op::Rem) && !nir::isFloat(type)) {
			const auto divisor = ops[1].kind == Val::Uniform ? e_.constOf(ops[1].ref) : std::nullopt;
			if (!divisor || !nir::semantics::divisorIsAlwaysSafe(nir::hasUnsignedBit(inst.flags), type, *divisor)) {
				bad("a division that may fail");
				return;
			}
		}
		if (allUniform) {
			// the same in every row: computed ahead of the loop
			MInst copy = mi;
			size_t k = 0;
			forEachValue(copy, [&](Ref& r) { r = ops[k++].ref; });
			if (op == Op::Div || op == Op::Rem) {
				copy.inst.flags &= 1;
				copy.inst.c = 0;
			}
			return set(uniform(once([&] { return e_.append(copy); }), type));
		}
		if (anyState) {
			return set(updateState(mi, ops, type, mask));
		}
		Val address = addressOf(op, inst, ops, type);
		if (address.kind != Val::Bad) {
			return set(address);
		}
		set(elementwise(op, inst, ops, type));
	}

	/// The values that stay linear in the row number.
	Val addressOf(Op op, const nir::Inst& inst, const std::vector<Val>& ops, TypeId type) {
		const Val& a = ops[0];
		if (op == Op::Cast) {
			const auto kind = nir::castKind(inst.flags);
			const bool counter = a.kind == Val::Linear && a.type == TypeId::I32;
			if (counter && nir::isIntegerExtension(kind)) {
				// the counter stays below its bound, so widening it changes nothing, by its own sign or, if it starts
				// at 0 or above, by the other one
				const auto start = e_.constOf(start_);
				const bool positive = start && nir::semantics::sext(*start, e_.typeOf(start_)) >= 0;
				if ((kind == nir::CastKind::Zext) == unsignedCounter_ || (kind == nir::CastKind::Zext && positive)) {
					return a;
				}
				bad("the counter is widened with another sign");
				return {};
			}
			if (kind == nir::CastKind::Trunc && a.kind == Val::Linear && a.lanes.empty() && a.perState == 0 &&
			    type == TypeId::I32) {
				const Ref first = scalarPart(a);
				const Ref narrow = body([&] { return e_.cast(first, TypeId::I32, 2); });
				return lane(
				    vector(VOp::Step, vectorOf(type), narrow, static_cast<uint32_t>(static_cast<int32_t>(a.perRow))),
				    type);
			}
			if (kind == nir::CastKind::PtrToInt || kind == nir::CastKind::IntToPtr) {
				return a.kind == Val::Lane ? a : linear(a);
			}
			return {};
		}
		if (elemOf(type) != TypeId::I64 || ops.size() != 2) {
			return {};
		}
		const auto factor = ops[1].kind == Val::Uniform ? e_.constOf(ops[1].ref) : std::nullopt;
		if ((op == Op::Mul || op == Op::Shl) && factor && a.kind == Val::Linear && a.lanes.empty()) {
			const auto c = static_cast<int64_t>(op == Op::Mul ? *factor : uint64_t(1) << (*factor & 63));
			Val r = a;
			r.perRow = static_cast<int64_t>(static_cast<uint64_t>(r.perRow) * static_cast<uint64_t>(c));
			r.perState = static_cast<int64_t>(static_cast<uint64_t>(r.perState) * static_cast<uint64_t>(c));
			if (r.base != NONE) {
				const Ref base = asInt(r.base);
				r.base = once([&] { return e_.mul(base, e_.i64(c)); });
			}
			return r;
		}
		if (op == Op::Sub && ops[1].kind == Val::Uniform && a.kind == Val::Linear) {
			Val r = a;
			const Ref by = ops[1].ref;
			const Ref minus = once([&] { return e_.op(Op::Sub, TypeId::I64, e_.i64(0), by); });
			r.base = addBases(r.base, minus);
			return r;
		}
		if (op != Op::Add || (type != TypeId::Ptr && a.kind != Val::Linear && ops[1].kind != Val::Linear)) {
			return {};
		}
		const Val x = linear(a), y = linear(ops[1]);
		if (x.kind == Val::Bad || y.kind == Val::Bad || (x.perState != 0 && y.perState != 0)) {
			return {};
		}
		Val r = x;
		r.perRow = static_cast<int64_t>(static_cast<uint64_t>(r.perRow) + static_cast<uint64_t>(y.perRow));
		if (y.perState != 0) {
			r.perState = y.perState;
			r.state = y.state;
		}
		r.lanes.insert(r.lanes.end(), y.lanes.begin(), y.lanes.end());
		std::sort(r.lanes.begin(), r.lanes.end());
		r.base = addBases(x.base, y.base);
		return r;
	}

	Ref addBases(Ref a, Ref b) {
		if (a == NONE || b == NONE) {
			return a == NONE ? b : a;
		}
		if (e_.typeOf(b) == TypeId::Ptr) {
			std::swap(a, b);
		}
		b = asInt(b);
		return once([&] { return e_.add(a, b); });
	}

	Val elementwise(Op op, const nir::Inst& inst, const std::vector<Val>& ops, TypeId type) {
		std::vector<Ref> v;
		for (const auto& x : ops) {
			v.push_back(vectorFor(x));
			if (v.back() == NONE) {
				return {};
			}
		}
		const auto from = ops[0].type;
		const bool mask = type == TypeId::Bool;
		const auto same = [&](VOp vop, uint8_t flags = 0) {
			return lane(vector(vop, vectorOf(type), v[0], v.size() > 1 ? v[1] : 0, 0, flags), type);
		};
		switch (op) {
		case Op::Add: {
			const auto r = same(VOp::Add);
			memory_.sums.set(r.ref, {v[0], v[1]});
			return r;
		}
		case Op::Sub:
			return same(VOp::Sub);
		case Op::Mul:
			return same(VOp::Mul);
		case Op::Div:
			if (nir::isFloat(type)) {
				return same(VOp::Div);
			}
			[[fallthrough]];
		case Op::Rem:
			// no vector operation: lane by lane
			return perLane(type, [&](uint32_t k) {
				const Ref a = extract(v[0], type, k), b = nir::isFloat(type) ? extract(v[1], type, k) : ops[1].ref;
				return e_.op(op, type, a, b, 0, inst.flags & nir::UNSIGNED_BIT);
			});
		case Op::FNeg:
			return same(VOp::FNeg);
		case Op::And:
		case Op::BAnd:
			return same(VOp::BAnd);
		case Op::Or:
		case Op::BOr:
			return same(VOp::BOr);
		case Op::BXor:
			return same(VOp::BXor);
		case Op::Not:
		case Op::BNot:
			return same(VOp::BNot);
		case Op::Shl:
			return same(VOp::Shl);
		case Op::Shr:
			return same(VOp::Shr, inst.flags & nir::UNSIGNED_BIT);
		case Op::Cmp: {
			if (from == TypeId::Bool) {
				for (Ref& x : v) {
					x = bytes(x);
				}
			}
			const bool isUnsigned =
			    nir::cmpPredicate(inst.flags) >= nir::CMP_LT && (from == TypeId::Bool || from == TypeId::Ptr);
			const uint8_t flags = inst.flags | (isUnsigned ? 8 : 0);
			return lane(vector(VOp::Cmp, maskType(), v[0], v[1], 0, flags), type);
		}
		case Op::Select: {
			if (mask) {
				return lane(selectVector(v[0], v[1], v[2], type), type);
			}
			const auto r = lane(vector(VOp::Select, vectorOf(type), v[0], v[1], v[2]), type);
			if (ops[2].kind == Val::Uniform && e_.isConst(ops[2].ref, 0)) {
				if (nir::isFloat(type)) {
					memory_.valueIf.set(r.ref, {v[0], v[1]});
				} else if (ops[1].kind == Val::Uniform && e_.isConst(ops[1].ref, 1)) {
					memory_.oneIf.set(r.ref, v[0]);
				}
			}
			return r;
		}
		case Op::Cast: {
			const auto kind = nir::castKind(inst.flags);
			if (from == TypeId::Bool) {
				if (!nir::isIntegerExtension(kind)) {
					return bad("an unusual cast of a bool");
				}
				const Ref one = splat(type, kind == nir::CastKind::Zext ? 1 : ~uint64_t(0)), zero = splat(type, 0);
				const auto r = lane(vector(VOp::Select, vectorOf(type), v[0], one, zero), type);
				if (kind == nir::CastKind::Zext) {
					memory_.oneIf.set(r.ref, v[0]);
				}
				return r;
			}
			if (mask) {
				const Ref low = vector(VOp::BAnd, vectorOf(from), v[0], splat(from, 1));
				return lane(vector(VOp::Cmp, maskType(), low, splat(from, 0), 0, 1), type);
			}
			const auto r = lane(vector(VOp::Cast, vectorOf(type), v[0], 0, 0, static_cast<uint8_t>(kind)), type);
			if (const auto* mask = memory_.oneIf.find(v[0]); nir::isIntegerExtension(kind) && mask != nullptr) {
				memory_.oneIf.set(r.ref, Ref(*mask));
			}
			if (nir::isIntegerExtension(kind)) {
				memory_.extended.set(r.ref, {v[0], static_cast<uint8_t>(kind)});
			}
			return r;
		}
		default:
			return bad("an operation without a vector form");
		}
	}

	/// The bools of a mask as bytes.
	Ref bytes(Ref mask) {
		return vector(VOp::Select, vectorOf(TypeId::I8), mask, splat(TypeId::I8, 1), splat(TypeId::I8, 0));
	}

	Ref extract(Ref v, TypeId type, uint32_t k) {
		const Ref x = e_.vop(VOp::Extract, elemOf(type), v, k);
		return type == TypeId::Ptr ? e_.op(Op::Cast, type, x, 0, 0, 11) : x;
	}

	/// A vector of what `make` emits for each lane.
	template <class F>
	Val perLane(TypeId type, F&& make) {
		found_.calls = true;
		auto* const before = e_.at;
		e_.at = &body_;
		Ref v = NONE;
		for (uint32_t k = 0; k < lanesPerStep_; ++k) {
			Ref x = make(k);
			if (type == TypeId::Void) {
				continue;
			}
			if (type == TypeId::Ptr) {
				x = e_.op(Op::Cast, TypeId::I64, x, 0, 0, 10);
			}
			v = k == 0 ? e_.vop(VOp::Splat, vectorOf(type), x) : e_.vop(VOp::Insert, vectorOf(type), v, x, k);
		}
		e_.at = before;
		return type == TypeId::Void ? uniform(NONE, type) : lane(v, type);
	}

	/// A call that promises everything (no memory, no exception, returns) may run for rows that do not make it.
	Val call(const MInst& mi, TypeId type) {
		const auto& callee = m_.callees[mi.inst.a];
		const uint32_t argc = mi.list[0];
		if (!nir::attrsImply(callee.attrs, nir::GUARANTEE_MASK) || nir::callList(mi.list).unwind() != nir::NO_UNWIND) {
			return bad(static_cast<nir::CalleeKind>(callee.kind) == nir::CalleeKind::Internal
			               ? "calls a function of the module that is not inlined"
			               : "calls a native function that is not known to be pure");
		}
		std::vector<Val> args;
		std::vector<Ref> v(argc, NONE);
		bool allUniform = true;
		for (uint32_t i = 0; i < argc; ++i) {
			args.push_back(valueOf(mi.list[1 + i]));
			allUniform &= args[i].kind == Val::Uniform;
			if (args[i].kind != Val::Uniform && (v[i] = vectorFor(args[i])) == NONE) {
				return {};
			}
		}
		const auto copyWith = [&](auto&& argument) {
			MInst copy = mi;
			for (uint32_t i = 0; i < argc; ++i) {
				copy.list[1 + i] = args[i].kind == Val::Uniform ? args[i].ref : argument(i);
			}
			return e_.append(copy);
		};
		if (allUniform) {
			return uniform(once([&] { return copyWith([](uint32_t) { return NONE; }); }), type);
		}
		return perLane(type, [&](uint32_t k) {
			std::vector<Ref> x(argc, NONE);
			for (uint32_t i = 0; i < argc; ++i) {
				if (args[i].kind != Val::Uniform) {
					x[i] = extract(v[i], args[i].type, k);
				}
			}
			return copyWith([&](uint32_t i) { return x[i]; });
		});
	}

	// ---- states --------------------------------------------------------------------------------------------------

	Val updateState(const MInst& mi, const std::vector<Val>& ops, TypeId type, Ref mask) {
		const auto op = static_cast<Op>(mi.inst.op);
		for (const auto& x : ops) {
			if (x.kind == Val::Bad) {
				return {};
			}
		}
		// an address made from a cursor
		if (std::none_of(ops.begin(), ops.end(), [](const Val& v) {
			    return v.kind == Val::Compare || (v.kind == Val::State && !v.updates.empty());
		    })) {
			const auto constant = [&](const Val& v) {
				return v.kind == Val::Uniform && nir::isConstRef(v.ref);
			};
			if ((op == Op::Mul || op == Op::Shl) && ops[0].kind == Val::State && constant(ops[1]) &&
			    type == TypeId::I64) {
				return addressOf(op, mi.inst, {linear(ops[0]), ops[1]}, type);
			}
			if (op == Op::Add && type == TypeId::Ptr && ops[0].kind != Val::State) {
				Val r = addressOf(op, mi.inst, ops, type);
				return r.kind == Val::Bad ? bad("a row reads a running state") : r;
			}
			if (op == Op::Cast && nir::castKind(mi.inst.flags) >= nir::CastKind::PtrToInt) {
				return linear(ops[0]);
			}
			if (op == Op::Cast && nir::isIntegerExtension(nir::castKind(mi.inst.flags)) && type == TypeId::I64 &&
			    ops[0].type == TypeId::I32) {
				const auto kind = static_cast<uint8_t>(nir::castKind(mi.inst.flags));
				if (narrowCursors_.emplace(ops[0].state, kind).first->second != kind) {
					return bad("a cursor that is signed and unsigned");
				}
				Val r;
				r.kind = Val::Linear;
				r.type = type;
				r.perState = 1;
				r.state = ops[0].state;
				return r;
			}
		}
		if (op == Op::Add || op == Op::Sub) {
			const bool first = ops[0].kind == Val::State;
			if ((op == Op::Sub && !first) || ops[0].kind == ops[1].kind || ops[first ? 1 : 0].kind == Val::Compare) {
				return bad("a state that is not a sum, minimum or maximum");
			}
			Val s = ops[first ? 0 : 1];
			const Val& by = ops[first ? 1 : 0];
			Update u;
			u.id = updateIds_++;
			u.mask = mask;
			const bool isFloat = nir::isFloat(type), minus = op == Op::Sub;
			if (by.kind == Val::Uniform && !isFloat) {
				u.uniform = true;
				u.value = by.ref;
				if (minus) {
					u.value = once([&] { return e_.op(Op::Sub, by.type, e_.constant(by.type, 0), by.ref); });
				}
			} else {
				u.value = vectorFor(by);
				if (u.value == NONE) {
					return {};
				}
				if (const auto* one = memory_.oneIf.find(u.value); one != nullptr) {
					// `+ (c ? 1 : 0)` counts the rows where c holds
					u.mask = maskAnd(mask, *one);
					u.uniform = true;
					u.value = e_.constant(by.type, minus ? ~uint64_t(0) : 1);
				} else if (minus) {
					u.value = isFloat ? vector(VOp::FNeg, vectorOf(type), u.value)
					                  : vector(VOp::Sub, vectorOf(type), splat(type, 0), u.value);
				} else if (const auto* v = memory_.valueIf.find(u.value);
				           v != nullptr && e_.isConst(initial(s.state), 0)) {
					// a sum that starts at +0 is never -0, so adding +0 for the other rows changes nothing
					u.mask = maskAnd(mask, v->first);
					u.value = v->second;
				}
			}
			s.updates.push_back(u);
			return s;
		}
		if (op == Op::Cmp && !nir::isFloat(ops[0].type) && ops[0].type != TypeId::Bool) {
			const bool stateLeft = ops[0].kind == Val::State;
			const Val& s = ops[stateLeft ? 0 : 1];
			const Val& v = ops[stateLeft ? 1 : 0];
			const uint8_t predicate = nir::cmpPredicate(mi.inst.flags);
			if (s.kind != Val::State || !s.updates.empty() || v.kind == Val::State || v.kind == Val::Compare ||
			    predicate < nir::CMP_LT) {
				return bad("a state that is not a sum, minimum or maximum");
			}
			constexpr std::array<uint8_t, 6> SWAPPED {0, 1, 4, 5, 2, 3};
			Val r;
			r.kind = Val::Compare;
			r.state = s.state;
			r.ref = vectorFor(v);
			r.predicate = (stateLeft ? SWAPPED[predicate] : predicate) |
			              (s.type == TypeId::Ptr ? 8 : mi.inst.flags & nir::CMP_UNSIGNED);
			return r.ref == NONE ? Val {} : r;
		}
		if (op == Op::Select && ops[0].kind == Val::Compare) {
			return choose(ops[0], ops[1], ops[2], mask);
		}
		if (op == Op::Select && ops[1].kind == Val::State && ops[2].kind == Val::State &&
		    ops[1].state == ops[2].state) {
			// `c ? s + v : s` is an update of the rows where c holds
			const Ref c = vectorFor(ops[0]);
			if (c == NONE) {
				return {};
			}
			return merge({{c, {ops[1]}}, {maskNot(c), {ops[2]}}}, 0);
		}
		return bad(op == Op::Select || op == Op::Cmp ? "a minimum, maximum or compare that is not supported"
		                                             : "a row reads a running state");
	}

	// ---- memory --------------------------------------------------------------------------------------------------

	Val load(const Val& at, TypeId type, Ref mask) {
		const Val address = linear(at);
		if (address.kind == Val::Bad) {
			return at.kind == Val::Bad ? Val {} : bad("reads through a running state");
		}
		if (address.perState != 0) {
			return bad("reads what the loop appends");
		}
		if (mask != NONE && conflict_ != NONE) {
			// what a lookup read may be wrong in these lanes, and with it the condition of this row
			mask = maskAnd(mask, maskNot(conflict_));
		}
		const auto elem = type == TypeId::Bool ? TypeId::I8 : elemOf(type);
		const uint32_t size = nir::sizeOf(elem);
		Ref v = NONE;
		if (address.lanes.empty() && address.perRow == 0 && address.base != NONE) {
			loads_.push_back({address.base, 0, size, 0, 0, !stores_.empty()});
			if (mask == NONE) {
				// the loop does not write it (or the checks send it to the original loop): read once
				const Ref p = asPtr(address.base);
				if (dependsOnLateLoad(p)) {
					return bad("reads through a pointer that is loaded behind a store");
				}
				const Ref v = once([&] { return e_.load(type, p); });
				if (!stores_.empty()) {
					lateLoads_.insert(v);
				}
				return uniform(v, type);
			}
			found_.laneByLane = true;
			v = vector(VOp::Gather, vectorOf(elem), asPtr(address.base), splat(TypeId::I64, 0), mask);
		} else if (address.lanes.empty() && address.perRow == size && address.base != NONE) {
			found_.column = true;
			const Range range {address.base, address.perRow, size};
			if (isStored(range)) {
				return bad("reads back what the row has stored");
			}
			loads_.push_back(range);
			loads_.back().behindStore = !stores_.empty();
			const Ref p = column(address);
			found_.laneByLane |= mask != NONE;
			v = mask == NONE ? vector(VOp::Load, vectorOf(elem), p) : vector(VOp::LoadMasked, vectorOf(elem), p, mask);
		} else {
			if (address.lanes.empty()) {
				loads_.push_back({address.base, address.perRow, size, 0, 0, !stores_.empty()});
			}
			found_.gather |= !address.lanes.empty();
			v = gather(address, elem, mask);
		}
		if (v == NONE) {
			return {};
		}
		if (type == TypeId::Bool) {
			v = vector(VOp::Cmp, maskType(), v, splat(TypeId::I8, 0), 0, 1);
		}
		return lane(v, type);
	}

	/// Whether `r` comes from a load ahead of the loop that a row does behind a store. If the store changes what it
	/// reads, the original loop does all rows, but the load was done already: its result must not be an address then.
	bool dependsOnLateLoad(Ref r) const {
		if (lateLoads_.empty()) {
			return false;
		}
		std::set<Ref> late = lateLoads_;
		for (const auto& mi : once_) {
			forEachValue(mi, [&](const Ref& x) {
				if (late.count(x) != 0) {
					late.insert(mi.uid);
				}
			});
		}
		return late.count(r) != 0;
	}

	/// The address of the first element that a step reads or writes in a column.
	Ref column(const Val& address) {
		const Ref base = asPtr(address.base);
		const Ref offset = rowTimes(address.perRow);
		return body([&] { return e_.add(base, offset); });
	}

	bool isStored(const Range& r) const {
		return std::any_of(stores_.begin(), stores_.end(), [&](const Range& s) {
			return s.perState == 0 && s.base == r.base && s.perRow == r.perRow && s.size == r.size;
		});
	}

	/// The byte offsets of a lane address from a scalar base.
	std::pair<Ref, Ref> offsets(const Val& address) {
		Val offset = address;
		offset.type = TypeId::I64;
		offset.base = NONE;
		const Ref base =
		    address.base != NONE ? asPtr(address.base) : once([&] { return e_.op(Op::PtrConst, TypeId::Ptr, NONE); });
		return {base, vectorFor(offset)};
	}

	Ref gather(const Val& address, TypeId elem, Ref mask) {
		const auto [base, offset] = offsets(address);
		if (offset == NONE) {
			return NONE;
		}
		Ref on = mask == NONE ? everyRow() : mask;
		if (!address.lanes.empty()) {
			if (conflict_ != NONE) {
				// what an earlier gather read may be wrong in these lanes, and with it this address
				on = maskAnd(on, maskNot(conflict_));
			}
			const auto wide = vectorOf(TypeId::I64);
			for (size_t i = 0; i < window_.size(); ++i) {
				// address - (window - (size - 1)) < window size + size - 1, unsigned: the element touches the window
				const auto& range = lastStores_[i];
				const uint32_t size = nir::sizeOf(elem);
				const Ref absolute = vector(VOp::Add, wide, offset, splat(asInt(base)));
				const Ref from = vector(VOp::Splat, wide, window_[i]);
				const Ref distance = vector(VOp::Sub, wide, absolute, from);
				const Ref shifted = vector(VOp::Add, wide, distance, splat(TypeId::I64, size - 1));
				const Ref limit = splat(TypeId::I64, uint64_t(range.size) * lanesPerStep_ + size - 1);
				const Ref hit = maskAnd(vector(VOp::Cmp, maskType(), shifted, limit, 0, 2 | 8), on);
				conflict_ = conflict_ == NONE ? hit : maskOr(conflict_, hit);
			}
		}
		found_.laneByLane = true;
		const Ref v = vector(VOp::Gather, vectorOf(elem), base, offset, on);
		memory_.gathered.set(v, {address.base, address.perRow, address.lanes});
		return v;
	}
	std::vector<Range> lastStores_; ///< the stores of the round before

	void store(const Val& at, const Val& value, Ref mask) {
		const Val address = linear(at);
		if (address.kind == Val::Bad) {
			if (at.kind != Val::Bad) {
				bad("writes through a running state");
			}
			return;
		}
		if (value.kind == Val::State || value.kind == Val::Compare) {
			bad("stores a running state");
			return;
		}
		const auto type = value.type;
		const auto elem = type == TypeId::Bool ? TypeId::I8 : elemOf(type);
		const uint32_t size = nir::sizeOf(elem);
		Ref v = vectorFor(value);
		if (v == NONE) {
			return;
		}
		if (type == TypeId::Bool) {
			v = bytes(v);
		}
		(void) vectorOf(elem);
		const auto write = [&](VOp op, uint32_t a, uint32_t b, uint32_t c) {
			auto* const before = e_.at;
			e_.at = &writes_;
			e_.vop(op, TypeId::Void, a, b, c);
			e_.at = before;
		};
		if (address.perState != 0) {
			if (address.perRow != 0 || !address.lanes.empty()) {
				bad("writes through a running state");
				return;
			}
			found_.append = found_.laneByLane = true;
			appendMask_.emplace_back(stores_.size(), mask);
			stores_.push_back({address.base, 0, size, address.perState, address.state});
			const Ref p = appendAddress(address.base, address.perState, address.state, body_);
			write(VOp::StorePacked, p, v, mask == NONE ? everyRow() : mask);
			lastAppend_[stores_.size() - 1] = v;
			return;
		}
		if (address.lanes.empty() && address.perRow == size && address.base != NONE) {
			found_.column = true;
			stores_.push_back({address.base, address.perRow, size});
			const Ref p = column(address);
			found_.laneByLane |= mask != NONE;
			mask == NONE ? write(VOp::Store, p, v, 0) : write(VOp::StoreMasked, p, v, mask);
			return;
		}
		if (address.lanes.empty() && address.perRow == 0) {
			bad("a state is kept in memory");
			return;
		}
		// an update of the group of the row, or a store to it
		if (!config_.groupUpdates || !config_.noOverlap) {
			bad("writes to computed addresses (group updates)");
			return;
		}
		found_.groups = found_.laneByLane = true;
		const auto [base, offset] = offsets(address);
		if (offset == NONE) {
			return;
		}
		const AddressKey key {address.base, address.perRow, address.lanes};
		uint8_t add = 0;
		if (const auto* parts = memory_.sums.find(v); parts != nullptr) {
			const auto isOld = [&](Ref x) {
				const auto* from = memory_.gathered.find(x);
				return from != nullptr && *from == key;
			};
			if (isOld(parts->first) || isOld(parts->second)) {
				add = 1;
				v = isOld(parts->first) ? parts->second : parts->first;
			}
		}
		// every update is done for all rows of the step before the next one
		const GroupUpdate update {key, type, add == 1 && !nir::isFloat(type)};
		if (std::any_of(updated_.begin(), updated_.end(), [&](const GroupUpdate& u) {
			    return u.key == key && !(u.adds && update.adds && u.type == type);
		    })) {
			bad("a row writes to its group more than once");
			return;
		}
		updated_.push_back(update);
		auto* const before = e_.at;
		e_.at = &writes_;
		e_.raw(simd::opcodeOf(VOp::Scatter), TypeId::Void, add, 0, 0, 0,
		       {4, base, offset, v, mask == NONE ? everyRow() : mask});
		e_.at = before;
	}
	std::map<size_t, Ref> lastAppend_; ///< per append: the vector it writes
	/// The cursors of 32 bits, by their state, and how they are extended for an address. `decide` makes sure that they
	/// do not overflow in the vector loop.
	std::map<uint32_t, uint8_t> narrowCursors_;

	/// The value of a cursor as an address has it.
	Ref wideCursor(Ref cursor, uint32_t state, std::vector<MInst>& where) {
		const auto narrow = narrowCursors_.find(state);
		return narrow == narrowCursors_.end() ? cursor
		                                      : in(where, [&] { return e_.cast(cursor, TypeId::I64, narrow->second); });
	}

	/// base + cursor * perState in a step, where the cursor may be a pointer itself.
	Ref appendAddress(Ref base, int64_t perState, uint32_t state, std::vector<MInst>& where) {
		Ref cursor = wideCursor(state_[state], state, where);
		if (e_.typeOf(cursor) == TypeId::Ptr && perState == 1) {
			return base == NONE ? cursor : in(where, [&] { return e_.add(cursor, asInt(base)); });
		}
		if (e_.typeOf(cursor) == TypeId::Ptr) {
			const Ref pointer = cursor;
			cursor = in(where, [&] { return e_.op(Op::Cast, TypeId::I64, pointer, 0, 0, 10); });
		}
		const Ref offset = in(where, [&] { return e_.mul(cursor, e_.i64(perState)); });
		if (base == NONE) {
			return in(where, [&] { return e_.op(Op::Cast, TypeId::Ptr, offset, 0, 0, 11); });
		}
		const Ref p = asPtr(base);
		return in(where, [&] { return e_.add(p, offset); });
	}

	// ---- the end of a round --------------------------------------------------------------------------------------

	/// How the vector loop keeps the state of a header argument.
	struct Kept {
		uint32_t k = 0;
		Ref next = NONE; ///< the scalar after the step
		Ref sum = NONE;  ///< the vector this step adds to the vector state
		std::optional<Reduction> extreme;
		Ref extremeMask = NONE;
		bool ordered = false; ///< a sum of floats, whose additions are in `next`
		Ref vectorArg = NONE, vectorNext = NONE;
	};
	std::vector<Kept> kept_;
	std::vector<Ref> stateMasks_; ///< the rows that change a state, per update

	void finishStates() {
		stateMasks_.clear();
		kept_.clear();
		for (uint32_t k = 0; k < arguments_; ++k) {
			if (k == counter_ || induction_.count(k) != 0) {
				continue;
			}
			const Val& next = next_[k];
			const auto type = static_cast<TypeId>(header_.insts[k].inst.type);
			Kept keep;
			keep.k = k;
			keep.next = state_[k];
			if (next.kind != Val::State) {
				stateMasks_.push_back(NONE);
			}
			if (next.kind == Val::Uniform) {
				keep.next = next.ref;
			} else if (next.kind == Val::Lane) {
				const Ref v = next.ref;
				keep.next = body([&] { return e_.vop(VOp::Extract, elemOf(type), v, lanesPerStep_ - 1); });
				if (type == TypeId::Ptr) {
					keep.next = body([&] { return e_.op(Op::Cast, type, keep.next, 0, 0, 11); });
				}
			} else if (next.kind != Val::State || next.state != k) {
				bad("a state that is not a sum, minimum or maximum");
				return;
			}
			const bool isFloat = nir::isFloat(type);
			for (const auto& u : next.updates) {
				if (u.extreme || isFloat) {
					if (next.updates.size() != 1) {
						bad(isFloat ? "a row adds to a float sum more than once" : "a state with two updates per row");
						return;
					}
				}
				found_.filter |= u.mask != NONE;
				stateMasks_.push_back(u.mask);
				if (u.extreme) {
					keep.extreme = u.reduction;
					keep.sum = u.value;
					keep.extremeMask = u.mask;
				} else if (isFloat) {
					found_.orderedSum = found_.laneByLane = keep.ordered = true;
					found_.filteredSum |= u.mask != NONE;
					// one value after the other, as in the original loop. A row that is off adds as well: that takes no
					// longer than in a loop that keeps all rows, and needs no branch and no memory.
					const uint64_t nothing =
					    type == TypeId::F64 ? std::bit_cast<uint64_t>(-0.0) : std::bit_cast<uint32_t>(-0.0f);
					const Ref v = u.mask == NONE
					                  ? u.value
					                  : vector(VOp::Select, vectorOf(type), u.mask, u.value, splat(type, nothing));
					for (uint32_t lane = 0; lane < lanesPerStep_; ++lane) {
						const Ref x = body([&] { return e_.vop(VOp::Extract, type, v, lane); });
						const Ref sum = keep.next;
						keep.next = body([&] { return e_.op(Op::Add, type, sum, x); });
					}
				} else if (u.uniform) {
					// the same number for every row of the mask
					const Ref rows = countOf(u.mask);
					Ref by = u.value;
					const auto wide = e_.typeOf(by);
					const Ref count = wide == TypeId::I64 ? rows : body([&] { return e_.cast(rows, wide, 2); });
					by = body([&] { return e_.mul(count, by); });
					const Ref from = keep.next;
					keep.next = body([&] { return e_.add(from, by); });
				} else {
					const Ref v = u.mask == NONE ? u.value : valueOrZero(u.mask, u.value, type);
					keep.sum = keep.sum == NONE ? v : vector(VOp::Add, vectorOf(type), keep.sum, v);
				}
			}
			kept_.push_back(keep);
		}
		checkAppends();
		// every store range says where the step writes, for the checks of the gathers
		for (size_t i = 0; i < window_.size() && i < stores_.size(); ++i) {
			const auto& s = stores_[i];
			e_.at = &windowCode_;
			Ref p = NONE;
			if (s.perState != 0) {
				p = appendAddress(s.base, s.perState, s.state, windowCode_);
			} else {
				p = in(windowCode_, [&] { return e_.add(asPtr(s.base), e_.mul(row_, e_.i64(s.perRow))); });
			}
			e_.op(Op::Cast, TypeId::I64, p, 0, 0, 10);
			windowCode_.back().uid = window_[i];
		}
		lastStores_ = stores_;
	}

	Ref countOf(Ref mask) {
		return mask == NONE ? e_.i64(lanesPerStep_) : body([&] { return e_.vop(VOp::Count, TypeId::I64, mask); });
	}

	/// An append writes the rows it keeps next to each other: the cursor advances by one element for each of them.
	void checkAppends() {
		for (const auto& [index, mask] : appendMask_) {
			const auto& range = stores_[index];
			const Val& next = next_[range.state];
			const auto step = next.kind == Val::State && next.state == range.state && next.updates.size() == 1 &&
			                          next.updates[0].uniform
			                      ? e_.constOf(next.updates[0].value)
			                      : std::nullopt;
			if (!step ||
			    static_cast<int64_t>(nir::semantics::sext(*step, e_.typeOf(next.updates[0].value))) * range.perState !=
			        static_cast<int64_t>(range.size)) {
				bad("a cursor that does not advance by one element");
				return;
			}
			if (*step != 1 && narrowCursors_.contains(range.state)) {
				bad("a cursor of 32 bits that does not advance by one");
				return;
			}
			const Ref kept = next.updates[0].mask;
			if (mask == kept) {
				continue;
			}
			if (mask != NONE) {
				bad("a cursor that advances for other rows than it stores");
				return;
			}
			// `out[k] = v; k += c`: every row writes, and the next one overwrites it unless it was kept. What is left
			// is the kept rows, and behind them the last row of the step if that was not kept.
			auto& packed = findPacked(index);
			packed.inst.c = kept;
			const Ref v = lastAppend_[index];
			const auto elem = simd::shapeOf(e_.typeOf(v))->elem;
			const uint32_t last = lanesPerStep_ - 1;
			const Ref value = body([&] { return e_.vop(VOp::Extract, elem, v, last); });
			const Ref on = body([&] { return e_.vop(VOp::Extract, TypeId::Bool, kept, last); });
			const Ref count = countOf(kept);
			const Ref skipped = body([&] { return e_.cast(on, TypeId::I64, 1); });
			const Ref at = body([&] { return e_.op(Op::Sub, TypeId::I64, count, skipped); });
			const Ref offset = body([&] { return e_.mul(at, e_.i64(range.size)); });
			const Ref first = appendAddress(range.base, range.perState, range.state, body_);
			const Ref p = body([&] { return e_.add(first, offset); });
			e_.at = &writes_;
			e_.store(p, value);
		}
	}

	MInst& findPacked(size_t index) {
		// the appends are in `writes_` in the order of their ranges
		size_t skip = 0;
		for (const auto& [i, mask] : appendMask_) {
			skip += i < index ? 1 : 0;
		}
		for (auto& mi : writes_) {
			if (mi.inst.op == simd::opcodeOf(VOp::StorePacked) && skip-- == 0) {
				return mi;
			}
		}
		throw std::logic_error("an append without its store");
	}

	/// Drops what nothing reads: the old value of a group update, an offset that became an address.
	void removeDead() {
		auto& used = memory_.used;
		const uint32_t round = ++memory_.round;
		used.resize(std::max<size_t>(used.size(), fn_.nextUid), 0);
		const auto useValue = [&](Ref r) {
			if (nir::isValueRef(r)) {
				used[r] = round;
			}
		};
		const auto use = [&](const MInst& mi) {
			forEachValue(mi, useValue);
		};
		std::for_each(writes_.begin(), writes_.end(), use);
		std::for_each(windowCode_.begin(), windowCode_.end(), use);
		for (const auto& k : kept_) {
			for (const Ref r : {k.next, k.sum, k.extremeMask}) {
				useValue(r);
			}
		}
		useValue(conflict_);
		bool dead = false;
		for (size_t i = body_.size(); i-- > 0;) {
			const auto& mi = body_[i];
			if (used[mi.uid] == round || static_cast<Op>(mi.inst.op) == Op::Call) {
				used[mi.uid] = round;
				use(mi);
			} else {
				dead = true;
			}
		}
		const auto drop = [&](std::vector<MInst>& code) {
			std::erase_if(code, [&](const MInst& mi) { return used[mi.uid] != round; });
		};
		if (dead) {
			drop(body_);
		}
		drop(splats_);
		if (updated_.empty()) {
			memory_.known.clear(); // (some of it is gone)
			return;
		}
		for (const auto& mi : body_) {
			const auto* from = memory_.gathered.find(mi.uid);
			if (from != nullptr &&
			    std::any_of(updated_.begin(), updated_.end(), [&](const GroupUpdate& u) { return u.key == *from; })) {
				bad("a row reads the group it updates");
			}
		}
		memory_.known.clear();
	}

	/// Whether the vector loop pays, and whether the checks ahead of it can work.
	bool judge() {
		if (!found_.column && !found_.gather && !found_.append && !found_.groups) {
			bad("reads and writes no columns");
			return false;
		}
		if (!found_.groups && !found_.append && stores_.empty() &&
		    std::none_of(kept_.begin(), kept_.end(),
		                 [&](const Kept& k) { return !k.ordered && (k.next != state_[k.k] || k.sum != NONE); }) &&
		    found_.orderedSum && !found_.filteredSum) {
			bad("only adds floats in row order, which vectors do not speed up");
			return false;
		}
		if (config_.target.vectorizesItself && !found_.filter && !found_.append && !found_.gather && !found_.groups) {
			bad("a plain column loop, which the backend vectorizes");
			return false;
		}
		if (config_.target.slowLanes && found_.laneByLane) {
			bad("goes lane by lane through the rows it keeps, which is slower than the loop with the vectors of this "
			    "CPU");
			return false;
		}
		if (config_.target.slowGathers && found_.gather) {
			bad("looks something up for each row, which vectors of this backend do not speed up");
			return false;
		}
		// (LLVM also repeats its vectors, which was 1.5 times as fast. With a 64-bit sum or count of 32-bit values it
		// was half as fast.)
		if (config_.target.vectorizesItself && !found_.laneByLane && widest_ == narrowest_ &&
		    std::all_of(kept_.begin(), kept_.end(), [&](const Kept& k) {
			    const auto elem = elemOf(static_cast<TypeId>(header_.insts[k.k].inst.type));
			    return elem == TypeId::Bool || nir::sizeOf(elem) == widest_;
		    })) {
			bad("a loop over values of one width, which the backend vectorizes");
			return false;
		}
		if (windows_ != 0 && !found_.filter && !found_.append) {
			bad("lookups that would have to be checked against what the loop writes, and nothing else to gain");
			return false;
		}
		if (!findChecks()) {
			bad("a row depends on one that the same step does");
			return false;
		}
		if (config_.noOverlap) {
			checks_.clear();
			return true;
		}
		const auto far = [](const Range& range) {
			return range.perRow > MAX_STRIDE || range.perRow < -MAX_STRIDE;
		};
		if (std::any_of(loads_.begin(), loads_.end(), far) || std::any_of(stores_.begin(), stores_.end(), far)) {
			bad("a row is too far from the next one to check for overlaps");
			return false;
		}
		found_.checks = checks_.size();
		if (found_.checks > MAX_CHECKS) {
			bad("needs too many overlap checks");
			return false;
		}
		return true;
	}

	/// An address as a sum: equal sums are equal addresses. What it cannot take apart is a term.
	struct Sum {
		std::vector<std::pair<Ref, uint64_t>> terms; ///< values times factors, by value
		uint64_t constant = 0;
	};
	/// Adds `r * factor`; at most `budget` instructions are looked through.
	void addTo(Sum& sum, Ref r, uint64_t factor, uint32_t& budget) const {
		if (const auto c = e_.constOf(r)) {
			sum.constant += *c * factor;
			return;
		}
		// (the uids in `once_` ascend)
		const auto it =
		    std::lower_bound(once_.begin(), once_.end(), r, [](const MInst& mi, Ref x) { return mi.uid < x; });
		if (it != once_.end() && it->uid == r && elemOf(e_.typeOf(r)) == TypeId::I64 && budget != 0) {
			--budget;
			const auto& inst = it->inst;
			const auto by = inst.b == NONE ? std::nullopt : e_.constOf(inst.b);
			switch (static_cast<Op>(inst.op)) {
			case Op::Add:
				addTo(sum, inst.a, factor, budget);
				return addTo(sum, inst.b, factor, budget);
			case Op::Sub:
				addTo(sum, inst.a, factor, budget);
				return addTo(sum, inst.b, 0 - factor, budget);
			case Op::Mul:
				if (by) {
					return addTo(sum, inst.a, factor * *by, budget);
				}
				break;
			case Op::Shl:
				if (by) {
					return addTo(sum, inst.a, factor << (*by & 63), budget);
				}
				break;
			case Op::Cast:
				if (nir::castKind(inst.flags) >= nir::CastKind::PtrToInt) { // between an integer and a pointer
					return addTo(sum, inst.a, factor, budget);
				}
				break;
			default:
				break;
			}
		}
		sum.terms.emplace_back(r, factor);
	}
	Sum sumOf(Ref r) const {
		Sum sum;
		uint32_t budget = 32;
		if (r != NONE) {
			addTo(sum, r, 1, budget);
		}
		std::sort(sum.terms.begin(), sum.terms.end());
		size_t n = 0;
		for (const auto& term : sum.terms) {
			if (n != 0 && sum.terms[n - 1].first == term.first) {
				sum.terms[n - 1].second += term.second;
			} else {
				sum.terms[n++] = term;
			}
		}
		sum.terms.resize(n);
		std::erase_if(sum.terms, [](const auto& term) { return term.second == 0; });
		return sum;
	}

	/// Whether a step keeps the order of the accesses of columns `a`, which is written, and `b` to the same byte, when
	/// b starts `distance` bytes behind a and both go on by `a.perRow` bytes per row.
	[[nodiscard]] bool keepsOrder(const Range& a, const Range& b, bool bothWritten, int64_t distance) const {
		const int64_t stride = a.perRow, size = a.size, other = b.size;
		const int64_t step = stride * lanesPerStep_;
		if (distance >= step + other || distance <= -step - size) {
			return true; // no two rows of a step, whichever it is
		}
		// row q of a and row r of b share a byte if distance - size < (q - r) * stride < distance + other
		for (int64_t ahead = 1 - static_cast<int64_t>(lanesPerStep_); ahead < lanesPerStep_; ++ahead) {
			if (ahead * stride <= distance - size || ahead * stride >= distance + other) {
				continue;
			}
			// a step makes all loads first, then its stores one after the other
			if (bothWritten ? ahead > 0 : ahead < 0 || (ahead == 0 && distance != 0)) {
				return false;
			}
		}
		return true;
	}

	/// Two ranges, of which the first is written, and what must hold when the loop runs.
	struct Check {
		Range a, b;
		bool bothWritten = false;
		/// Columns that go on side by side: what matters is how far apart they start, not how long they are.
		bool together = false;
	};
	/// Collects the pairs of ranges that must not overlap (or some of them, if they are too many). False if two of them
	/// always do in a way that a vector loop does not keep: there is no point in checking that when the loop runs.
	bool findChecks() {
		checks_.clear();
		std::map<Ref, Sum> sums;
		const auto sum = [&](Ref base) -> const Sum& {
			const auto [it, fresh] = sums.try_emplace(base);
			if (fresh) {
				it->second = sumOf(base);
			}
			return it->second;
		};
		const auto same = [](const Range& a, const Range& b) {
			return a.base == b.base && a.perRow == b.perRow && a.size == b.size && a.perState == b.perState &&
			       a.state == b.state;
		};
		const auto add = [&](const Range& a, const Range& b, bool bothWritten) {
			// the same element in every row: the order within the row is kept
			if (same(a, b) && a.perState == 0) {
				return true;
			}
			const bool together = a.perState == 0 && b.perState == 0 && a.perRow == b.perRow && a.perRow == a.size;
			if (together) {
				const auto &from = sum(a.base), &to = sum(b.base);
				if (from.terms == to.terms) {
					return keepsOrder(a, b, bothWritten, static_cast<int64_t>(to.constant - from.constant));
				}
			}
			if (std::none_of(checks_.begin(), checks_.end(), [&](const Check& c) {
				    return (same(c.a, a) && same(c.b, b) && (c.bothWritten == bothWritten || !together)) ||
				           (same(c.a, b) && same(c.b, a) && !together);
			    })) {
				checks_.push_back({a, b, bothWritten, together});
			}
			return true;
		};
		for (size_t i = 0; i < stores_.size() && checks_.size() <= MAX_CHECKS; ++i) {
			for (size_t l = 0; l < loads_.size() && checks_.size() <= MAX_CHECKS; ++l) {
				if (!add(stores_[i], loads_[l], false)) {
					return false;
				}
			}
			for (size_t j = i + 1; j < stores_.size() && checks_.size() <= MAX_CHECKS; ++j) {
				if (!add(stores_[i], stores_[j], true)) {
					return false;
				}
			}
		}
		return true;
	}
	std::vector<Check> checks_;

	// ---- steps without a row -------------------------------------------------------------------------------------

	/// The cost of an instruction of a step, for `skipPays`: 1 for a simple one.
	[[nodiscard]] uint32_t costOf(const MInst& mi) const {
		if (static_cast<Op>(mi.inst.op) == Op::Call) {
			return 5;
		}
		if (mi.inst.op == simd::opcodeOf(VOp::Gather)) {
			return lanesPerStep_;
		}
		if (mi.inst.op == simd::opcodeOf(VOp::Scatter)) {
			return 2 * lanesPerStep_;
		}
		if (static_cast<Op>(mi.inst.op) == Op::Add && nir::isFloat(static_cast<TypeId>(mi.inst.type))) {
			return 4; // of an ordered sum: each addition waits for the one before
		}
		return mi.inst.op == simd::opcodeOf(VOp::StorePacked) ? 4 : 1;
	}

	/// Whether a step should test if it has a row before it does the `cost` that is left of it. `chance` is how likely
	/// a row passes, or null if nobody said.
	[[nodiscard]] bool skipPays(uint32_t cost, const double* chance) const {
		if (chance == nullptr) {
			// The original loop hardly takes any time for rows that a predictable branch drops. A step that costs more
			// than that has to be left early, or the vector loop loses when next to no row passes; at worst (about one
			// row in ten passes) the branch costs what it would in the original loop, which has one per row. A cheaper
			// step wins as it is, and always takes the same time.
			return cost >= 10;
		}
		// (a unit of `cost` is about half a cycle, as a CPU does a few of these at once)
		const double none = std::pow(1.0 - std::clamp(*chance, 0.0, 1.0), lanesPerStep_);
		return none * cost / 2 > 1.0 + 17.0 * std::min(none, 1.0 - none);
	}

	/// The masks to test in the middle of a step: if they have no row, the step has no effect and what is left of it
	/// can be skipped. The first is the one of a filter; of nested filters it is the innermost one that pays, which has
	/// no row most often. The others are the conflicts found ahead of it: a lane with one did not read what its row
	/// does, so the filter says nothing about the row. No masks if there is no such filter, or if skipping is not worth
	/// a branch that may be mispredicted. Fills `ahead` with the uids of the instructions that the masks need.
	std::vector<Ref> findSkip(Table<Ref, bool>& ahead) {
		std::vector<Ref> effects = stateMasks_;
		for (const auto& mi : writes_) {
			const bool masked =
			    mi.inst.op == simd::opcodeOf(VOp::StoreMasked) || mi.inst.op == simd::opcodeOf(VOp::StorePacked);
			effects.push_back(masked ? mi.inst.c : mi.inst.op == simd::opcodeOf(VOp::Scatter) ? mi.list[4] : NONE);
		}
		if (effects.empty() || std::find(effects.begin(), effects.end(), NONE) != effects.end()) {
			return {};
		}
		// the masks that `effects[0]` is the intersection of, itself included, the narrow ones first
		std::vector<Ref> candidates {effects[0]};
		for (size_t i = 0; i < candidates.size() && candidates.size() < 16; ++i) {
			if (const auto* parts = memory_.maskParts.find(candidates[i]); parts != nullptr && parts->op == VOp::BAnd) {
				for (const Ref part : {parts->a, parts->b}) {
					if (std::find(candidates.begin(), candidates.end(), part) == candidates.end()) {
						candidates.push_back(part);
					}
				}
			}
		}
		std::sort(candidates.begin(), candidates.end(), std::greater<>());
		for (const Ref mask : candidates) {
			if (!std::all_of(effects.begin(), effects.end(), [&](Ref m) { return within(m, mask); })) {
				continue;
			}
			std::vector<Ref> tested {mask}, conflicts;
			if (conflict_ != NONE) {
				conflicts.push_back(conflict_);
			}
			while (!conflicts.empty()) {
				const Ref conflict = conflicts.back();
				conflicts.pop_back();
				if (within(conflict, mask)) {
					continue; // of a lookup behind the filter
				}
				if (const auto* parts = memory_.maskParts.find(conflict); parts != nullptr && parts->op == VOp::BOr) {
					conflicts.insert(conflicts.end(), {parts->a, parts->b});
				} else {
					tested.push_back(conflict);
				}
			}
			ahead.clear();
			for (const Ref r : tested) {
				ahead.set(r, true);
			}
			bool found = false;
			uint32_t behind = 0;
			const auto walkBack = [&](const std::vector<MInst>& code) {
				for (size_t i = code.size(); i-- > 0;) {
					if (ahead.find(code[i].uid) == nullptr) {
						behind += costOf(code[i]);
						continue;
					}
					found |= code[i].uid == mask;
					forEachValue(code[i], [&](Ref r) {
						if (nir::isValueRef(r)) {
							ahead.set(r, true);
						}
					});
				}
			};
			walkBack(body_);
			walkBack(windowCode_);
			for (const auto& mi : writes_) {
				behind += costOf(mi);
			}
			if (!found) {
				continue; // computed ahead of the loop
			}
			if (skipPays(behind, memory_.chance.find(mask))) {
				return tested;
			}
		}
		return {};
	}

	// ---- the new blocks ------------------------------------------------------------------------------------------

	void build(std::vector<MBlock>& made) {
		e_.location = header_.terminator().location;
		e_.region = header_.terminator().region;
		MBlock checks, enter, step, exit;
		for (MBlock* b : {&checks, &enter, &step, &exit}) {
			b->uid = fn_.freshBlockUid();
		}
		const auto& jump = fn_.blocks[preheader_].terminator().list;
		const std::vector<Ref> initials(jump.begin() + 1, jump.end());

		const size_t countCode = once_.size();
		e_.at = &once_;
		const Ref start = wide(start_);
		const Ref end = e_.reserve(TypeId::I64); // defined below, when all that is computed once is known

		// the vector states: added up from 0, or a minimum that starts at the state
		for (auto& k : kept_) {
			if (k.sum == NONE) {
				continue;
			}
			const auto type = static_cast<TypeId>(header_.insts[k.k].inst.type);
			e_.at = &head_.insts;
			k.vectorArg = e_.blockArg(vectorOf(type));
			if (k.extreme) {
				constexpr std::array<uint8_t, 5> KEEPS {0, 2, 4, 2 | 8, 4 | 8};
				Ref take = vector(VOp::Cmp, maskType(), k.sum, k.vectorArg, 0, KEEPS[static_cast<size_t>(*k.extreme)]);
				take = maskAnd(k.extremeMask, take);
				k.vectorNext = vector(VOp::Select, vectorOf(type), take, k.sum, k.vectorArg);
			} else {
				k.vectorNext = vector(VOp::Add, vectorOf(type), k.vectorArg, k.sum);
			}
		}
		// into the loop
		std::vector<Ref> args {e_.i64(0)};
		for (const auto& k : kept_) {
			args.push_back(initials[k.k]);
		}
		for (const auto& k : kept_) {
			if (k.sum != NONE) {
				const auto type = static_cast<TypeId>(header_.insts[k.k].inst.type);
				args.push_back(k.extreme ? splat(initials[k.k]) : splat(type, 0));
			}
		}
		const bool hasChecks = decide(checks, enter.uid, start, end, countCode);
		enter.insts = std::move(splats_);
		e_.at = &enter.insts;
		e_.br(head_.uid, args);

		e_.at = &head_.insts;
		// `end` is a multiple of a step. (LLVM needs a fifth less time for the number of steps than with a `<`.)
		const Ref more = e_.cmp(1, row_, end);
		e_.condbr(more, step.uid, {}, exit.uid, {}, 0.98);

		// a step
		MBlock* current = &step;
		MBlock work, commit;
		Table<Ref, bool> ahead;
		const std::vector<Ref> passing = findSkip(ahead);
		Ref nextRow = NONE;
		if (!passing.empty()) {
			work.uid = fn_.freshBlockUid();
			for (auto* code : {&windowCode_, &body_}) {
				for (auto& mi : *code) {
					(ahead.find(mi.uid) != nullptr ? step : work).insts.push_back(std::move(mi));
				}
			}
			e_.at = &step.insts;
			nextRow = e_.add(row_, e_.i64(lanesPerStep_));
			std::vector<Ref> same {nextRow};
			for (const auto& k : kept_) {
				same.push_back(state_[k.k]);
			}
			for (const auto& k : kept_) {
				if (k.sum != NONE) {
					same.push_back(k.vectorArg);
				}
			}
			Ref rows = passing[0];
			for (size_t i = 1; i < passing.size(); ++i) {
				rows = e_.vop(VOp::BOr, maskType(), rows, passing[i]);
			}
			e_.condbr(e_.vop(VOp::Any, TypeId::Bool, rows), work.uid, {}, head_.uid, same, 0.5);
			current = &work;
			found_.skip = true;
		} else {
			step.insts = std::move(windowCode_);
			std::move(body_.begin(), body_.end(), std::back_inserter(step.insts));
		}
		if (conflict_ != NONE) {
			commit.uid = fn_.freshBlockUid();
			e_.at = &current->insts;
			const Ref any = e_.vop(VOp::Any, TypeId::Bool, conflict_);
			e_.condbr(any, exit.uid, {}, commit.uid, {}, 0.001);
			current = &commit;
		}
		std::move(writes_.begin(), writes_.end(), std::back_inserter(current->insts));
		e_.at = &current->insts;
		if (nextRow == NONE) {
			nextRow = e_.add(row_, e_.i64(lanesPerStep_));
		}
		std::vector<Ref> list {nextRow};
		for (const auto& k : kept_) {
			list.push_back(k.next);
		}
		for (const auto& k : kept_) {
			if (k.sum != NONE) {
				list.push_back(k.vectorNext);
			}
		}
		e_.br(head_.uid, list);

		// out of the loop: the vector states to scalars, then on with the original loop
		e_.at = &exit.insts;
		std::vector<Ref> left;
		for (const auto& k : kept_) {
			Ref s = state_[k.k];
			const auto type = static_cast<TypeId>(header_.insts[k.k].inst.type);
			if (k.sum != NONE) {
				const auto how = k.extreme.value_or(Reduction::Add);
				const Ref r = e_.vop(VOp::Reduce, elemOf(type), k.vectorArg, 0, 0, static_cast<uint8_t>(how));
				// (the vector of a minimum started at the state)
				s = k.extreme ? (type == TypeId::Ptr ? e_.op(Op::Cast, type, r, 0, 0, 11) : r) : e_.add(s, r);
			}
			left.push_back(s);
		}
		e_.vop(VOp::End, TypeId::Void, 0);
		std::vector<Ref> onward(arguments_, NONE);
		const Ref at = e_.add(start, row_);
		const auto counterType = static_cast<TypeId>(header_.insts[counter_].inst.type);
		onward[counter_] = counterType == TypeId::I64 ? at : e_.cast(at, counterType, 2);
		for (const auto& [k, by] : induction_) {
			const Ref offset = e_.mul(row_, e_.i64(by));
			onward[k] = e_.add(initials[k], offset);
		}
		for (size_t i = 0; i < kept_.size(); ++i) {
			onward[kept_[i].k] = left[i];
		}
		e_.br(header_.uid, onward);

		if (hasChecks) {
			made.push_back(std::move(checks));
		}
		made.push_back(std::move(enter));
		made.push_back(std::move(head_));
		made.push_back(std::move(step));
		if (!passing.empty()) {
			made.push_back(std::move(work));
		}
		if (conflict_ != NONE) {
			made.push_back(std::move(commit));
		}
		made.push_back(std::move(exit));

		// the original loop runs a few rows now
		auto& t = fn_.blocks[loop_.header].terminator();
		const double stay = lanesPerStep_ / 2.0 / (lanesPerStep_ / 2.0 + 1.0);
		t.list[0] = static_cast<uint32_t>((bodyOnTrue_ ? stay : 1.0 - stay) * 4294967294.0);
	}

	/// A counter or bound as an i64, in the code that is computed once.
	Ref wide(Ref r) {
		return e_.typeOf(r) == TypeId::I64
		           ? r
		           : once([&] { return e_.cast(r, TypeId::I64, unsignedCounter_ ? uint8_t(1) : uint8_t(0)); });
	}

	/// Ends the preheader: computes how many rows the vector loop does (as `end`) and goes to the original loop if it
	/// is not a step, before anything else: a call with a few rows should cost what it did. The block `checks` computes
	/// the rest that is needed once, which may read memory as the first row does, and the overlap checks. The code
	/// from `countCode` on in `once_` computes the number of rows. Returns whether the block `checks` is used.
	bool decide(MBlock& checks, uint32_t enter, Ref start, Ref end, size_t countCode) {
		auto& pre = fn_.blocks[preheader_].insts;
		const std::vector<Ref> initials(pre.back().list.begin() + 1, pre.back().list.end());
		const uint8_t less = unsignedCounter_ ? 2 | 8 : 2;
		e_.at = &once_;
		const Ref n = wide(boundRef_);
		const Ref some = e_.cmp(less, start, n);
		const Ref difference = e_.isConst(start, 0) ? n : e_.op(Op::Sub, TypeId::I64, n, start);
		const Ref rows = e_.select(some, difference, e_.i64(0));
		e_.op(Op::BAnd, TypeId::I64, rows, e_.i64(-static_cast<int64_t>(lanesPerStep_)));
		once_.back().uid = end;
		// (a difference of more than 2^63 is negative: the original loop)
		const Ref enough = e_.cmp(4, end, e_.i64(0));

		const auto at = [&](size_t i) {
			return std::make_move_iterator(once_.begin() + static_cast<std::ptrdiff_t>(i));
		};
		const size_t checkCode = once_.size();
		const Ref disjoint = cursorsFit(config_.noOverlap ? NONE : emitChecks(end), end);
		const bool more = headerOnce_ != countCode || once_.size() != checkCode;
		pre.pop_back();
		pre.insert(pre.end(), at(0), at(headerOnce_));
		pre.insert(pre.end(), at(countCode), at(checkCode));
		e_.at = &pre;
		e_.condbr(enough, more ? checks.uid : enter, {}, header_.uid, initials, 0.97);
		if (more) {
			checks.insts.insert(checks.insts.end(), at(headerOnce_), at(countCode));
			checks.insts.insert(checks.insts.end(), at(checkCode), at(once_.size()));
			e_.at = &checks.insts;
			if (disjoint == NONE) {
				e_.br(enter);
			} else {
				e_.condbr(disjoint, enter, {}, header_.uid, initials, 0.97);
			}
		}
		return more;
	}

	/// `ok`, and that no cursor of 32 bits overflows if it advances for each of the rows.
	Ref cursorsFit(Ref ok, Ref rows) {
		for (const auto& [state, kind] : narrowCursors_) {
			const int64_t largest = kind == static_cast<uint8_t>(nir::CastKind::Zext)
			                            ? int64_t(std::numeric_limits<uint32_t>::max())
			                            : int64_t(std::numeric_limits<int32_t>::max());
			const Ref first = wideCursor(initial(state), state, once_);
			const Ref last = minus(e_.i64(largest), rows);
			const Ref fits = once([&] { return e_.cmp(3, first, last); });
			ok = ok == NONE ? fits : once([&] { return e_.both(ok, fits); });
		}
		return ok;
	}

	Ref minus(Ref x, Ref y) {
		return e_.isConst(y, 0) ? x : once([&] { return e_.op(Op::Sub, TypeId::I64, x, y); });
	}
	/// Whether no range that the loop writes overlaps another in a way that matters, as a bool.
	Ref emitChecks(Ref rows) {
		Ref ok = e_.constant(TypeId::Bool, 1);
		const auto require = [&](Ref x, Ref atLeast) {
			const Ref holds = once([&] { return e_.cmp(5 | 8, x, atLeast); });
			ok = once([&] { return e_.both(ok, holds); });
		};
		const auto start = [&](const Range& r) {
			return r.base == NONE ? e_.i64(0) : asInt(r.base);
		};
		for (const auto& c : checks_) {
			if (c.together) {
				// Row q of a, which is written, and row r of b share a byte if |a - b + (q - r) * stride| < size. That
				// matters if q < r are rows of one step and b is read, as a step reads before it writes: a - b is then
				// between 0 and a step. If b is written as well, it matters for q > r: b - a is. (As unsigned numbers;
				// this holds as well for ranges that lie across address 0.)
				const Ref distance = c.bothWritten ? minus(start(c.b), start(c.a)) : minus(start(c.a), start(c.b));
				const int64_t step = int64_t(c.a.perRow) * (lanesPerStep_ - 1) + c.b.size;
				// a row that reads a part of what it has written: a - b is above -size
				const int64_t before = !c.bothWritten && c.b.behindStore ? int64_t(c.a.size) - 1 : 0;
				const Ref from = once([&] { return e_.add(distance, e_.i64(before)); });
				require(from, e_.i64(step + before));
				continue;
			}
			// two pieces of the circle of the addresses: from the end of x on, y starts early enough to end before x
			const auto x = pieceOf(c.a, rows), y = pieceOf(c.b, rows);
			const Ref fromEnd = minus(minus(y.first, x.first), x.second);
			const Ref lengths = once([&] { return e_.add(x.second, y.second); });
			require(once([&] { return e_.op(Op::Sub, TypeId::I64, e_.i64(0), lengths); }), fromEnd);
		}
		return ok;
	}

	/// The first address of a range that `rows` rows use, and its length.
	std::pair<Ref, Ref> pieceOf(const Range& r, Ref rows) {
		const Ref from = r.base == NONE ? e_.i64(0) : asInt(r.base);
		if (r.perState != 0) {
			const Ref cursor = asInt(wideCursor(initial(r.state), r.state, once_));
			const Ref offset = once([&] { return e_.mul(cursor, e_.i64(r.perState)); });
			return {once([&] { return e_.add(from, offset); }), once([&] { return e_.mul(rows, e_.i64(r.size)); })};
		}
		if (r.perRow == 0) {
			return {from, e_.i64(r.size)};
		}
		const int64_t stride = r.perRow < 0 ? -r.perRow : r.perRow;
		const Ref span = once([&] { return e_.mul(rows, e_.i64(stride)); });
		if (r.perRow > 0) {
			// (a stride below the size reads past its last step)
			const int64_t past = std::max<int64_t>(0, static_cast<int64_t>(r.size) - stride);
			return {from, once([&] { return e_.add(span, e_.i64(past)); })};
		}
		return {minus(from, span), once([&] { return e_.add(span, e_.i64(r.size)); })};
	}
};

class VectorizePass final : public Pass {
public:
	explicit VectorizePass(VectorizeConfig config) : config_(config) {
	}
	[[nodiscard]] std::string_view name() const override {
		return "vectorize";
	}

	std::optional<nir::Module> run(const nir::Module& in, PassContext& context) override {
		if (config_.target.bytes == 0) {
			return std::nullopt;
		}
		auto out = copyForRewrite(in);
		uint64_t total = 0;
		for (uint32_t f = 0; f < in.functions.size(); ++f) {
			auto fn = decode(in, f);
			total += vectorizeLoops(fn, in, out, context);
			encode(fn, out);
		}
		if (total == 0) {
			return std::nullopt;
		}
		context.changes = total;
		return out;
	}

private:
	VectorizeConfig config_;

	/// Makes a branch on a constant a jump and drops the blocks that only the other edge reached. Traced code has such
	/// branches (a flag for `break` that no row sets), and a loop would look as if it had an early exit. Returns
	/// whether there was one.
	static bool foldConstantBranches(MutableFunction& fn, const nir::Module& in) {
		bool changed = false;
		for (auto& block : fn.blocks) {
			auto& t = block.terminator();
			if (static_cast<Op>(t.inst.op) != Op::CondBr || !nir::isConstRef(t.inst.a)) {
				continue;
			}
			// [prob, n, n arguments, block, m, m arguments]
			const uint32_t yesArgs = t.list[1];
			const bool taken = in.consts.record(t.inst.a).bits != 0;
			const uint32_t target = taken ? t.inst.b : nir::condBrList(t.list).falseBlock();
			const auto count = t.list.begin() + (taken ? 1 : 3 + yesArgs);
			std::vector<uint32_t> list(count, count + 1 + *count);
			t.inst = nir::Inst {static_cast<uint16_t>(Op::Br), t.inst.type, 0, target, 0, 0};
			t.list = std::move(list);
			changed = true;
		}
		if (!changed) {
			return false;
		}
		const Cfg cfg(fn);
		std::vector<MBlock> kept;
		for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
			if (cfg.reachable(b) || fn.blocks[b].isPad()) {
				kept.push_back(std::move(fn.blocks[b]));
			}
		}
		fn.blocks = std::move(kept);
		return true;
	}

	/// The loops without a loop in them, in layout order.
	static std::vector<uint32_t> innermost(const LoopNest& nest) {
		std::vector<char> outer(nest.loops.size(), 0);
		for (const auto& loop : nest.loops) {
			if (loop.parent != NONE) {
				outer[loop.parent] = 1;
			}
		}
		std::vector<uint32_t> found;
		for (uint32_t l = 0; l < nest.loops.size(); ++l) {
			if (outer[l] == 0) {
				found.push_back(l);
			}
		}
		std::sort(found.begin(), found.end(),
		          [&](uint32_t a, uint32_t b) { return nest.loops[a].header < nest.loops[b].header; });
		return found;
	}

	uint64_t vectorizeLoops(MutableFunction& fn, const nir::Module& in, nir::Module& out, PassContext& context) {
		const bool folded = foldConstantBranches(fn, in);
		auto cfg = std::make_unique<Cfg>(fn);
		auto nest = std::make_unique<LoopNest>(*cfg);
		auto inner = innermost(*nest);
		// What the author of a loop said about it decides first (13 §4.3.1). A loop that is no candidate is not
		// touched: it gets no place ahead of it either.
		const auto said = [&](uint32_t l) {
			return fn.blocks[nest->loops[l].header].loop;
		};
		const auto refused = [&](uint32_t l) {
			return (said(l) & nir::LOOP_VECTORIZE_MASK) == nir::LOOP_NO_VECTORIZE;
		};
		const auto candidate = [&](uint32_t l) {
			return !refused(l) && (config_.everyLoop || (said(l) & nir::LOOP_VECTORIZE_MASK) == nir::LOOP_VECTORIZE);
		};
		if (std::none_of(inner.begin(), inner.end(), [&](uint32_t l) { return candidate(l) || refused(l); })) {
			return 0; // nothing to do and nothing to report
		}
		// a place ahead of every loop first, because a new block changes the graph
		std::map<uint32_t, uint32_t> preheaders; // by the uid of the header
		const size_t before = fn.blocks.size();
		Preheaders places(fn, *nest);
		for (const uint32_t l : inner) {
			if (candidate(l) && places.possible(l)) {
				const uint32_t place = places.of(l);
				preheaders[fn.blocks[nest->loops[l].header].uid] = fn.blocks[place].uid;
			}
		}
		if (fn.blocks.size() != before) {
			places.place();
			cfg = std::make_unique<Cfg>(fn);
			nest = std::make_unique<LoopNest>(*cfg);
			inner = innermost(*nest);
		}
		// a vector loop changes no other loop, so all of them go in at the end
		const std::string function(in.name(fn.record.nameId));
		const auto blockIndex = fn.blockIndex();
		InstEmitter emitter(out, fn);
		Memory memory;
		std::map<uint32_t, std::vector<MBlock>> blocks; // by the uid of the header they go ahead of
		for (const uint32_t l : inner) {
			const uint32_t header = fn.blocks[nest->loops[l].header].uid;
			const auto preheader = preheaders.find(header);
			std::set<std::string> reasons;
			std::string summary;
			std::vector<MBlock> made;
			if (!candidate(l)) {
				if (!refused(l)) {
					continue; // nobody asked: no decision to report
				}
				reasons.insert("its author keeps it scalar");
			} else if (preheader == preheaders.end()) {
				reasons.insert("no place ahead of the loop");
			} else {
				auto config = config_;
				config.noOverlap |= (said(l) & nir::LOOP_NO_OVERLAP) != 0;
				LoopVectorizer vectorizer(fn, in, emitter, config, *cfg, *nest, l, preheader->second, blockIndex,
				                          memory);
				if (vectorizer.run(made)) {
					summary = vectorizer.summary();
					// The loop that is left does the last rows. What was promised about it still holds; what was
					// wished for it was wished for the loop that the vector loop now is.
					fn.blocks[nest->loops[l].header].loop &= nir::LOOP_NO_OVERLAP;
				}
				reasons = vectorizer.reasons();
			}
			if (context.notes != nullptr) {
				std::string note =
				    "vectorize: @" + function + " loop ^b" + std::to_string(nest->loops[l].header) + ": ";
				if (reasons.empty()) {
					note += "vectorized, " + summary;
				} else {
					note += "not vectorized:";
					for (const auto& r : reasons) {
						note += " " + r + ";";
					}
					note.pop_back();
				}
				context.notes->push_back(note);
			}
			if (!made.empty()) {
				blocks[header] = std::move(made);
			}
		}
		if (blocks.empty()) {
			return 0;
		}
		std::vector<MBlock> all;
		for (auto& block : fn.blocks) {
			if (const auto it = blocks.find(block.uid); it != blocks.end()) {
				std::move(it->second.begin(), it->second.end(), std::back_inserter(all));
			}
			all.push_back(std::move(block));
		}
		fn.blocks = std::move(all);
		if (folded) {
			layoutBlocks(fn); // (the new blocks are in order where they are)
		}
		return blocks.size();
	}
};

} // namespace

std::unique_ptr<Pass> makeVectorizePass(VectorizeConfig config) {
	return std::make_unique<VectorizePass>(config);
}

} // namespace nautilus::simd
