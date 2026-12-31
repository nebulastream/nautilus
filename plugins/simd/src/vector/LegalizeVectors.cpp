#include "nautilus/nir/Operands.hpp"
#include "vector/InstEmitter.hpp"
#include "vector/VectorPasses.hpp"
#include "vector/VectorTarget.hpp"
#include "vector/VectorsInMemory.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <map>
#include <span>
#include <unordered_map>
#include <unordered_set>

// The expansion of the vector operations (04-extensions.md §3.3: every extension operation has one). A target
// without vector registers gets scalars only: every vector value becomes one value per lane, block arguments included
// (or, for the interpreter of `tbc`, a slot in memory: VectorsInMemory.cpp).
// A target with vectors keeps them, and only the operations it lacks are carried out by others or lane by lane.
//
// A masked access has no branch: a lane that is off reads a zero from a slot of the frame, or writes to another one.

namespace nautilus::simd {

using namespace nautilus::passes;

using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;
using simd::Reduction;
using simd::Shape;
using simd::shapeOf;
using simd::VOp;

namespace {

/// Drops the vector operations without effect that nothing reads.
void removeDead(MutableFunction& fn) {
	std::vector<uint32_t> uses(fn.nextUid, 0);
	for (const auto& block : fn.blocks) {
		for (const auto& mi : block.insts) {
			forEachValue(mi, [&](const Ref& r) { uses[nir::isValueRef(r) ? r : 0] += nir::isValueRef(r) ? 1 : 0; });
		}
	}
	for (size_t b = fn.blocks.size(); b-- > 0;) {
		auto& insts = fn.blocks[b].insts;
		for (size_t i = insts.size(); i-- > 0;) {
			const auto& inst = insts[i].inst;
			if (uses[insts[i].uid] == 0 && simd::isVectorOp(inst.op) &&
			    ext::ExtensionRegistry::instance().op(inst.op)->effects == ext::EffectClass::None) {
				forEachValue(insts[i],
				             [&](const Ref& r) { uses[nir::isValueRef(r) ? r : 0] -= nir::isValueRef(r) ? 1 : 0; });
				insts.erase(insts.begin() + static_cast<std::ptrdiff_t>(i));
			}
		}
	}
}

/// Finds masks that a front end carries as integers, all ones in a lane that is on: `simd.cmp` `!=` 0 of a cast of a
/// mask, or of `band`, `bor` and `bxor` of such, with bitcasts in between, becomes the operation on masks.
class MaskFolder {
public:
	explicit MaskFolder(MutableFunction& fn, nir::Module& out) : fn_(fn), e_(out, fn) {
	}

	/// Whether the function has a mask as integers at all.
	static bool applies(std::span<const nir::Inst> insts) {
		return std::any_of(insts.begin(), insts.end(), [&](const nir::Inst& inst) {
			return inst.op == simd::opcodeOf(VOp::Cast) && inst.flags == 0 && nir::isValueRef(inst.a) &&
			       shapeOf(static_cast<TypeId>(insts[inst.a].type))->isMask();
		});
	}

	uint64_t run() {
		uint64_t folded = 0;
		std::unordered_map<Ref, Ref> replaced;
		for (auto& block : fn_.blocks) {
			std::vector<MInst> old = std::move(block.insts);
			block.insts.clear();
			e_.at = &block.insts;
			known_.clear();
			for (auto& mi : old) {
				forEachValue(mi, [&](Ref& r) {
					if (const auto it = replaced.find(r); nir::isValueRef(r) && it != replaced.end()) {
						r = it->second;
					}
				});
				e_.location = mi.location;
				e_.region = mi.region;
				if (mi.inst.op == simd::opcodeOf(VOp::Cmp) && nir::cmpPredicate(mi.inst.flags) == nir::CMP_NE &&
				    isZero(mi.inst.b) && isMask(mi.inst.a, 0)) {
					replaced.emplace(mi.uid, maskOf(mi.inst.a));
					++folded;
					continue;
				}
				if (simd::isVectorOp(mi.inst.op) && nir::isExtension(static_cast<TypeId>(mi.inst.type))) {
					definitions_[mi.uid] = {mi.inst.op, mi.inst.type, mi.inst.flags, mi.inst.a, mi.inst.b, 0};
				}
				block.insts.push_back(std::move(mi));
			}
		}
		if (folded != 0) {
			// (a use can come before the definition in the layout only through a block argument, which is an edge)
			for (auto& block : fn_.blocks) {
				for (auto& mi : block.insts) {
					forEachValue(mi, [&](Ref& r) {
						if (const auto it = replaced.find(r); nir::isValueRef(r) && it != replaced.end()) {
							r = it->second;
						}
					});
				}
			}
			removeDead(fn_);
		}
		return folded;
	}

private:
	MutableFunction& fn_;
	InstEmitter e_;
	std::unordered_map<Ref, nir::Inst> definitions_; ///< of the vectors seen so far
	std::unordered_map<Ref, Ref> known_;             ///< the masks written in the current block

