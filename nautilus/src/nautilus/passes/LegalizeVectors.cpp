#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/InstEmitter.hpp"
#include "nautilus/passes/Passes.hpp"
#include "nautilus/passes/VectorTarget.hpp"
#include <algorithm>
#include <array>
#include <limits>
#include <map>
#include <unordered_map>
#include <unordered_set>

// The expansion of the core's vector operations (04-extensions.md §3.3: every extension operation has one). A target
// without vector registers gets scalars only: every vector value becomes one value per lane, block arguments included.
// A target with vectors keeps them, and only the operations it lacks are carried out lane by lane.
//
// A masked access has no branch: a lane that is off reads a zero from a slot of the frame, or writes to another one.

namespace nautilus::passes {

using ext::vec::Reduction;
using ext::vec::Shape;
using ext::vec::shapeOf;
using ext::vec::VOp;
using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;

namespace {

class Legalizer {
public:
	Legalizer(MutableFunction& fn, nir::Module& out, const VectorTarget& target)
	    : fn_(fn), target_(target), e_(out, fn), lanes_(fn.nextUid) {
	}

	/// Whether the target lowers this instruction as it is.
	static bool isLegal(const nir::Inst& inst, const VectorTarget& target, const auto& typeOf, const uint32_t* list) {
		const auto op = ext::vec::vopOf(inst.op);
		Ref about = NONE; // the operand whose element type decides, if it is not the result
		switch (op) {
		case VOp::Store:
		case VOp::StoreMasked:
		case VOp::StorePacked:
			about = inst.b;
			break;
		case VOp::Cmp:
		case VOp::Count:
		case VOp::Any:
		case VOp::Reduce:
		case VOp::Extract:
			about = inst.a;
			break;
		case VOp::Scatter:
			about = list[3];
			break;
		default:
			break;
		}
		const auto shape = shapeOf(about == NONE ? static_cast<TypeId>(inst.type) : typeOf(about)).value_or(Shape {});
		const auto from = op == VOp::Cast ? shapeOf(typeOf(inst.a))->elem : TypeId::Void;
		return target.legal(op, shape.elem, inst.flags, from);
	}

	uint64_t run() {
		const bool split = target_.isa == VectorTarget::Isa::None;
		std::vector<MInst> entry; // the frame slots, if any are used
		for (const auto& block : fn_.blocks) {
			for (const auto& mi : block.insts) {
				if (static_cast<Op>(mi.inst.op) == Op::PtrConst && mi.inst.a == NONE) {
					nulls_.insert(mi.uid);
				}
			}
		}
		for (auto& block : fn_.blocks) {
			std::vector<MInst> old = std::move(block.insts);
			block.insts.clear();
			e_.at = &block.insts;
			extracted_.clear();
			for (auto& mi : old) {
				const auto op = static_cast<Op>(mi.inst.op);
				// (a definition comes before its uses in the layout, so what replaces it is known)
				forEachValue(mi,
				             [&](Ref& r) { r = nir::isValueRef(r) && replaced_.count(r) != 0 ? replaced_.at(r) : r; });
				e_.location = mi.location;
				e_.region = mi.region;
				const auto shape = shapeOf(static_cast<TypeId>(mi.inst.type));
				if (op == Op::BlockArg && split && shape) {
					for (uint32_t k = 0; k < shape->lanes; ++k) {
						lanes_[mi.uid].push_back(e_.blockArg(shape->elem));
					}
				} else if (op == Op::BlockArg) {
					mi.inst.a = static_cast<uint32_t>(block.insts.size());
					block.insts.push_back(std::move(mi));
				} else if ((op == Op::Br || op == Op::CondBr) && split) {
					expandArguments(mi);
					block.insts.push_back(std::move(mi));
				} else if (!ext::vec::isVectorOp(mi.inst.op) ||
				           isLegal(mi.inst, target_, [&](Ref r) { return e_.typeOf(r); }, mi.list.data())) {
					block.insts.push_back(std::move(mi));
				} else {
					expand(mi);
					++expanded_;
				}
			}
		}
		if (expanded_ == 0) {
			return 0;
		}
		if (zero_ != NONE || sink_ != NONE) {
			placeSlots();
		}
		if (!split) {
			removeDead();
		}
		return expanded_;
	}

private:
	MutableFunction& fn_;
	const VectorTarget& target_;
	InstEmitter e_;
	std::vector<std::vector<Ref>> lanes_;        ///< per uid: the lanes of an expanded vector value
	std::map<Ref, std::vector<Ref>> extracted_;  ///< the lanes read from a vector register in the current block
	std::unordered_map<uint32_t, Ref> replaced_; ///< a scalar result and what it is now
	std::unordered_set<Ref> nulls_;              ///< the values that are `ptr.const null`
	Ref zero_ = NONE, sink_ = NONE;
	uint64_t expanded_ = 0;

