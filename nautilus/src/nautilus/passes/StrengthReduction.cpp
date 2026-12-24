#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/Passes.hpp"
#include <algorithm>
#include <iterator>
#include <optional>

namespace nautilus::passes {

using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;

namespace {

/// `base + iv * stride` in a counted loop: `iv` is an `i64` argument of the loop header that the one back edge updates
/// by a constant, `stride` a constant, `base` a pointer defined outside the loop, and the multiplication has no other
/// use. The pointer becomes a loop-carried value that the back edge advances by `step * stride`.
struct Candidate {
	uint32_t ivSlot;
	uint32_t mulUid;
	uint32_t addUid;
	uint32_t location;
	Ref base;
	Ref stride;
	int64_t step;
	Ref stepConst;
};

MInst makeBinary(Op op, TypeId type, Ref a, Ref b, uint32_t uid, uint32_t location) {
	MInst mi;
	mi.inst.op = static_cast<uint16_t>(op);
	mi.inst.type = static_cast<uint8_t>(type);
	mi.inst.a = a;
	mi.inst.b = b;
	mi.uid = uid;
	mi.location = location;
	return mi;
}

/// The integer value of an `i64` constant reference, if it is one.
std::optional<int64_t> i64Constant(const nir::Module& m, Ref r) {
	if (!nir::isConstRef(r)) {
		return std::nullopt;
	}
	const auto& rec = m.consts.record(r);
	if (static_cast<TypeId>(rec.type) != TypeId::I64) {
		return std::nullopt;
	}
	return static_cast<int64_t>(rec.bits);
}

/// Appends `value` to the argument list of the edge from `term` to `target` (the one arm that enters it).
void appendEdgeArg(MInst& term, uint32_t target, Ref value) {
	if (term.inst.op == static_cast<uint16_t>(Op::Br)) {
		term.list.push_back(value);
		++term.list[0];
		return;
	}
	const uint32_t tc = term.list[1];
	if (term.inst.b == target) {
		term.list.insert(term.list.begin() + 2 + tc, value);
		++term.list[1];
	} else {
		++term.list[3 + tc];
		term.list.push_back(value);
	}
}

/// The reduction of the loops of one function. The graph and the definitions are analyzed once: a reduced loop adds
/// instructions to its header, latch and preheader, which the loops around it see, and the instructions it replaces
/// stay until the end, marked as dead.
class Reducer {
public:
	Reducer(MutableFunction& fn, nir::Module& out)
	    : fn_(fn), out_(out), cfg_(fn), nest_(cfg_), preheaders_(fn, nest_), values_(fn.nextUid),
	      subst_(fn.nextUid, NONE) {
	}

	/// Returns the number of pointers it made loop-carried.
	size_t run() {
		if (nest_.loops.empty()) {
			return 0;
		}
		for (uint32_t b = 0; b < cfg_.size(); ++b) {
			for (const auto& mi : fn_.blocks[b].insts) {
				define(mi, nest_.loopOf[b]);
			}
		}
		extraBlocks_.resize(nest_.loops.size());
		size_t total = 0;
		for (uint32_t l = 0; l < nest_.loops.size(); ++l) {
			total += reduceLoop(l);
		}
		if (total != 0) {
			for (auto& block : fn_.blocks) {
				std::erase_if(block.insts, [&](const MInst& mi) { return values_[mi.uid].dead; });
			}
			subst_.resize(fn_.nextUid, NONE);
			substitute(fn_, subst_);
			preheaders_.place();
		}
		return total;
	}

private:
	/// What the pass knows of a value: its instruction (without the list), the innermost loop it is in and how many
	/// uses it has.
	struct Value {
		nir::Inst inst {};
		uint32_t loop = NONE;
		uint32_t uses = 0;
		bool defined = false;
		bool dead = false;
	};

	void define(const MInst& mi, uint32_t loop) {
		if (mi.uid >= values_.size()) {
			values_.resize(fn_.nextUid);
		}
		auto& value = values_[mi.uid];
		value.inst = mi.inst;
		value.loop = loop;
		value.defined = true;
		forEachValue(mi, [&](const Ref& r) { use(r); });
	}
	void use(Ref r) {
		if (nir::isValueRef(r)) {
			if (r >= values_.size()) {
				values_.resize(fn_.nextUid);
			}
			++values_[r].uses;
		}
	}
	bool inLoop(uint32_t loop, Ref r) const {
		return nest_.containsLoop(loop, values_[r].loop);
	}