	const nir::Inst* definition(Ref r) const {
		const auto it = nir::isValueRef(r) ? definitions_.find(r) : definitions_.end();
		return it == definitions_.end() ? nullptr : &it->second;
	}
	bool isZero(Ref r) const {
		const auto* inst = definition(r);
		return inst != nullptr && inst->op == simd::opcodeOf(VOp::Splat) && e_.isConst(inst->a, 0) &&
		       nir::isInteger(shapeOf(static_cast<TypeId>(inst->type))->elem);
	}
	bool isMask(Ref r, uint32_t depth) const {
		const auto* inst = definition(r);
		if (inst == nullptr || depth > 8) {
			return false;
		}
		switch (simd::vopOf(inst->op)) {
		case VOp::Cast:
			return inst->flags == 9 ? isMask(inst->a, depth + 1)
			                        : inst->flags == 0 && shapeOf(e_.typeOf(inst->a))->isMask();
		case VOp::BAnd:
		case VOp::BOr:
		case VOp::BXor:
			return isMask(inst->a, depth + 1) && isMask(inst->b, depth + 1);
		default:
			return false;
		}
	}
	Ref maskOf(Ref r) {
		if (const auto it = known_.find(r); it != known_.end()) {
			return it->second;
		}
		const nir::Inst inst = *definition(r);
		const Ref m = simd::vopOf(inst.op) == VOp::Cast
		                  ? (inst.flags == 9 ? maskOf(inst.a) : inst.a)
		                  : e_.vop(simd::vopOf(inst.op), simd::maskOf(shapeOf(static_cast<TypeId>(inst.type))->lanes),
		                           maskOf(inst.a), maskOf(inst.b));
		known_.emplace(r, m);
		return m;
	}
};

/// Rewrites what the core does with values of vector types to vector operations, which are all that the lowerings and
/// the expansion know: plain loads and stores, `select`, and constants, which become loads from the module's data.
class CoreOperations {
public:
	/// Whether the module can have any: every other vector is the result of a vector operation.
	static bool applies(const nir::Module& m, std::span<const nir::Inst> insts) {
		const auto typeOf = [&](Ref r) {
			return nir::isConstRef(r) ? m.consts.record(r).type : insts[r].type;
		};
		return hasConstants(m) || std::any_of(insts.begin(), insts.end(), [&](const nir::Inst& inst) {
			       return isOne(inst, [&](Ref r) { return static_cast<TypeId>(typeOf(r)); });
		       });
	}
	static bool hasConstants(const nir::Module& m) {
		const auto constants = m.consts.records();
		return std::any_of(constants.begin(), constants.end(), [](const auto& constant) {
			return shapeOf(static_cast<TypeId>(constant.type)).has_value();
		});
	}

	CoreOperations(MutableFunction& fn, nir::Module& out) : fn_(fn), e_(out, fn) {
	}
	uint64_t run() {
		uint64_t changes = 0;
		for (auto& block : fn_.blocks) {
			std::vector<MInst> old = std::move(block.insts);
			block.insts.clear();
			e_.at = &block.insts;
			for (auto& mi : old) {
				e_.location = mi.location;
				e_.region = mi.region;
				forEachValue(mi, [&](Ref& r) {
					if (nir::isConstRef(r) && shapeOf(e_.typeOf(r))) {
						r = loaded(r);
						++changes;
					}
				});
				if (isOne(mi.inst, [&](Ref r) { return e_.typeOf(r); })) {
					rewrite(mi.inst);
					++changes;
				}
				block.insts.push_back(std::move(mi));
			}
		}
		return changes;
	}

private:
	MutableFunction& fn_;
	InstEmitter e_;