	std::vector<Ref>& lanesAt(uint32_t uid) {
		if (uid >= lanes_.size()) {
			lanes_.resize(uid + 1);
		}
		return lanes_[uid];
	}

	std::vector<Ref> lanesOf(Ref v) {
		if (!lanesAt(v).empty()) {
			return lanesAt(v);
		}
		auto& known = extracted_[v];
		if (known.empty()) {
			const auto shape = *shapeOf(e_.typeOf(v));
			for (uint32_t k = 0; k < shape.lanes; ++k) {
				known.push_back(e_.vop(VOp::Extract, shape.elem, v, k));
			}
		}
		return known;
	}

	/// `base + offset`. From a null base the offset is the whole address, and it becomes a pointer by a cast: compilers
	/// take an access through `null + x` for undefined.
	Ref place(Ref base, Ref offset) {
		return nulls_.count(base) != 0 ? e_.cast(offset, TypeId::Ptr, static_cast<uint8_t>(nir::CastKind::IntToPtr))
		                               : e_.add(base, offset);
	}

	/// The address a lane reads or writes: its own when it is on, else a slot of the frame.
	Ref address(Ref on, Ref own, Ref& slot) {
		if (slot == NONE) {
			slot = fn_.freshUid();
		}
		return e_.isConst(on, 1) ? own : e_.op(Op::Select, TypeId::Ptr, on, own, slot);
	}

	/// The frame slots: one that stays 0 and one that nobody reads, defined at the start of the function.
	void placeSlots() {
		auto& insts = fn_.blocks[0].insts;
		std::vector<MInst> defs;
		for (const Ref slot : {zero_, sink_}) {
			if (slot == NONE) {
				continue;
			}
			fn_.allocas.push_back({8, 8});
			MInst mi;
			mi.uid = slot;
			mi.inst = nir::Inst {static_cast<uint16_t>(Op::Alloca),
			                     static_cast<uint8_t>(TypeId::Ptr),
			                     0,
			                     static_cast<uint32_t>(fn_.allocas.size() - 1),
			                     0,
			                     0};
			defs.push_back(mi);
			e_.at = &defs;
			e_.location = e_.region = NONE;
			e_.store(slot, e_.i64(0)); // (the sink too: an add to it reads it)
		}
		insts.insert(insts.begin() + fn_.blocks[0].argCount(), std::make_move_iterator(defs.begin()),
		             std::make_move_iterator(defs.end()));
	}

	void expandArguments(MInst& mi) {
		const auto expandList = [&](const uint32_t* args, uint32_t count, std::vector<uint32_t>& to) {
			const size_t at = to.size();
			to.push_back(0);
			for (uint32_t i = 0; i < count; ++i) {
				const Ref r = args[i];
				if (nir::isValueRef(r) && !lanesAt(r).empty()) {
					to.insert(to.end(), lanesAt(r).begin(), lanesAt(r).end());
				} else {
					to.push_back(r);
				}
			}
			to[at] = static_cast<uint32_t>(to.size() - at - 1);
		};
		std::vector<uint32_t> list;
		if (static_cast<Op>(mi.inst.op) == Op::Br) {
			expandList(mi.list.data() + 1, mi.list[0], list);
		} else {
			const uint32_t yes = mi.list[1];
			list.push_back(mi.list[0]);
			expandList(mi.list.data() + 2, yes, list);
			list.push_back(mi.list[2 + yes]);
			expandList(mi.list.data() + 4 + yes, mi.list[3 + yes], list);
		}
		mi.list = std::move(list);
	}