	/// The argument list [argc, args...] of the one back edge of the loop, or null if it has several.
	const uint32_t* backEdgeArgs(const Loop& loop) const {
		if (loop.latches.size() != 1) {
			return nullptr;
		}
		const auto& term = fn_.blocks[loop.latches[0]].terminator();
		const uint32_t headerUid = fn_.blocks[loop.header].uid;
		if (term.inst.op == static_cast<uint16_t>(Op::Br)) {
			return term.list.data();
		}
		return term.inst.b == headerUid ? term.list.data() + 1 : term.list.data() + 3 + term.list[1];
	}

	/// A counter of the loop: an `i64` argument of the header that the back edge updates by a constant.
	struct Counter {
		uint32_t uid, slot;
		int64_t step;
		Ref stepConst;
	};
	std::vector<Counter> counters(uint32_t l, const uint32_t* args) const {
		std::vector<Counter> result;
		const auto& header = fn_.blocks[nest_.loops[l].header];
		const uint16_t argc = header.argCount();
		for (uint32_t j = 0; j < argc && j < args[0]; ++j) {
			const uint32_t iv = header.insts[j].uid;
			const Ref updated = args[1 + j];
			if (static_cast<TypeId>(header.insts[j].inst.type) != TypeId::I64 || !nir::isValueRef(updated) ||
			    !inLoop(l, updated)) {
				continue;
			}
			const auto& update = values_[updated].inst;
			if (update.op != static_cast<uint16_t>(Op::Add) || static_cast<TypeId>(update.type) != TypeId::I64) {
				continue;
			}
			const Ref stepRef = update.a == iv ? update.b : update.b == iv ? update.a : NONE;
			if (const auto step = i64Constant(out_, stepRef)) {
				result.push_back({iv, j, *step, stepRef});
			}
		}
		return result;
	}

	void findCandidates(uint32_t l, const std::vector<Counter>& counters, std::vector<Candidate>& found) const {
		const auto scan = [&](uint32_t b) {
			for (const auto& add : fn_.blocks[b].insts) {
				// add base, mul: a pointer from outside the loop and a multiplication in it without another use
				if (add.inst.op != static_cast<uint16_t>(Op::Add) ||
				    static_cast<TypeId>(add.inst.type) != TypeId::Ptr || values_[add.uid].dead ||
				    !nir::isValueRef(add.inst.a) || !nir::isValueRef(add.inst.b) || inLoop(l, add.inst.a) ||
				    !inLoop(l, add.inst.b)) {
					continue;
				}
				const auto& mul = values_[add.inst.b];
				if (mul.inst.op != static_cast<uint16_t>(Op::Mul) ||
				    static_cast<TypeId>(mul.inst.type) != TypeId::I64 || mul.uses != 1) {
					continue;
				}
				for (const auto& counter : counters) {
					const Ref stride = mul.inst.a == counter.uid   ? mul.inst.b
					                   : mul.inst.b == counter.uid ? mul.inst.a
					                                               : NONE;
					if (const auto value = i64Constant(out_, stride); value && *value > 0) {
						found.push_back({counter.slot, add.inst.b, add.uid, add.location, add.inst.a, stride,
						                 counter.step, counter.stepConst});
						break;
					}
				}
			}
		};
		for (const uint32_t b : nest_.loops[l].body) {
			scan(b);
		}
		for (const uint32_t b : extraBlocks_[l]) {
			scan(b);
		}
	}

	nir::Provenance provenance(Ref a, Ref b) const {
		return nir::leastTrusted(static_cast<nir::Provenance>(out_.consts.record(a).provenance),
		                         static_cast<nir::Provenance>(out_.consts.record(b).provenance));
	}

