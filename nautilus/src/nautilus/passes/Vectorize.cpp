#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/InstEmitter.hpp"
#include "nautilus/passes/Passes.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <functional>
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
// in order (from a buffer on the stack, `Buffers`), and an append writes only the rows it keeps.
//
// Stores are made after all loads of a step. That keeps the order of every pair of accesses to the same byte: ranges
// that are written are checked against all others ahead of the loop, and a gather, whose addresses are known only in
// the step, is checked against what the step writes; if it reads any of that, the original loop takes over at this row.

namespace nautilus::passes {

using ext::vec::Reduction;
using ext::vec::VOp;
using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;

namespace {

/// Loops that are larger, or that need more range checks, are left alone.
constexpr size_t MAX_LOOP_INSTS = 1024, MAX_CHECKS = 64;
/// The number of rows times the bytes from one to the next must not overflow in the overlap checks.
constexpr int64_t MAX_STRIDE = 1 << 20;
/// The values a buffer of an ordered float sum holds when it is emptied.
constexpr uint32_t BUFFER_ROWS = 64;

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
};

/// The address of an access that is not a column: equal keys are equal addresses in every row.
using AddressKey = std::tuple<Ref, int64_t, std::vector<Ref>>;

struct Found {
	bool filter = false, append = false, gather = false, column = false, orderedSum = false, filteredSum = false,
	     groups = false, buffers = false, calls = false;
	size_t checks = 0;
};

class LoopVectorizer {
public:
	LoopVectorizer(MutableFunction& fn, const nir::Module& m, InstEmitter& e, const VectorizeConfig& config,
	               const Cfg& cfg, const Loop& loop, uint32_t preheader)
	    : fn_(fn), m_(m), e_(e), config_(config), cfg_(cfg), loop_(loop), index_(fn.blockIndex()),
	      header_(fn.blocks[loop.header]), preheader_(index_[preheader]) {
	}