	static bool isOne(const nir::Inst& inst, const auto& typeOf) {
		switch (static_cast<Op>(inst.op)) {
		case Op::Load:
		case Op::Select:
			return shapeOf(static_cast<TypeId>(inst.type)).has_value();
		case Op::Store:
			return shapeOf(typeOf(inst.b)).has_value();
		default:
			return false;
		}
	}
	Ref loaded(Ref constant) {
		auto& out = e_.module();
		const auto type = e_.typeOf(constant);
		const auto shape = *shapeOf(type);
		const auto view = out.consts.wideBytes(out.consts.record(constant), shape.bytes());
		const std::vector<std::byte> bytes(view.begin(), view.end());
		const Ref address = e_.op(Op::DataAddr, TypeId::Ptr, out.internData(bytes, 16));
		if (!shape.isMask()) {
			return e_.vop(VOp::Load, type, address);
		}
		// (a mask in memory is a byte for each lane)
		const auto lanes = simd::typeOf(TypeId::I8, shape.lanes);
		return e_.vop(VOp::Cmp, type, e_.vop(VOp::Load, lanes, address),
		              e_.vop(VOp::Splat, lanes, e_.constant(TypeId::I8, 0)), 0, 1);
	}
	void rewrite(nir::Inst& inst) {
		const auto to = [&](VOp op) {
			inst.op = simd::opcodeOf(op);
			inst.flags = 0;
		};
		switch (static_cast<Op>(inst.op)) {
		case Op::Load:
			return to(VOp::Load); // (no vector access needs more than the alignment of an element)
		case Op::Store:
			return to(VOp::Store);
		default:
			break;
		}
		const auto type = static_cast<TypeId>(inst.type);
		const auto shape = *shapeOf(type);
		const auto mask = simd::maskOf(shape.lanes);
		inst.a = e_.vop(VOp::Splat, mask, inst.a);
		if (!shape.isMask()) {
			return to(VOp::Select);
		}
		const Ref yes = e_.vop(VOp::BAnd, mask, inst.a, inst.b);
		const Ref no = e_.vop(VOp::BAnd, mask, e_.vop(VOp::BNot, mask, inst.a), inst.c);
		to(VOp::BOr);
		inst.a = yes;
		inst.b = no;
		inst.c = 0;
	}
};

class Legalizer {
public:
	Legalizer(MutableFunction& fn, nir::Module& out, const VectorTarget& target)
	    : fn_(fn), target_(target), e_(out, fn), lanes_(fn.nextUid) {
	}