	size_t reduceLoop(uint32_t l) {
		const auto& loop = nest_.loops[l];
		const uint32_t* args = backEdgeArgs(loop);
		if (args == nullptr || !preheaders_.possible(l)) {
			return 0;
		}
		const auto ivs = counters(l, args);
		if (ivs.empty()) {
			return 0;
		}
		std::vector<Candidate> candidates;
		findCandidates(l, ivs, candidates);
		if (candidates.empty()) {
			return 0;
		}

		const auto blocksBefore = fn_.blocks.size();
		const uint32_t preheader = preheaders_.of(l);
		if (fn_.blocks.size() != blocksBefore) {
			// the new block is part of the loops around this one
			for (const auto& mi : fn_.blocks[preheader].insts) {
				define(mi, loop.parent);
			}
			for (uint32_t outer = loop.parent; outer != NONE; outer = nest_.loops[outer].parent) {
				extraBlocks_[outer].push_back(preheader);
			}
		}
		auto& header = fn_.blocks[loop.header];
		auto& pre = fn_.blocks[preheader];
		auto& latch = fn_.blocks[loop.latches[0]];
		const auto argc = header.argCount();
		std::vector<MInst> newArgs, atEntry, atLatch;
		for (const auto& c : candidates) {
			// the loop-carried pointer: a new last argument of the header
			MInst arg;
			arg.inst.op = static_cast<uint16_t>(Op::BlockArg);
			arg.inst.type = static_cast<uint8_t>(TypeId::Ptr);
			arg.inst.a = argc + static_cast<uint32_t>(newArgs.size());
			arg.uid = fn_.freshUid();
			// entering the loop: base + iv0 * stride, in the preheader
			const Ref iv0 = pre.terminator().list[1 + c.ivSlot];
			const auto stride = static_cast<uint64_t>(i64Constant(out_, c.stride).value());
			Ref initial = c.base;
			if (nir::isConstRef(iv0)) {
				// a constant first index: the offset is a constant (and none at all for index 0)
				const uint64_t offset = static_cast<uint64_t>(i64Constant(out_, iv0).value()) * stride;
				if (offset != 0) {
					atEntry.push_back(makeBinary(Op::Add, TypeId::Ptr, c.base,
					                             out_.consts.intern(TypeId::I64, provenance(iv0, c.stride), offset),
					                             fn_.freshUid(), c.location));
					initial = atEntry.back().uid;
				}
			} else {
				atEntry.push_back(makeBinary(Op::Mul, TypeId::I64, iv0, c.stride, fn_.freshUid(), c.location));
				atEntry.push_back(
				    makeBinary(Op::Add, TypeId::Ptr, c.base, atEntry.back().uid, fn_.freshUid(), c.location));
				initial = atEntry.back().uid;
			}
			appendEdgeArg(pre.terminator(), header.uid, initial);
			// the back edge: the pointer advances by step * stride
			const Ref advance = out_.consts.intern(TypeId::I64, provenance(c.stepConst, c.stride),
			                                       static_cast<uint64_t>(c.step) * stride);
			atLatch.push_back(makeBinary(Op::Add, TypeId::Ptr, arg.uid, advance, fn_.freshUid(), c.location));
			appendEdgeArg(latch.terminator(), header.uid, atLatch.back().uid);
			newArgs.push_back(std::move(arg));
			subst_[c.addUid] = newArgs.back().uid;
			values_[c.addUid].dead = values_[c.mulUid].dead = true;
			use(initial);
			use(atLatch.back().uid);
		}
		insertAt(header, argc, newArgs, l);
		insertAt(pre, pre.insts.size() - 1, atEntry,
		         nest_.loopOf.size() > preheader ? nest_.loopOf[preheader] : loop.parent);
		insertAt(latch, latch.insts.size() - 1, atLatch, nest_.loopOf[loop.latches[0]]);
		return candidates.size();
	}

	void insertAt(MBlock& block, size_t position, std::vector<MInst>& insts, uint32_t loop) {
		for (const auto& mi : insts) {
			define(mi, loop);
		}
		block.insts.insert(block.insts.begin() + static_cast<ptrdiff_t>(position),
		                   std::make_move_iterator(insts.begin()), std::make_move_iterator(insts.end()));
	}

	MutableFunction& fn_;
	nir::Module& out_; // constants only: the tables are those of the input
	const Cfg cfg_;
	const LoopNest nest_;
	Preheaders preheaders_;
	std::vector<Value> values_;
	std::vector<Ref> subst_;
	std::vector<std::vector<uint32_t>> extraBlocks_; // per loop, the new preheaders of the loops in it
};

class StrengthReductionPass final : public Pass {
public:
	[[nodiscard]] std::string_view name() const override {
		return "strengthReduction";
	}

	std::optional<nir::Module> run(const nir::Module& in, PassContext& context) override {
		std::vector<char> candidate(in.functions.size(), 0);
		bool any = false;
		for (uint32_t f = 0; f < in.functions.size(); ++f) {
			candidate[f] = hasMul(in, f) && hasBackEdge(in, f);
			any = any || candidate[f];
		}
		if (!any) {
			return std::nullopt;
		}
		nir::Module out = copyForRewrite(in);
		size_t total = 0;
		for (uint32_t f = 0; f < in.functions.size(); ++f) {
			if (candidate[f]) {
				auto fn = decode(in, f);
				if (const size_t n = Reducer(fn, out).run(); n != 0) {
					total += n;
					encode(fn, out);
					continue;
				}
			}
			copyFunction(in, f, out);
		}
		if (total == 0) {
			return std::nullopt;
		}
		context.changes = total;
		return out;
	}

private:
	static bool hasMul(const nir::Module& m, uint32_t f) {
		const auto insts = m.functionInsts(f);
		return std::any_of(insts.begin(), insts.end(),
		                   [](const nir::Inst& inst) { return inst.op == static_cast<uint16_t>(Op::Mul); });
	}
};

} // namespace

std::unique_ptr<Pass> makeStrengthReductionPass() {
	return std::make_unique<StrengthReductionPass>();
}

} // namespace nautilus::passes