	void expand(const MInst& mi) {
		const auto& inst = mi.inst;
		const auto op = ext::vec::vopOf(inst.op);
		const auto type = static_cast<TypeId>(inst.type);
		const auto shape = shapeOf(type).value_or(Shape {});
		const bool mask = shape.isMask();
		std::vector<Ref> result;
		const auto unary = [&](Op core) {
			for (const Ref a : lanesOf(inst.a)) {
				result.push_back(e_.op(core, shape.elem, a));
			}
		};
		const auto binary = [&](Op core, uint8_t flags = 0) {
			const auto a = lanesOf(inst.a), b = lanesOf(inst.b);
			for (size_t k = 0; k < a.size(); ++k) {
				result.push_back(e_.op(core, core == Op::Cmp ? TypeId::Bool : shape.elem, a[k], b[k], 0, flags));
			}
		};
		const auto at = [&](Ref base, uint32_t k, TypeId elem) {
			return e_.add(base, e_.i64(static_cast<int64_t>(k) * nir::sizeOf(elem)));
		};
		switch (op) {
		case VOp::Splat:
			result.assign(shape.lanes, inst.a);
			break;
		case VOp::Step:
			for (uint32_t k = 0; k < shape.lanes; ++k) {
				result.push_back(e_.add(inst.a, e_.constant(shape.elem, uint64_t(int64_t(int32_t(inst.b)) * k))));
			}
			break;
		case VOp::Add:
			binary(Op::Add);
			break;
		case VOp::Sub:
			binary(Op::Sub);
			break;
		case VOp::Mul:
			binary(Op::Mul);
			break;
		case VOp::Div:
			binary(Op::Div);
			break;
		case VOp::BAnd:
			binary(mask ? Op::And : Op::BAnd);
			break;
		case VOp::BOr:
			binary(mask ? Op::Or : Op::BOr);
			break;
		case VOp::BXor:
			mask ? binary(Op::Cmp, 1) : binary(Op::BXor);
			break;
		case VOp::Shl:
			binary(Op::Shl);
			break;
		case VOp::Shr:
			binary(Op::Shr, inst.flags);
			break;
		case VOp::Cmp:
			binary(Op::Cmp, inst.flags);
			break;
		case VOp::FNeg:
			unary(Op::FNeg);
			break;
		case VOp::BNot:
			unary(mask ? Op::Not : Op::BNot);
			break;
		case VOp::Select: {
			const auto m = lanesOf(inst.a), a = lanesOf(inst.b), b = lanesOf(inst.c);
			for (size_t k = 0; k < m.size(); ++k) {
				result.push_back(e_.select(m[k], a[k], b[k]));
			}
			break;
		}
		case VOp::Cast:
			for (const Ref a : lanesOf(inst.a)) {
				result.push_back(e_.cast(a, shape.elem, inst.flags));
			}
			break;
		case VOp::Load:
			for (uint32_t k = 0; k < shape.lanes; ++k) {
				result.push_back(e_.load(shape.elem, at(inst.a, k, shape.elem)));
			}
			break;
		case VOp::LoadMasked: {
			const auto m = lanesOf(inst.b);
			for (uint32_t k = 0; k < shape.lanes; ++k) {
				result.push_back(e_.load(shape.elem, address(m[k], at(inst.a, k, shape.elem), zero_)));
			}
			break;
		}
		case VOp::Gather: {
			const auto offset = lanesOf(inst.b), m = lanesOf(inst.c);
			for (uint32_t k = 0; k < shape.lanes; ++k) {
				result.push_back(e_.load(shape.elem, address(m[k], place(inst.a, offset[k]), zero_)));
			}
			break;
		}
		case VOp::Store: {
			const auto v = lanesOf(inst.b);
			for (uint32_t k = 0; k < v.size(); ++k) {
				e_.store(at(inst.a, k, e_.typeOf(v[k])), v[k]);
			}
			break;
		}
		case VOp::StoreMasked: {
			const auto v = lanesOf(inst.b), m = lanesOf(inst.c);
			for (uint32_t k = 0; k < v.size(); ++k) {
				e_.store(address(m[k], at(inst.a, k, e_.typeOf(v[k])), sink_), v[k]);
			}
			break;
		}
		case VOp::StorePacked: {
			const auto v = lanesOf(inst.b), m = lanesOf(inst.c);
			Ref next = inst.a;
			for (uint32_t k = 0; k < v.size(); ++k) {
				// (into spare room every lane goes to the next place, where the next one overwrites it if it is off)
				e_.store(inst.flags == ext::vec::PACKED_SPARE ? next : address(m[k], next, sink_), v[k]);
				if (k + 1 < v.size()) {
					const Ref one = e_.cast(m[k], TypeId::I64, 1);
					next = e_.add(next, e_.mul(one, e_.i64(nir::sizeOf(e_.typeOf(v[k])))));
				}
			}
			break;
		}
		case VOp::Scatter: {
			const auto offset = lanesOf(mi.list[2]), v = lanesOf(mi.list[3]), m = lanesOf(mi.list[4]);
			for (uint32_t k = 0; k < v.size(); ++k) {
				const Ref to = address(m[k], place(mi.list[1], offset[k]), sink_);
				const auto elem = e_.typeOf(v[k]);
				e_.store(to, inst.flags == 0 ? v[k] : e_.op(Op::Add, elem, e_.load(elem, to), v[k]));
			}
			break;
		}
		case VOp::Count: {
			Ref sum = e_.i64(0);
			for (const Ref m : lanesOf(inst.a)) {
				sum = e_.add(sum, e_.cast(m, TypeId::I64, 1));
			}
			return replace(mi.uid, sum);
		}
		case VOp::Any: {
			Ref any = NONE;
			for (const Ref m : lanesOf(inst.a)) {
				any = any == NONE ? m : e_.op(Op::Or, TypeId::Bool, any, m);
			}
			return replace(mi.uid, any);
		}
		case VOp::Reduce: {
			Ref sum = NONE;
			// the compare that keeps the value seen so far: lt.s, gt.s, lt.u, gt.u
			constexpr std::array<uint8_t, 5> KEEPS {0, 2, 4, 2 | 8, 4 | 8};
			for (const Ref v : lanesOf(inst.a)) {
				if (sum == NONE) {
					sum = v;
				} else if (static_cast<Reduction>(inst.flags) == Reduction::Add) {
					sum = e_.add(sum, v);
				} else {
					sum = e_.select(e_.cmp(KEEPS[inst.flags], sum, v), sum, v);
				}
			}
			return replace(mi.uid, sum);
		}
		case VOp::Extract:
			return replace(mi.uid, lanesOf(inst.a)[inst.b]);
		case VOp::Insert:
			result = lanesOf(inst.a);
			result[inst.c] = inst.b;
			break;
		default: // End
			break;
		}
		if (result.empty()) {
			return;
		}
		if (target_.isa != VectorTarget::Isa::None) {
			// the vector for the operations that are not expanded, built under the name of the instruction
			build(mi.uid, type, result);
		}
		lanesAt(mi.uid) = std::move(result);
	}