	/// Whether the target lowers this instruction as it is. `extra` is the array that has the list of the instruction,
	/// if it has one, `first` where the list starts.
	static bool isLegal(const nir::Inst& inst, const VectorTarget& target, const auto& typeOf,
	                    std::span<const uint32_t> extra, uint32_t first) {
		const auto op = simd::vopOf(inst.op);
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
			about = extra[first + 3];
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
			packed_.clear();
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
				} else if (!simd::isVectorOp(mi.inst.op) ||
				           isLegal(mi.inst, target_, [&](Ref r) { return e_.typeOf(r); }, mi.list, 0)) {
					block.insts.push_back(std::move(mi));
				} else {
					if (split || !rewrite(mi)) {
						expand(mi);
					}
					++expanded_;
				}
			}
		}
		if (expanded_ == 0) {
			return 0;
		}
		placeSlots();
		if (!split) {
			removeDead(fn_);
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
	/// A packed store of the current block, by its mask: from where, where its last lane goes, whether that one is on.
	struct Packed {
		Ref base, last, on;
		uint32_t size;
	};
	std::map<Ref, Packed> packed_;
	Ref zero_ = NONE, sink_ = NONE, memory_ = NONE; ///< the frame slots (`placeSlots`), if they are used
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

	/// The frame slots: one that stays 0, one that nobody reads and one for the operands of a call, defined at the
	/// start of the function.
	void placeSlots() {
		auto& insts = fn_.blocks[0].insts;
		std::vector<MInst> defs;
		for (const Ref slot : {zero_, sink_, memory_}) {
			if (slot == NONE) {
				continue;
			}
			fn_.allocas.push_back({slot == memory_ ? 3 * simd::MAX_BYTES : 8, 8});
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
			if (slot != memory_) {
				e_.store(slot, e_.i64(0)); // (the sink too: an add to it reads it)
			}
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
			list.push_back(nir::condBrList(mi.list).falseBlock());
			expandList(mi.list.data() + 4 + yes, nir::condBrList(mi.list).falseArgc(), list);
		}
		mi.list = std::move(list);
	}

	/// Writes the instruction with other vector operations, which every target with vectors has. Returns whether it
	/// can.
	bool rewrite(const MInst& mi) {
		const auto& inst = mi.inst;
		const auto op = simd::vopOf(inst.op);
		const auto type = static_cast<TypeId>(inst.type);
		const auto smaller = [&](VOp which, TypeId t, Ref a, Ref b, bool isUnsigned) {
			// min: b < a ? b : a, max: a < b ? b : a
			const Ref m = e_.vop(VOp::Cmp, simd::maskOf(shapeOf(t)->lanes), which == VOp::Min ? b : a,
			                     which == VOp::Min ? a : b, 0, static_cast<uint8_t>(2 | (isUnsigned ? 8 : 0)));
			return e_.vop(VOp::Select, t, m, b, a);
		};
		if (op == VOp::Min || op == VOp::Max) {
			smaller(op, type, inst.a, inst.b, inst.flags != 0);
			e_.at->back().uid = mi.uid;
			return true;
		}
		if (op != VOp::Reduce || !nir::isFloat(type)) {
			return false;
		}
		// the upper half onto the lower one, until one lane is left
		const auto t = e_.typeOf(inst.a);
		const uint32_t lanes = shapeOf(t)->lanes;
		Ref v = inst.a;
		for (uint32_t half = lanes / 2; half != 0; half /= 2) {
			std::vector<uint32_t> which {lanes};
			for (uint32_t k = 0; k < lanes; ++k) {
				which.push_back(k < half ? k + half : k);
			}
			const Ref upper = e_.raw(simd::opcodeOf(VOp::Shuffle), t, 0, v, v, 0, which);
			switch (static_cast<Reduction>(inst.flags)) {
			case Reduction::Add:
				v = e_.vop(VOp::Add, t, v, upper);
				break;
			case Reduction::SMin:
				v = smaller(VOp::Min, t, v, upper, false);
				break;
			default:
				v = smaller(VOp::Max, t, v, upper, false);
				break;
			}
		}
		e_.vop(VOp::Extract, type, v, 0);
		e_.at->back().uid = mi.uid;
		return true;
	}

	/// The offset in bytes that the position of a lane is.
	Ref offsetOf(Ref position, TypeId elem) {
		return e_.typeOf(position) == TypeId::I64
		           ? position
		           : e_.mul(e_.cast(position, TypeId::I64, 0), e_.i64(nir::sizeOf(elem)));
	}

	void expand(const MInst& mi) {
		const auto& inst = mi.inst;
		const auto op = simd::vopOf(inst.op);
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
		case VOp::Fma: {
			std::vector<Ref> args;
			for (const Ref operand : {inst.a, inst.b, inst.c}) {
				const auto v = lanesOf(operand);
				args.insert(args.end(), v.begin(), v.end());
			}
			if (memory_ == NONE) {
				memory_ = e_.reserve(TypeId::Ptr);
			}
			for (uint32_t k = 0; k < args.size(); ++k) {
				e_.store(at(memory_, k, shape.elem), args[k]);
			}
			e_.call(shape.elem == TypeId::F64 ? "simd.fma_f64" : "simd.fma_f32", {memory_, e_.i64(shape.lanes)});
			for (uint32_t k = 0; k < shape.lanes; ++k) {
				result.push_back(e_.load(shape.elem, at(memory_, k, shape.elem)));
			}
			break;
		}
		case VOp::Min:
		case VOp::Max: {
			const auto a = lanesOf(inst.a), b = lanesOf(inst.b);
			for (size_t k = 0; k < a.size(); ++k) {
				result.push_back(joined(op, a[k], b[k], inst.flags != 0));
			}
			break;
		}
		case VOp::Shuffle: {
			auto from = lanesOf(inst.a);
			const auto b = lanesOf(inst.b);
			from.insert(from.end(), b.begin(), b.end());
			for (uint32_t k = 0; k < shape.lanes; ++k) {
				result.push_back(from[mi.list[1 + k]]);
			}
			break;
		}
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
				result.push_back(e_.typeOf(a) == TypeId::Bool
				                     ? e_.select(a, e_.constant(shape.elem, ~uint64_t {0}), e_.constant(shape.elem, 0))
				                     : e_.cast(a, shape.elem, inst.flags));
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
				result.push_back(
				    e_.load(shape.elem, address(m[k], place(inst.a, offsetOf(offset[k], shape.elem)), zero_)));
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
				e_.store(address(m[k], next, sink_), v[k]);
				if (k + 1 < v.size()) {
					const Ref one = e_.cast(m[k], TypeId::I64, 1);
					next = e_.add(next, e_.mul(one, e_.i64(nir::sizeOf(e_.typeOf(v[k])))));
				}
			}
			if (nulls_.count(inst.a) == 0) {
				packed_[inst.c] = {inst.a, next, m.back(), nir::sizeOf(e_.typeOf(v[0]))};
			}
			break;
		}
		case VOp::Scatter: {
			const auto offset = lanesOf(mi.list[2]), v = lanesOf(mi.list[3]), m = lanesOf(mi.list[4]);
			for (uint32_t k = 0; k < v.size(); ++k) {
				const auto elem = e_.typeOf(v[k]);
				const Ref to = address(m[k], place(mi.list[1], offsetOf(offset[k], elem)), sink_);
				e_.store(to, inst.flags == 0 ? v[k] : e_.op(Op::Add, elem, e_.load(elem, to), v[k]));
			}
			break;
		}
		case VOp::Count: {
			if (const auto it = packed_.find(inst.a); it != packed_.end()) {
				// a packed store has counted: how far it got, and its last lane
				const auto [base, last, on, size] = it->second;
				const auto address = [&](Ref r) {
					return e_.cast(r, TypeId::I64, static_cast<uint8_t>(nir::CastKind::PtrToInt));
				};
				const Ref bytes = e_.op(Op::Sub, TypeId::I64, address(last), address(base));
				const Ref before =
				    e_.op(Op::Shr, TypeId::I64, bytes, e_.i64(static_cast<uint64_t>(std::countr_zero(size))), 0, 1);
				return replace(mi.uid, e_.add(before, e_.cast(on, TypeId::I64, 1)));
			}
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
			if (nir::isFloat(type)) {
				auto v = lanesOf(inst.a);
				for (size_t half = v.size() / 2; half != 0; half /= 2) {
					for (size_t k = 0; k < half; ++k) {
						v[k] = inst.flags == 0
						           ? e_.op(Op::Add, type, v[k], v[k + half])
						           : joined(inst.flags == 1 ? VOp::Min : VOp::Max, v[k], v[k + half], false);
					}
				}
				return replace(mi.uid, v[0]);
			}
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

	/// `min` or `max` of two scalars.
	Ref joined(VOp op, Ref a, Ref b, bool isUnsigned) {
		const auto less = static_cast<uint8_t>(2 | (isUnsigned ? 8 : 0));
		return e_.select(op == VOp::Min ? e_.cmp(less, b, a) : e_.cmp(less, a, b), b, a);
	}

	void build(uint32_t uid, TypeId type, const std::vector<Ref>& lanes) {
		const auto shape = *shapeOf(type);
		if (shape.isMask()) {
			// through integers of the width that the masks of the target have, which every target compares
			const auto elem = shape.lanes * 8 <= target_.bytes ? TypeId::I64 : TypeId::I32;
			const auto ints = simd::typeOf(elem, shape.lanes);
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
};

/// The instructions of a function of a module or of one that is being edited, for `livesAcrossEnd`.
struct ModuleBody {
	const nir::Module& m;
	uint32_t f;

	[[nodiscard]] uint32_t blocks() const {
		return m.functions[f].blockCount;
	}
	[[nodiscard]] uint32_t values() const {
		return m.functions[f].instCount;
	}
	[[nodiscard]] uint32_t blockOf(uint32_t operand) const {
		return operand;
	}
	/// Calls `visit(position, uid, instruction, its list)`.
	template <class F>
	void forEachInst(uint32_t b, F&& visit) const {
		const auto& block = m.functionBlocks(f)[b];
		const auto insts = m.functionInsts(f).subspan(block.first, block.count);
		for (uint32_t i = 0; i < insts.size(); ++i) {
			auto inst = insts[i];
			const uint32_t* list = m.extra.data();
			if (listLength(inst, list) != 0) {
				list += inst.c;
				inst.c = 0;
			}
			visit(i, block.first + i, std::as_const(inst), list);
		}
	}
};
struct EditedBody {
	const MutableFunction& fn;
	std::vector<uint32_t> index = fn.blockIndex();

	[[nodiscard]] uint32_t blocks() const {
		return static_cast<uint32_t>(fn.blocks.size());
	}
	[[nodiscard]] uint32_t values() const {
		return fn.nextUid;
	}
	[[nodiscard]] uint32_t blockOf(uint32_t operand) const {
		return index[operand];
	}
	template <class F>
	void forEachInst(uint32_t b, F&& visit) const {
		const auto& insts = fn.blocks[b].insts;
		for (uint32_t i = 0; i < insts.size(); ++i) {
			visit(i, insts[i].uid, insts[i].inst, insts[i].list.data());
		}
	}
};

/// Whether a vector or mask is used after a `simd.end` that its definition came before. Passes do not have to look out
/// for it: a call that is inlined, for example, brings its end into the middle of the caller.
template <class Body>
bool livesAcrossEnd(const Body& body) {
	const uint32_t n = body.blocks();
	std::vector<std::pair<uint32_t, uint32_t>> ends; // block and position, in this order
	std::vector<uint32_t> endsOf(n + 1, 0);          // the first of a block in `ends`
	struct Place {
		uint32_t block = nir::NONE, at = 0;
	};
	std::vector<Place> definitions(body.values());
	for (uint32_t b = 0; b < n; ++b) {
		body.forEachInst(b, [&](uint32_t i, uint32_t uid, const nir::Inst& inst, const uint32_t*) {
			if (inst.op == simd::opcodeOf(VOp::End)) {
				ends.emplace_back(b, i);
			} else if (nir::isExtension(static_cast<TypeId>(inst.type))) {
				definitions[uid] = {b, i};
			}
		});
		endsOf[b + 1] = static_cast<uint32_t>(ends.size());
	}
	if (ends.empty()) {
		return false;
	}
	const auto endBetween = [&](uint32_t block, uint32_t from, uint32_t to) {
		return std::any_of(ends.begin() + endsOf[block], ends.begin() + endsOf[block + 1],
		                   [&](const auto& end) { return end.second >= from && end.second < to; });
	};
	// the value and the block of the uses in another block than the definition, or ahead of it in a loop
	std::vector<std::pair<uint32_t, uint32_t>> elsewhere;
	std::vector<std::pair<uint32_t, uint32_t>> edges; // to and from
	bool across = false;
	for (uint32_t b = 0; b < n && !across; ++b) {
		body.forEachInst(b, [&](uint32_t i, uint32_t, const nir::Inst& inst, const uint32_t* list) {
			nir::forEachRef(inst, list, nir::Level::SSA, [&](const Ref& r) {
				if (!nir::isValueRef(r) || definitions[r].block == nir::NONE) {
					return;
				}
				const auto [home, defined] = definitions[r];
				if (home == b && i > defined) {
					across |= endBetween(b, defined, i);
				} else {
					across |= endBetween(b, 0, i);
					elsewhere.emplace_back(r, b);
				}
			});
			forEachBlock(inst, list, [&](const uint32_t& to) { edges.emplace_back(body.blockOf(to), b); });
		});
	}
	if (across || elsewhere.empty()) {
		return across;
	}
	std::sort(edges.begin(), edges.end());
	std::vector<uint32_t> into(n + 1, 0); // the first edge into a block
	for (const auto& [to, from] : edges) {
		++into[to + 1];
	}
	for (uint32_t b = 0; b < n; ++b) {
		into[b + 1] += into[b];
	}
	// backwards from the uses of a value to its definition
	std::sort(elsewhere.begin(), elsewhere.end());
	std::vector<uint32_t> seen(n, nir::NONE), work; // the value that the block was last looked at for
	for (const auto& [value, block] : elsewhere) {
		const auto [home, defined] = definitions[value];
		work.assign(1, block);
		while (!work.empty()) {
			const uint32_t b = work.back();
			work.pop_back();
			for (uint32_t e = into[b]; e < into[b + 1]; ++e) {
				const uint32_t p = edges[e].second;
				if (seen[p] == value) {
					continue;
				}
				seen[p] = value;
				if (endBetween(p, p == home ? defined : 0, nir::NONE)) {
					return true;
				}
				if (p != home) {
					work.push_back(p);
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
	static bool fits(const MutableFunction& fn, const VectorTarget& target) {
		return std::all_of(fn.blocks.begin(), fn.blocks.end(), [&](const auto& block) {
			return std::all_of(block.insts.begin(), block.insts.end(),
			                   [&](const MInst& mi) { return fits(std::span(&mi.inst, 1), target); });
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
				    ends |= inst.op == simd::opcodeOf(VOp::End);
				    return simd::isVectorOp(inst.op) &&
				           !Legalizer::isLegal(
				               inst, target_,
				               [&](Ref r) {
					               return static_cast<TypeId>(nir::isConstRef(r) ? in.consts.record(r).type
					                                                             : insts[r].type);
				               },
				               in.extra, inst.c);
			    });
			return illegal || CoreOperations::applies(in, insts) || MaskFolder::applies(insts) ||
			       (ends && livesAcrossEnd(ModuleBody {in, f}));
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
			context.changes += CoreOperations(fn, out).run();
			const bool keeps = target_.isa == VectorTarget::Isa::Memory ? callsPay(fn) : fits(fn, target_);
			const auto target = keeps ? target_ : VectorTarget {};
			const uint64_t folded = MaskFolder::applies(in.functionInsts(f)) ? MaskFolder(fn, out).run() : 0;
			context.changes += folded;
			if (target.isa == VectorTarget::Isa::Memory) {
#ifdef NAUTILUS_VECTORS_IN_MEMORY
				removeDead(fn);
				context.changes += moveVectorsToMemory(fn, out);
#endif
			} else {
				context.changes += Legalizer(fn, out, target).run();
			}
			if (livesAcrossEnd(EditedBody {fn})) {
				for (auto& block : fn.blocks) {
					context.changes += std::erase_if(
					    block.insts, [](const MInst& mi) { return mi.inst.op == simd::opcodeOf(VOp::End); });
				}
			}
			encode(fn, out);
		}
		return out;
	}

private:
	VectorTarget target_;

	[[nodiscard]] bool callsPay(const MutableFunction& fn) const {
		return std::any_of(fn.blocks.begin(), fn.blocks.end(), [&](const auto& block) {
			return std::any_of(block.insts.begin(), block.insts.end(), [&](const MInst& mi) {
				const auto shape = shapeOf(static_cast<TypeId>(mi.inst.type));
				return mi.inst.op == simd::opcodeOf(VOp::Fma) || (shape && shape->lanes >= target_.callLanes);
			});
		});
	}
};

} // namespace

std::unique_ptr<Pass> makeLegalizeVectorsPass(VectorTarget target) {
	return std::make_unique<LegalizeVectorsPass>(target);
}

} // namespace nautilus::simd