	/// Appends the blocks of the vector loop to `made`; false with the reasons if the loop is left alone.
	bool run(std::vector<MBlock>& made) {
		if (!findCounter() || !supported()) {
			return false;
		}
		// the first round finds the widest value of a row and the ranges that are written
		lanesPerStep_ = std::max(config_.target.bytes / 8, 2u);
		if (!recognize()) {
			return false;
		}
		// a float sum is added up value by value beside the vectors, and that is up to 1.7 times slower while a CPU
		// works on 64-byte vectors
		const uint32_t bytes = found_.orderedSum ? std::min(config_.target.bytes, 32u) : config_.target.bytes;
		lanesPerStep_ = std::min(bytes / std::max(widest_, 4u), ext::vec::MAX_LANES);
		windows_ = config_.noOverlap || !found_.gather ? 0 : stores_.size();
		if (!recognize()) {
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
		add(found_.buffers, "ordered float sum");
		add(found_.calls, "calls per row");
		if (found_.checks != 0) {
			s += ", " + std::to_string(found_.checks) + " overlap checks";
		}
		if (windows_ != 0) {
			s += ", conflict checks";
		}
		return s;
	}

private:
	MutableFunction& fn_;
	const nir::Module& m_;
	InstEmitter& e_;
	const VectorizeConfig& config_;
	const Cfg& cfg_;
	const Loop& loop_;
	std::vector<uint32_t> index_;
	const MBlock& header_;
	uint32_t preheader_;

	std::set<std::string> reasons_;
	Found found_;

	// the counter: header argument `counter_` runs from `start_` while it is less than `bound_`
	uint32_t counter_ = NONE;
	Ref bound_ = NONE, start_ = NONE;
	bool unsignedCounter_ = false, bodyOnTrue_ = true;
	uint32_t compare_ = NONE; ///< the compare of the header

	uint32_t lanesPerStep_ = 0, widest_ = 0;
	size_t windows_ = 0;

	// the code of one round
	std::vector<MInst> once_, splats_, windowCode_, body_, writes_;
	MBlock head_;
	Ref row_ = NONE;
	std::vector<Ref> state_; ///< per header argument: the argument of the vector loop
	std::map<std::tuple<const void*, uint16_t, uint8_t, uint8_t, uint32_t, uint32_t, uint32_t>, Ref> known_;
	std::map<uint32_t, Val> val_;
	std::map<uint32_t, int64_t> induction_;
	struct MaskParts {
		VOp op;
		Ref a, b;
	};
	std::map<Ref, MaskParts> maskParts_;         ///< the masks that maskAnd and maskOr have made
	std::map<std::pair<Ref, Ref>, bool> within_; ///< the answers of within()
	std::map<Ref, Ref> oneIf_;                   ///< an integer vector that is 1 where the mask is set, else 0
	std::map<Ref, std::pair<Ref, Ref>> valueIf_; ///< a float vector that is a value where the mask is set, else +0
	std::map<Ref, AddressKey> gathered_;         ///< a gathered vector and where it comes from
	std::map<Ref, std::pair<Ref, Ref>> sum_;     ///< a vector and the two it is the sum of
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
		if (nir::isValueRef(r)) {
			for (const uint32_t b : loop_.body) {
				for (const auto& mi : fn_.blocks[b].insts) {
					if (mi.uid == r) {
						return &mi;
					}
				}
			}
		}
		return nullptr;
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
		const uint32_t no = index_[t.list[2 + t.list[1]]], yes = index_[t.inst.b];
		if (loop_.inBody[yes] == loop_.inBody[no]) {
			reasons_.insert(notCounted);
			return false;
		}
		for (const uint32_t b : loop_.body) {
			for (const uint32_t s : cfg_.succs[b]) {
				if (!loop_.inBody[s] && b != loop_.header) {
					reasons_.insert("leaves the loop early");
					return false;
				}
			}
		}
		bodyOnTrue_ = loop_.inBody[yes] != 0;
		const MInst* cmp = definition(t.inst.a);
		if (cmp == nullptr || static_cast<Op>(cmp->inst.op) != Op::Cmp || cmp->inst.a == NONE) {
			reasons_.insert(notCounted);
			return false;
		}
		compare_ = cmp->uid;
		// the predicate under which the body runs, with the counter on the left
		constexpr std::array<uint8_t, 6> NEGATED {1, 0, 5, 4, 3, 2}, SWAPPED {0, 1, 4, 5, 2, 3};
		uint8_t predicate = cmp->inst.flags & 7;
		if (!bodyOnTrue_) {
			predicate = NEGATED[predicate];
		}
		for (const bool swapped : {false, true}) {
			const Ref counter = swapped ? cmp->inst.b : cmp->inst.a, bound = swapped ? cmp->inst.a : cmp->inst.b;
			const uint8_t p = swapped ? SWAPPED[predicate] : predicate;
			for (uint32_t k = 0; k < header_.argCount(); ++k) {
				const auto type = static_cast<TypeId>(header_.insts[k].inst.type);
				int64_t step = 0;
				if (header_.insts[k].uid != counter || (type != TypeId::I64 && type != TypeId::I32) ||
				    (p != 2 && p != 1) || !advances(k, step) || step != 1) {
					continue;
				}
				counter_ = k;
				bound_ = bound;
				start_ = initial(k);
				unsignedCounter_ = (cmp->inst.flags & 8) != 0 || p == 1;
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
			const auto [it, fresh] = known_.try_emplace({&where, i.op, i.type, i.flags, i.a, i.b, i.c}, r);
			if (!fresh) {
				where.pop_back();
				r = it->second;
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
		}
		return ext::vec::typeOf(elem, lanesPerStep_);
	}
	TypeId maskType() const {
		return ext::vec::maskOf(lanesPerStep_);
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
		maskParts_[m] = {VOp::BAnd, a, b};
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
		maskParts_[m] = {VOp::BOr, a, b};
		return m;
	}
	/// Whether the way the masks were made shows that every row of `a` is one of `b`. An update under a few filters
	/// passes a join per filter, and most of what the joins would do to its mask is nothing.
	bool within(Ref a, Ref b) {
		if (a == b) {
			return true;
		}
		const auto [known, fresh] = within_.try_emplace(std::pair(a, b), false);
		if (!fresh) {
			return known->second;
		}
		bool is = false;
		if (const auto it = maskParts_.find(b); it != maskParts_.end() && it->second.op == VOp::BOr) {
			is = within(a, it->second.a) || within(a, it->second.b);
		}
		if (const auto it = maskParts_.find(a); !is && it != maskParts_.end()) {
			const auto& [op, x, y] = it->second;
			is = op == VOp::BAnd ? within(x, b) || within(y, b) : within(x, b) && within(y, b);
		}
		return within_[std::pair(a, b)] = is;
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
		known_.clear();
		val_.clear();
		induction_.clear();
		maskParts_.clear();
		within_.clear();
		oneIf_.clear();
		valueIf_.clear();
		gathered_.clear();
		sum_.clear();
		loads_.clear();
		stores_.clear();
		appendMask_.clear();
		window_.clear();
		updated_.clear();
		lateLoads_.clear();
		next_.clear();
		found_ = {};
		conflict_ = NONE;
		widest_ = 0;
		for (size_t i = 0; i < windows_; ++i) {
			window_.push_back(e_.reserve(TypeId::I64));
		}

		head_ = {};
		head_.uid = fn_.freshBlockUid();
		e_.at = &head_.insts;
		e_.location = e_.region = NONE;
		row_ = e_.blockArg(TypeId::I64);
		state_.assign(header_.argCount(), NONE);
		for (uint32_t k = 0; k < header_.argCount(); ++k) {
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
			val_[uid] = v;
		}
		walk();
		if (!reasons_.empty()) {
			return false;
		}
		finishStates();
		removeDead();
		judge();
		return reasons_.empty();
	}

	Val valueOf(Ref r) const {
		const auto it = nir::isValueRef(r) ? val_.find(r) : val_.end();
		// what the loop does not define is the same for all rows
		return it != val_.end() ? it->second : uniform(r, e_.typeOf(r));
	}

	struct Edge {
		Ref mask;
		std::vector<Val> args;
	};

	/// The blocks of the body in execution order, each under the mask of the rows that reach it.
	void walk() {
		std::map<uint32_t, Ref> mask;
		std::map<uint32_t, std::vector<Edge>> edges;
		const uint32_t latch = loop_.latches[0];
		mask[loop_.header] = NONE;
		for (const uint32_t b : cfg_.rpo) {
			if (!loop_.inBody[b]) {
				continue;
			}
			const auto& block = fn_.blocks[b];
			if (b != loop_.header) {
				const auto& in = edges[b];
				if (in.empty()) {
					continue; // the arm of a minimum or maximum
				}
				const uint32_t above = cfg_.idom[b];
				if (mask.count(above) != 0 && postdominates(b, above, latch)) {
					mask[b] = mask[above];
				} else {
					Ref m = in[0].mask;
					for (size_t i = 1; i < in.size(); ++i) {
						m = maskOr(m, in[i].mask);
					}
					mask[b] = m;
				}
				for (uint32_t k = 0; k < block.argCount(); ++k) {
					val_[block.insts[k].uid] = merge(in, k);
				}
			}
			for (const auto& mi : block.insts) {
				if (static_cast<Op>(mi.inst.op) == Op::BlockArg || &mi == &block.terminator()) {
					continue;
				}
				if (mi.uid == compare_) {
					boundRef_ = bound();
					// (its value is known in every row that runs)
					val_[mi.uid] = uniform(e_.constant(TypeId::Bool, bodyOnTrue_ ? 1 : 0), TypeId::Bool);
					continue;
				}
				e_.location = mi.location;
				e_.region = mi.region;
				row(mi, mask[b]);
				if (!reasons_.empty()) {
					return;
				}
			}
			if (b == loop_.header) {
				headerOnce_ = once_.size();
			}
			leave(b, mask[b], edges);
			if (!reasons_.empty()) {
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
	void leave(uint32_t b, Ref mask, std::map<uint32_t, std::vector<Edge>>& edges) {
		for (const uint32_t to : cfg_.succs[b]) {
			if (loop_.inBody[to] && to != loop_.header && cfg_.rpoNumber[to] <= cfg_.rpoNumber[b]) {
				bad("a cycle with two entries");
				return;
			}
		}
		const auto& t = fn_.blocks[b].terminator();
		const auto args = [&](const std::vector<uint32_t>& list, size_t at, size_t count) {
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
				edges[to].push_back({mask, args(t.list, 1, t.list[0])});
			}
			return;
		}
		if (static_cast<Op>(t.inst.op) != Op::CondBr) {
			bad("leaves the function");
			return;
		}
		const uint32_t count = t.list[1], yes = index_[t.inst.b], no = index_[t.list[2 + count]];
		const auto yesArgs = args(t.list, 2, count), noArgs = args(t.list, 4 + count, t.list[3 + count]);
		if (b == loop_.header) {
			edges[bodyOnTrue_ ? yes : no].push_back({NONE, bodyOnTrue_ ? yesArgs : noArgs});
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
				edges[yesTo].push_back({mask, std::move(yesValues)});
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
		edges[yes].push_back({yesMask, yesArgs});
		edges[no].push_back({noMask, noArgs});
	}

	/// Whether every path of a row from block `d` passes block `b`.
	bool postdominates(uint32_t b, uint32_t d, uint32_t latch) const {
		std::vector<uint32_t> work {d};
		std::set<uint32_t> seen;
		while (!work.empty()) {
			const uint32_t x = work.back();
			work.pop_back();
			if (x == b || !seen.insert(x).second) {
				continue;
			}
			if (x == latch) {
				return false;
			}
			for (const uint32_t s : cfg_.succs[x]) {
				if (loop_.inBody[s] && s != loop_.header) {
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
			val_[mi.uid] = std::move(v);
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
			if (!divisor || !nir::semantics::divisorIsAlwaysSafe((inst.flags & 1) != 0, type, *divisor)) {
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
			const uint8_t kind = inst.flags & 15;
			const bool counter = a.kind == Val::Linear && a.type == TypeId::I32;
			if (counter && kind <= 1) {
				// the counter stays below its bound, so widening it changes nothing, by its own sign or, if it starts
				// at 0 or above, by the other one
				const auto start = e_.constOf(start_);
				const bool positive = start && nir::semantics::sext(*start, e_.typeOf(start_)) >= 0;
				if ((kind == 1) == unsignedCounter_ || (kind == 1 && positive)) {
					return a;
				}
				bad("the counter is widened with another sign");
				return {};
			}
			if (kind == 2 && a.kind == Val::Linear && a.lanes.empty() && a.perState == 0 && type == TypeId::I32) {
				const Ref first = scalarPart(a);
				const Ref narrow = body([&] { return e_.cast(first, TypeId::I32, 2); });
				return lane(
				    vector(VOp::Step, vectorOf(type), narrow, static_cast<uint32_t>(static_cast<int32_t>(a.perRow))),
				    type);
			}
			if (kind == 10 || kind == 11) {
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
			sum_[r.ref] = {v[0], v[1]};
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
				return e_.op(op, type, a, b, 0, inst.flags & 1);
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
			return same(VOp::Shr, inst.flags & 1);
		case Op::Cmp: {
			if (from == TypeId::Bool) {
				for (Ref& x : v) {
					x = bytes(x);
				}
			}
			const bool isUnsigned = (inst.flags & 7) >= 2 && (from == TypeId::Bool || from == TypeId::Ptr);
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
					valueIf_[r.ref] = {v[0], v[1]};
				} else if (ops[1].kind == Val::Uniform && e_.isConst(ops[1].ref, 1)) {
					oneIf_[r.ref] = v[0];
				}
			}
			return r;
		}
		case Op::Cast: {
			const uint8_t kind = inst.flags & 15;
			if (from == TypeId::Bool) {
				if (kind > 1) {
					return bad("an unusual cast of a bool");
				}
				const Ref one = splat(type, kind == 1 ? 1 : ~uint64_t(0)), zero = splat(type, 0);
				const auto r = lane(vector(VOp::Select, vectorOf(type), v[0], one, zero), type);
				if (kind == 1) {
					oneIf_[r.ref] = v[0];
				}
				return r;
			}
			if (mask) {
				const Ref low = vector(VOp::BAnd, vectorOf(from), v[0], splat(from, 1));
				return lane(vector(VOp::Cmp, maskType(), low, splat(from, 0), 0, 1), type);
			}
			const auto r = lane(vector(VOp::Cast, vectorOf(type), v[0], 0, 0, kind), type);
			if (kind <= 1 && oneIf_.count(v[0]) != 0) {
				oneIf_[r.ref] = oneIf_[v[0]];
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
		if (!nir::attrsImply(callee.attrs, nir::GUARANTEE_MASK) || mi.list[1 + argc] != nir::NO_UNWIND) {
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
			if (op == Op::Cast && (mi.inst.flags & 15) >= 10) {
				return linear(ops[0]);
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
				if (const auto it = oneIf_.find(u.value); it != oneIf_.end()) {
					// `+ (c ? 1 : 0)` counts the rows where c holds
					u.mask = maskAnd(mask, it->second);
					u.uniform = true;
					u.value = e_.constant(by.type, minus ? ~uint64_t(0) : 1);
				} else if (minus) {
					u.value = isFloat ? vector(VOp::FNeg, vectorOf(type), u.value)
					                  : vector(VOp::Sub, vectorOf(type), splat(type, 0), u.value);
				} else if (const auto v = valueIf_.find(u.value);
				           v != valueIf_.end() && e_.isConst(initial(s.state), 0)) {
					// a sum that starts at +0 is never -0, so adding +0 for the other rows changes nothing
					u.mask = maskAnd(mask, v->second.first);
					u.value = v->second.second;
				}
			}
			s.updates.push_back(u);
			return s;
		}
		if (op == Op::Cmp && !nir::isFloat(ops[0].type) && ops[0].type != TypeId::Bool) {
			const bool stateLeft = ops[0].kind == Val::State;
			const Val& s = ops[stateLeft ? 0 : 1];
			const Val& v = ops[stateLeft ? 1 : 0];
			const uint8_t predicate = mi.inst.flags & 7;
			if (s.kind != Val::State || !s.updates.empty() || v.kind == Val::State || v.kind == Val::Compare ||
			    predicate < 2) {
				return bad("a state that is not a sum, minimum or maximum");
			}
			constexpr std::array<uint8_t, 6> SWAPPED {0, 1, 4, 5, 2, 3};
			Val r;
			r.kind = Val::Compare;
			r.state = s.state;
			r.ref = vectorFor(v);
			r.predicate =
			    (stateLeft ? SWAPPED[predicate] : predicate) | (s.type == TypeId::Ptr ? 8 : mi.inst.flags & 8);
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
			loads_.push_back({address.base, 0, size});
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
			v = vector(VOp::Gather, vectorOf(elem), asPtr(address.base), splat(TypeId::I64, 0), mask);
		} else if (address.lanes.empty() && address.perRow == size && address.base != NONE) {
			found_.column = true;
			const Range range {address.base, address.perRow, size};
			if (isStored(range)) {
				return bad("reads back what the row has stored");
			}
			loads_.push_back(range);
			const Ref p = column(address);
			v = mask == NONE ? vector(VOp::Load, vectorOf(elem), p) : vector(VOp::LoadMasked, vectorOf(elem), p, mask);
		} else {
			if (address.lanes.empty()) {
				loads_.push_back({address.base, address.perRow, size});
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
		const Ref v = vector(VOp::Gather, vectorOf(elem), base, offset, on);
		gathered_[v] = {address.base, address.perRow, address.lanes};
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
			found_.append = true;
			appendMask_.emplace_back(stores_.size(), mask);
			stores_.push_back({address.base, 0, size, address.perState, address.state});
			const Ref p = appendAddress(address.base, address.perState, state_[address.state], body_);
			write(VOp::StorePacked, p, v, mask == NONE ? everyRow() : mask);
			lastAppend_[stores_.size() - 1] = v;
			return;
		}
		if (address.lanes.empty() && address.perRow == size && address.base != NONE) {
			found_.column = true;
			stores_.push_back({address.base, address.perRow, size});
			const Ref p = column(address);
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
		found_.groups = true;
		const auto [base, offset] = offsets(address);
		if (offset == NONE) {
			return;
		}
		const AddressKey key {address.base, address.perRow, address.lanes};
		uint8_t add = 0;
		if (const auto it = sum_.find(v); it != sum_.end()) {
			const auto isOld = [&](Ref x) {
				const auto g = gathered_.find(x);
				return g != gathered_.end() && g->second == key;
			};
			if (isOld(it->second.first) || isOld(it->second.second)) {
				add = 1;
				v = isOld(it->second.first) ? it->second.second : it->second.first;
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
		e_.raw(ext::vec::opcodeOf(VOp::Scatter), TypeId::Void, add, 0, 0, 0,
		       {4, base, offset, v, mask == NONE ? everyRow() : mask});
		e_.at = before;
	}
	std::map<size_t, Ref> lastAppend_; ///< per append: the vector it writes

	/// base + cursor * perState, where the cursor may be a pointer itself.
	Ref appendAddress(Ref base, int64_t perState, Ref cursor, std::vector<MInst>& where) {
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
		int buffer = -1;  ///< an ordered float sum: the buffers with its values
		Ref value = NONE; ///< ... which are these
		Ref slot = NONE;  ///< ... in this buffer
		Ref vectorArg = NONE, vectorNext = NONE;
	};
	/// The float sums over the same rows: each has a buffer, and they share the number of values in it.
	struct Buffers {
		Ref mask = NONE;
		Ref countArg = NONE, countNext = NONE;
		std::vector<size_t> sums; ///< indices in kept_
	};
	std::vector<Kept> kept_;
	std::vector<Buffers> buffers_;

	void finishStates() {
		kept_.clear();
		buffers_.clear();
		for (uint32_t k = 0; k < header_.argCount(); ++k) {
			if (k == counter_ || induction_.count(k) != 0) {
				continue;
			}
			const Val& next = next_[k];
			const auto type = static_cast<TypeId>(header_.insts[k].inst.type);
			Kept keep;
			keep.k = k;
			keep.next = state_[k];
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
				if (u.extreme) {
					keep.extreme = u.reduction;
					keep.sum = u.value;
					keep.extremeMask = u.mask;
				} else if (isFloat) {
					found_.orderedSum = true;
					found_.filteredSum |= u.mask != NONE;
					size_t b = 0;
					while (b < buffers_.size() && buffers_[b].mask != u.mask) {
						++b;
					}
					if (b == buffers_.size()) {
						buffers_.emplace_back().mask = u.mask;
					}
					keep.buffer = static_cast<int>(b);
					keep.value = u.value;
					buffers_[b].sums.push_back(kept_.size());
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
					const Ref zero = splat(type, 0);
					const Ref v = u.mask == NONE ? u.value : vector(VOp::Select, vectorOf(type), u.mask, u.value, zero);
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
				p = appendAddress(s.base, s.perState, state_[s.state], windowCode_);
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
			const auto elem = ext::vec::shapeOf(e_.typeOf(v))->elem;
			const uint32_t last = lanesPerStep_ - 1;
			const Ref value = body([&] { return e_.vop(VOp::Extract, elem, v, last); });
			const Ref on = body([&] { return e_.vop(VOp::Extract, TypeId::Bool, kept, last); });
			const Ref count = countOf(kept);
			const Ref skipped = body([&] { return e_.cast(on, TypeId::I64, 1); });
			const Ref at = body([&] { return e_.op(Op::Sub, TypeId::I64, count, skipped); });
			const Ref offset = body([&] { return e_.mul(at, e_.i64(range.size)); });
			const Ref first = appendAddress(range.base, range.perState, state_[range.state], body_);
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
			if (mi.inst.op == ext::vec::opcodeOf(VOp::StorePacked) && skip-- == 0) {
				return mi;
			}
		}
		throw std::logic_error("an append without its store");
	}

	/// Drops what nothing reads: the old value of a group update, an offset that became an address.
	void removeDead() {
		std::set<Ref> used;
		const auto use = [&](const MInst& mi) {
			forEachValue(mi, [&](const Ref& r) { used.insert(r); });
		};
		std::for_each(writes_.begin(), writes_.end(), use);
		std::for_each(windowCode_.begin(), windowCode_.end(), use);
		for (const auto& k : kept_) {
			used.insert({k.next, k.sum, k.extremeMask, k.value});
		}
		for (const auto& b : buffers_) {
			used.insert(b.mask);
		}
		used.insert(conflict_);
		for (size_t i = body_.size(); i-- > 0;) {
			const auto& mi = body_[i];
			const bool effect = static_cast<Op>(mi.inst.op) == Op::Call;
			if (!effect && used.count(mi.uid) == 0) {
				body_.erase(body_.begin() + static_cast<std::ptrdiff_t>(i));
			} else {
				use(mi);
			}
		}
		std::for_each(body_.begin(), body_.end(), use);
		std::erase_if(splats_, [&](const MInst& mi) { return used.count(mi.uid) == 0; });
		for (const auto& mi : body_) {
			const auto g = gathered_.find(mi.uid);
			if (g != gathered_.end() && std::any_of(updated_.begin(), updated_.end(),
			                                        [&](const GroupUpdate& u) { return u.key == g->second; })) {
				bad("a row reads the group it updates");
			}
		}
		known_.clear(); // (some of it is gone)
	}

	/// Whether the vector loop pays, and whether the checks ahead of it can work.
	void judge() {
		if (!found_.column && !found_.gather && !found_.append && !found_.groups) {
			bad("reads and writes no columns");
			return;
		}
		if (!found_.groups && !found_.append && stores_.empty() &&
		    std::none_of(kept_.begin(), kept_.end(),
		                 [&](const Kept& k) { return k.next != state_[k.k] || k.sum != NONE; }) &&
		    !buffers_.empty() && !found_.filteredSum) {
			bad("only adds floats in row order, which vectors do not speed up");
			return;
		}
		if (config_.target.vectorizesItself && !found_.filter && !found_.append && !found_.gather && !found_.groups) {
			bad("a plain column loop, which the backend vectorizes");
			return;
		}
		if (windows_ != 0 && !found_.filter && !found_.append) {
			bad("lookups that would have to be checked against what the loop writes, and nothing else to gain");
			return;
		}
		if (config_.noOverlap) {
			return;
		}
		const auto far = [](const Range& range) {
			return range.perRow > MAX_STRIDE || range.perRow < -MAX_STRIDE;
		};
		if (std::any_of(loads_.begin(), loads_.end(), far) || std::any_of(stores_.begin(), stores_.end(), far)) {
			bad("a row is too far from the next one to check for overlaps");
			return;
		}
		found_.checks = checksNeeded().size();
		if (found_.checks > MAX_CHECKS) {
			bad("needs too many overlap checks");
		}
	}

	/// The pairs of ranges that must not overlap (or some of them, if they are too many).
	std::vector<std::pair<Range, Range>> checksNeeded() {
		std::vector<std::pair<Range, Range>> checks;
		const auto same = [](const Range& a, const Range& b) {
			return a.base == b.base && a.perRow == b.perRow && a.size == b.size && a.perState == b.perState &&
			       a.state == b.state;
		};
		const auto add = [&](const Range& a, const Range& b) {
			// the same element in every row: the order within the row is kept
			if (same(a, b) && a.perState == 0) {
				return;
			}
			if (std::none_of(checks.begin(), checks.end(), [&](const auto& c) {
				    return (same(c.first, a) && same(c.second, b)) || (same(c.first, b) && same(c.second, a));
			    })) {
				checks.emplace_back(a, b);
			}
		};
		for (size_t i = 0; i < stores_.size() && checks.size() <= MAX_CHECKS; ++i) {
			for (size_t l = 0; l < loads_.size() && checks.size() <= MAX_CHECKS; ++l) {
				add(stores_[i], loads_[l]);
			}
			for (size_t j = i + 1; j < stores_.size() && checks.size() <= MAX_CHECKS; ++j) {
				add(stores_[i], stores_[j]);
			}
		}
		return checks;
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
		for (auto& b : buffers_) {
			e_.at = &head_.insts;
			b.countArg = e_.blockArg(TypeId::I64);
			const Ref rowsKept = countOf(b.mask), from = b.countArg;
			b.countNext = body([&] { return e_.add(from, rowsKept); });
			for (const size_t s : b.sums) {
				auto& k = kept_[s];
				const auto type = static_cast<TypeId>(header_.insts[k.k].inst.type);
				// (a step more than the limit, and the padding)
				fn_.allocas.push_back({(BUFFER_ROWS + 2 * lanesPerStep_) * nir::sizeOf(type), 16});
				e_.at = &splats_;
				k.slot = e_.op(Op::Alloca, TypeId::Ptr, static_cast<uint32_t>(fn_.allocas.size() - 1));
				const Ref offset = body([&] { return e_.mul(from, e_.i64(nir::sizeOf(type))); });
				const Ref slot = k.slot, p = body([&] { return e_.add(slot, offset); });
				e_.at = &writes_;
				if (b.mask == NONE) {
					e_.vop(VOp::Store, TypeId::Void, p, k.value);
				} else {
					e_.vop(VOp::StorePacked, TypeId::Void, p, k.value, b.mask, ext::vec::PACKED_SPARE);
				}
			}
		}
		found_.buffers = !buffers_.empty();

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
		args.insert(args.end(), buffers_.size(), e_.i64(0));
		const bool hasChecks = decide(checks, enter.uid, start, end, countCode);
		enter.insts = std::move(splats_);
		e_.at = &enter.insts;
		e_.br(head_.uid, args);

		e_.at = &head_.insts;
		const Ref more = e_.cmp(2, row_, end);
		e_.condbr(more, step.uid, {}, exit.uid, {}, 0.98);

		// a step
		step.insts = std::move(windowCode_);
		std::move(body_.begin(), body_.end(), std::back_inserter(step.insts));
		std::vector<MBlock> tail;
		MBlock* current = &step;
		MBlock commit;
		if (conflict_ != NONE) {
			commit.uid = fn_.freshBlockUid();
			e_.at = &step.insts;
			const Ref any = e_.vop(VOp::Any, TypeId::Bool, conflict_);
			e_.condbr(any, exit.uid, {}, commit.uid, {}, 0.001);
			current = &commit;
		}
		std::move(writes_.begin(), writes_.end(), std::back_inserter(current->insts));
		e_.at = &current->insts;
		const Ref nextRow = e_.add(row_, e_.i64(lanesPerStep_));
		std::vector<Ref> sums, counts;
		for (const auto& k : kept_) {
			sums.push_back(k.next);
		}
		for (const auto& b : buffers_) {
			counts.push_back(b.countNext);
		}
		const auto again = [&](const std::vector<Ref>& scalars, const std::vector<Ref>& filled) {
			std::vector<Ref> list {nextRow};
			list.insert(list.end(), scalars.begin(), scalars.end());
			for (const auto& k : kept_) {
				if (k.sum != NONE) {
					list.push_back(k.vectorNext);
				}
			}
			list.insert(list.end(), filled.begin(), filled.end());
			e_.br(head_.uid, list);
		};
		if (buffers_.empty()) {
			again(sums, {});
		} else {
			// empty the buffers when one of them may not take another step
			Ref full = NONE;
			for (const Ref c : counts) {
				const Ref f = e_.cmp(5, c, e_.i64(BUFFER_ROWS));
				full = full == NONE ? f : e_.op(Op::Or, TypeId::Bool, full, f);
			}
			MBlock latch;
			latch.uid = fn_.freshBlockUid();
			e_.at = &latch.insts;
			std::vector<Ref> sumArgs, countArgs;
			for (const auto& k : kept_) {
				sumArgs.push_back(e_.blockArg(static_cast<TypeId>(header_.insts[k.k].inst.type)));
			}
			for (size_t i = 0; i < buffers_.size(); ++i) {
				countArgs.push_back(e_.blockArg(TypeId::I64));
			}
			again(sumArgs, countArgs);
			std::vector<Ref> unchanged = sums;
			unchanged.insert(unchanged.end(), counts.begin(), counts.end());
			const uint32_t drain = emitDrain(tail, true, sums, counts, [&](std::vector<Ref> after) {
				after.insert(after.end(), counts.size(), e_.i64(0));
				e_.br(latch.uid, after);
			});
			e_.at = &current->insts;
			e_.condbr(full, drain, {}, latch.uid, unchanged, static_cast<double>(lanesPerStep_) / BUFFER_ROWS);
			tail.push_back(std::move(latch));
		}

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
		std::vector<Ref> filled;
		for (const auto& b : buffers_) {
			filled.push_back(b.countArg);
		}
		padBuffers(filled); // while there are vectors
		e_.vop(VOp::End, TypeId::Void, 0);
		const auto toOriginal = [&](const std::vector<Ref>& states) {
			std::vector<Ref> list(header_.argCount(), NONE);
			const Ref at = e_.add(start, row_);
			const auto counterType = static_cast<TypeId>(header_.insts[counter_].inst.type);
			list[counter_] = counterType == TypeId::I64 ? at : e_.cast(at, counterType, 2);
			for (const auto& [k, by] : induction_) {
				const Ref offset = e_.mul(row_, e_.i64(by));
				list[k] = e_.add(initials[k], offset);
			}
			for (size_t i = 0; i < kept_.size(); ++i) {
				list[kept_[i].k] = states[i];
			}
			e_.br(header_.uid, list);
		};
		std::vector<MBlock> last;
		if (buffers_.empty()) {
			toOriginal(left);
		} else {
			const uint32_t drain =
			    emitDrain(last, false, left, filled, [&](const std::vector<Ref>& after) { toOriginal(after); });
			e_.at = &exit.insts;
			e_.br(drain);
		}

		if (hasChecks) {
			made.push_back(std::move(checks));
		}
		made.push_back(std::move(enter));
		made.push_back(std::move(head_));
		made.push_back(std::move(step));
		if (conflict_ != NONE) {
			made.push_back(std::move(commit));
		}
		std::move(tail.begin(), tail.end(), std::back_inserter(made));
		made.push_back(std::move(exit));
		std::move(last.begin(), last.end(), std::back_inserter(made));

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
		const Ref disjoint = config_.noOverlap ? NONE : emitChecks(end);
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

	/// Whether no range that the loop writes overlaps another, as a bool.
	Ref emitChecks(Ref rows) {
		Ref ok = e_.constant(TypeId::Bool, 1);
		std::map<std::tuple<Ref, int64_t, uint32_t, int64_t, uint32_t>, std::pair<Ref, Ref>> limits;
		const auto limitsOf = [&](const Range& r) {
			const auto [it, fresh] =
			    limits.try_emplace({r.base, r.perRow, r.size, r.perState, r.state}, std::pair(NONE, NONE));
			auto& known = it->second;
			if (!fresh) {
				return known;
			}
			known = limitsAt(r, rows);
			// (the rows that do not access it may lie across address 0)
			const auto [from, to] = known;
			const Ref forward = once([&] { return e_.cmp(3 | 8, from, to); });
			ok = once([&] { return e_.both(ok, forward); });
			return known;
		};
		for (const auto& [a, b] : checksNeeded()) {
			const auto x = limitsOf(a), y = limitsOf(b);
			const Ref before = once([&] { return e_.cmp(3 | 8, x.second, y.first); });
			const Ref after = once([&] { return e_.cmp(3 | 8, y.second, x.first); });
			const Ref apart = once([&] { return e_.op(Op::Or, TypeId::Bool, before, after); });
			ok = once([&] { return e_.both(ok, apart); });
		}
		return ok;
	}

	/// The first address of a range that `rows` rows use, and the one behind it.
	std::pair<Ref, Ref> limitsAt(const Range& r, Ref rows) {
		const Ref from = r.base == NONE ? e_.i64(0) : asInt(r.base), size = e_.i64(r.size);
		if (r.perState != 0) {
			const Ref cursor = asInt(initial(r.state));
			const Ref first =
			    once([&] { return e_.add(from, once([&] { return e_.mul(cursor, e_.i64(r.perState)); })); });
			const Ref length = once([&] { return e_.mul(rows, size); });
			return {first, once([&] { return e_.add(first, length); })};
		}
		if (r.perRow == 0) {
			return {from, once([&] { return e_.add(from, size); })};
		}
		// the first element to the end of the last one, in the order of the addresses
		const Ref span = once([&] { return e_.mul(rows, e_.i64(r.perRow)); });
		const Ref other = once([&] { return e_.add(from, span); });
		if (r.perRow > 0) {
			// (a stride below the size reads past its last step)
			const int64_t past = std::max<int64_t>(0, static_cast<int64_t>(r.size) - r.perRow);
			return {from, once([&] { return e_.add(other, e_.i64(past)); })};
		}
		return {other, once([&] { return e_.add(from, size); })};
	}

	/// The values that one round of the loop in `emitDrain` adds.
	[[nodiscard]] uint32_t drainRound() const {
		return std::min<uint32_t>(lanesPerStep_, 8);
	}

	/// Fills the last round of every buffer with -0.0, which changes no sum.
	void padBuffers(const std::vector<Ref>& counts) {
		for (size_t i = 0; i < buffers_.size(); ++i) {
			for (const size_t s : buffers_[i].sums) {
				const auto type = static_cast<TypeId>(header_.insts[kept_[s].k].inst.type);
				const Ref nothing = e_.constant(type, type == TypeId::F64 ? std::bit_cast<uint64_t>(-0.0)
				                                                          : std::bit_cast<uint32_t>(-0.0f));
				const Ref offset = e_.mul(counts[i], e_.i64(nir::sizeOf(type)));
				e_.vop(VOp::Store, TypeId::Void, e_.add(kept_[s].slot, offset),
				       e_.vop(VOp::Splat, vectorOf(type), nothing));
			}
		}
	}

	/// Loops that add the values of the buffers to `sums`, in order; `then` ends the last block with the new sums.
	/// Returns the block to enter. The buffers are padded (`padBuffers`), so a round adds several values without a
	/// branch, and the additions run while the CPU already does the next steps.
	template <class F>
	uint32_t emitDrain(std::vector<MBlock>& out, bool pad, std::vector<Ref> sums, const std::vector<Ref>& counts,
	                   F&& then) {
		std::vector<uint32_t> heads;
		for (size_t i = 0; i <= buffers_.size(); ++i) {
			heads.push_back(fn_.freshBlockUid());
		}
		MBlock entry;
		entry.uid = fn_.freshBlockUid();
		const uint32_t entered = entry.uid;
		const auto enterArgs = [&](size_t i) {
			std::vector<Ref> args;
			if (i < buffers_.size()) {
				args.push_back(e_.i64(0));
				for (const size_t s : buffers_[i].sums) {
					args.push_back(sums[s]);
				}
			}
			return args;
		};
		e_.at = &entry.insts;
		if (pad) {
			padBuffers(counts);
		}
		e_.br(heads[0], enterArgs(0));
		out.push_back(std::move(entry));
		for (size_t i = 0; i < buffers_.size(); ++i) {
			MBlock head, body;
			head.uid = heads[i];
			body.uid = fn_.freshBlockUid();
			e_.at = &head.insts;
			const Ref j = e_.blockArg(TypeId::I64);
			std::vector<Ref> running;
			for (const size_t s : buffers_[i].sums) {
				running.push_back(e_.blockArg(static_cast<TypeId>(header_.insts[kept_[s].k].inst.type)));
				sums[s] = running.back();
			}
			const Ref more = e_.cmp(2, j, counts[i]);
			e_.condbr(more, body.uid, {}, heads[i + 1], enterArgs(i + 1), 0.98);
			e_.at = &body.insts;
			std::vector<Ref> args {e_.add(j, e_.i64(drainRound()))};
			for (size_t s = 0; s < running.size(); ++s) {
				const auto type = e_.typeOf(running[s]);
				const Ref offset = e_.mul(j, e_.i64(nir::sizeOf(type)));
				const Ref first = e_.add(kept_[buffers_[i].sums[s]].slot, offset);
				Ref sum = running[s];
				for (uint32_t v = 0; v < drainRound(); ++v) {
					const Ref at = v == 0 ? first : e_.add(first, e_.i64(v * nir::sizeOf(type)));
					sum = e_.op(Op::Add, type, sum, e_.load(type, at));
				}
				args.push_back(sum);
			}
			e_.br(head.uid, args);
			out.push_back(std::move(head));
			out.push_back(std::move(body));
		}
		MBlock done;
		done.uid = heads.back();
		e_.at = &done.insts;
		then(sums);
		out.push_back(std::move(done));
		return entered;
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
	/// branches (a flag for `break` that no row sets), and a loop would look as if it had an early exit.
	static void foldConstantBranches(MutableFunction& fn, const nir::Module& in) {
		bool changed = false;
		for (auto& block : fn.blocks) {
			auto& t = block.terminator();
			if (static_cast<Op>(t.inst.op) != Op::CondBr || !nir::isConstRef(t.inst.a)) {
				continue;
			}
			// [prob, n, n arguments, block, m, m arguments]
			const uint32_t yesArgs = t.list[1];
			const bool taken = in.consts.record(t.inst.a).bits != 0;
			const uint32_t target = taken ? t.inst.b : t.list[2 + yesArgs];
			const auto count = t.list.begin() + (taken ? 1 : 3 + yesArgs);
			std::vector<uint32_t> list(count, count + 1 + *count);
			t.inst = nir::Inst {static_cast<uint16_t>(Op::Br), t.inst.type, 0, target, 0, 0};
			t.list = std::move(list);
			changed = true;
		}
		if (!changed) {
			return;
		}
		const Cfg cfg(fn);
		std::vector<MBlock> kept;
		for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
			if (cfg.reachable(b) || fn.blocks[b].isPad()) {
				kept.push_back(std::move(fn.blocks[b]));
			}
		}
		fn.blocks = std::move(kept);
	}

	/// The loops without a loop in them.
	static std::vector<const Loop*> innermost(const std::vector<Loop>& loops, size_t blocks) {
		std::vector<const Loop*> found;
		std::vector<char> taken(blocks, 0); // the loops come innermost first
		for (const auto& loop : loops) {
			if (std::none_of(loop.body.begin(), loop.body.end(), [&](uint32_t b) { return taken[b] != 0; })) {
				found.push_back(&loop);
			}
			for (const uint32_t b : loop.body) {
				taken[b] = 1;
			}
		}
		return found;
	}

	uint64_t vectorizeLoops(MutableFunction& fn, const nir::Module& in, nir::Module& out, PassContext& context) {
		foldConstantBranches(fn, in);
		auto cfg = std::make_unique<Cfg>(fn);
		auto loops = findLoops(*cfg);
		auto inner = innermost(loops, fn.blocks.size());
		// A place ahead of every loop first, because a new block changes the graph. From the last loop to the first: a
		// block that is put in shifts only the ones behind it.
		std::map<uint32_t, uint32_t> preheaders; // by the uid of the header
		std::sort(inner.begin(), inner.end(), [](const Loop* a, const Loop* b) { return a->header > b->header; });
		const size_t before = fn.blocks.size();
		for (const Loop* loop : inner) {
			const uint32_t header = fn.blocks[loop->header].uid;
			preheaders[header] = ensurePreheader(fn, *cfg, *loop);
		}
		if (fn.blocks.size() != before) {
			cfg = std::make_unique<Cfg>(fn);
			loops = findLoops(*cfg);
			inner = innermost(loops, fn.blocks.size());
		}
		std::sort(inner.begin(), inner.end(), [](const Loop* a, const Loop* b) { return a->header < b->header; });
		// a vector loop changes no other loop, so all of them go in at the end
		const std::string function(in.name(fn.record.nameId));
		std::map<uint32_t, std::vector<MBlock>> blocks; // by the uid of the header they go ahead of
		for (const Loop* loop : inner) {
			const uint32_t header = fn.blocks[loop->header].uid;
			const uint32_t preheader = preheaders[header];
			std::set<std::string> reasons;
			std::string summary;
			std::vector<MBlock> made;
			if (preheader == NONE) {
				reasons.insert("no place ahead of the loop");
			} else {
				InstEmitter emitter(out, fn);
				LoopVectorizer vectorizer(fn, in, emitter, config_, *cfg, *loop, preheader);
				if (vectorizer.run(made)) {
					summary = vectorizer.summary();
				}
				reasons = vectorizer.reasons();
			}
			if (context.notes != nullptr) {
				std::string note = "vectorize: @" + function + " loop ^b" + std::to_string(loop->header) + ": ";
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
		layoutBlocks(fn);
		return blocks.size();
	}
};

} // namespace

std::unique_ptr<Pass> makeVectorizePass(VectorizeConfig config) {
	return std::make_unique<VectorizePass>(config);
}

} // namespace nautilus::passes