	void build(uint32_t uid, TypeId type, const std::vector<Ref>& lanes) {
		const auto shape = *shapeOf(type);
		if (shape.isMask()) {
			// through integers of the width that the masks of the target have, which every target compares
			const auto elem = shape.lanes * 8 <= target_.bytes ? TypeId::I64 : TypeId::I32;
			const auto ints = ext::vec::typeOf(elem, shape.lanes);
			const Ref zero = e_.vop(VOp::Splat, ints, e_.constant(elem, 0));
			Ref v = zero;
			for (uint32_t k = 0; k < shape.lanes; ++k) {
				v = e_.vop(VOp::Insert, ints, v, e_.cast(lanes[k], elem, 1), k);
			}
			e_.vop(VOp::Cmp, type, v, zero, 0, 1);
		} else {
			Ref v = e_.vop(VOp::Splat, type, lanes[0]);
			for (uint32_t k = 1; k < shape.lanes; ++k) {
				v = e_.vop(VOp::Insert, type, v, lanes[k], k);
			}
		}
		e_.at->back().uid = uid;
	}

	void replace(uint32_t uid, Ref by) {
		replaced_.emplace(uid, by);
	}

	/// Drops the extracts and inserts that nothing reads.
	void removeDead() {
		std::vector<uint32_t> uses(fn_.nextUid, 0);
		for (const auto& block : fn_.blocks) {
			for (const auto& mi : block.insts) {
				forEachValue(mi, [&](const Ref& r) { uses[nir::isValueRef(r) ? r : 0] += nir::isValueRef(r) ? 1 : 0; });
			}
		}
		for (size_t b = fn_.blocks.size(); b-- > 0;) {
			auto& insts = fn_.blocks[b].insts;
			for (size_t i = insts.size(); i-- > 0;) {
				const auto& inst = insts[i].inst;
				if (uses[insts[i].uid] == 0 && ext::vec::isVectorOp(inst.op) &&
				    ext::ExtensionRegistry::instance().op(inst.op)->effects == ext::EffectClass::None) {
					forEachValue(insts[i],
					             [&](const Ref& r) { uses[nir::isValueRef(r) ? r : 0] -= nir::isValueRef(r) ? 1 : 0; });
					insts.erase(insts.begin() + static_cast<std::ptrdiff_t>(i));
				}
			}
		}
	}
};

/// Whether a vector or mask is used after a `core.vend` that its definition came before. Passes do not have to look out
/// for it: a call that is inlined, for example, brings its end into the middle of the caller.
bool livesAcrossEnd(const MutableFunction& fn) {
	constexpr size_t NEVER = std::numeric_limits<size_t>::max();
	struct Place {
		uint32_t block = nir::NONE;
		size_t at = 0;
	};
	std::vector<std::vector<size_t>> ends(fn.blocks.size());
	std::vector<Place> definitions(fn.nextUid);
	bool any = false;
	for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
		const auto& insts = fn.blocks[b].insts;
		for (size_t i = 0; i < insts.size(); ++i) {
			if (insts[i].inst.op == ext::vec::opcodeOf(VOp::End)) {
				ends[b].push_back(i);
				any = true;
			} else if (nir::isExtension(static_cast<TypeId>(insts[i].inst.type))) {
				definitions[insts[i].uid] = {b, i};
			}
		}
	}
	if (!any) {
		return false;
	}
	const auto endBetween = [&](uint32_t block, size_t from, size_t to) {
		return std::any_of(ends[block].begin(), ends[block].end(), [&](size_t i) { return i >= from && i < to; });
	};
	const Cfg cfg(fn);
	std::vector<uint32_t> seen(fn.blocks.size(), 0); // the value that the block was last looked at for
	std::vector<uint32_t> work;
	std::map<uint32_t, std::vector<Place>> uses;
	for (uint32_t b = 0; b < fn.blocks.size(); ++b) {
		for (size_t i = 0; i < fn.blocks[b].insts.size(); ++i) {
			forEachValue(fn.blocks[b].insts[i], [&](const Ref& r) {
				if (nir::isValueRef(r) && definitions[r].block != nir::NONE) {
					uses[r].push_back({b, i});
				}
			});
		}
	}
	uint32_t round = 0;
	for (const auto& [value, places] : uses) {
		const auto [home, defined] = definitions[value];
		++round;
		for (const auto& [block, at] : places) {
			if (block == home && at > defined) {
				if (endBetween(home, defined, at)) {
					return true;
				}
				continue;
			}
			// (the edges into a landing pad are not in the graph)
			if (!cfg.reachable(block) || endBetween(block, 0, at)) {
				return true;
			}
			work.assign(1, block);
			while (!work.empty()) {
				const uint32_t b = work.back();
				work.pop_back();
				for (const uint32_t p : cfg.preds[b]) {
					if (seen[p] == round) {
						continue;
					}
					seen[p] = round;
					if (endBetween(p, p == home ? defined : 0, NEVER)) {
						return true;
					}
					if (p != home) {
						work.push_back(p);
					}
				}
			}
		}
	}
	return false;
}

class LegalizeVectorsPass final : public Pass {
public:
	explicit LegalizeVectorsPass(VectorTarget target) : target_(target) {
	}
	/// Whether the target has registers for every vector value of the function.
	static bool fits(std::span<const nir::Inst> insts, const VectorTarget& target) {
		return std::all_of(insts.begin(), insts.end(), [&](const nir::Inst& inst) {
			const auto shape = shapeOf(static_cast<TypeId>(inst.type));
			return !shape || target.fits(*shape);
		});
	}
	[[nodiscard]] std::string_view name() const override {
		return "legalizeVectors";
	}
	std::optional<nir::Module> run(const nir::Module& in, PassContext& context) override {
		const auto needsChange = [&](uint32_t f) {
			const auto insts = in.functionInsts(f);
			bool ends = false;
			const bool illegal =
			    !fits(insts, target_) || std::any_of(insts.begin(), insts.end(), [&](const auto& inst) {
				    ends |= inst.op == ext::vec::opcodeOf(VOp::End);
				    return ext::vec::isVectorOp(inst.op) &&
				           !Legalizer::isLegal(
				               inst, target_,
				               [&](Ref r) {
					               return static_cast<TypeId>(nir::isConstRef(r) ? in.consts.record(r).type
					                                                             : insts[r].type);
				               },
				               in.extra.data() + inst.c);
			    });
			return illegal || (ends && livesAcrossEnd(decode(in, f)));
		};
		bool any = false;
		for (uint32_t f = 0; f < in.functions.size() && !any; ++f) {
			any = needsChange(f);
		}
		if (!any) {
			return std::nullopt;
		}
		auto out = copyForRewrite(in);
		for (uint32_t f = 0; f < in.functions.size(); ++f) {
			auto fn = decode(in, f);
			const auto target = fits(in.functionInsts(f), target_) ? target_ : VectorTarget {};
			context.changes += Legalizer(fn, out, target).run();
			if (livesAcrossEnd(fn)) {
				for (auto& block : fn.blocks) {
					context.changes += std::erase_if(
					    block.insts, [](const MInst& mi) { return mi.inst.op == ext::vec::opcodeOf(VOp::End); });
				}
			}
			encode(fn, out);
		}
		return out;
	}

private:
	VectorTarget target_;
};

} // namespace

std::unique_ptr<Pass> makeLegalizeVectorsPass(VectorTarget target) {
	return std::make_unique<LegalizeVectorsPass>(target);
}

} // namespace nautilus::passes
