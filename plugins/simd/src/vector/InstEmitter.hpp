#pragma once

#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include "nautilus/nir/Semantics.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include "vector/VectorOps.hpp"
#include <span>
#include <string_view>
#include <vector>

namespace nautilus::simd {

/// Writes instructions of a function that a pass edits, folding what is constant or a no-op on the way. `at` is where
/// they go; new constants are interned in `out`, the module the function is encoded into.
class InstEmitter {
public:
	InstEmitter(nir::Module& out, passes::MutableFunction& fn)
	    : out_(out), fn_(fn), type_(fn.nextUid, nir::TypeId::Void) {
		for (const auto& block : fn.blocks) {
			for (const auto& mi : block.insts) {
				type_[mi.uid] = static_cast<nir::TypeId>(mi.inst.type);
			}
		}
	}

	std::vector<passes::MInst>* at = nullptr;
	uint32_t location = nir::NONE, region = nir::NONE;

	nir::TypeId typeOf(nir::Ref r) const {
		return nir::isConstRef(r) ? static_cast<nir::TypeId>(out_.consts.record(r).type) : type_[r];
	}
	nir::Ref constant(nir::TypeId t, uint64_t bits) {
		return out_.consts.intern(t, nir::Provenance::Literal, nir::semantics::canon(bits, t));
	}
	nir::Ref i64(int64_t v) {
		return constant(nir::TypeId::I64, static_cast<uint64_t>(v));
	}
	std::optional<uint64_t> constOf(nir::Ref r) const {
		return nir::isConstRef(r) ? std::optional<uint64_t>(out_.consts.record(r).bits) : std::nullopt;
	}
	bool isConst(nir::Ref r, uint64_t bits) const {
		return constOf(r) == bits;
	}

	/// Appends an instruction as it is; returns its value.
	nir::Ref raw(uint16_t op, nir::TypeId type, uint8_t flags, uint32_t a, uint32_t b = 0, uint32_t c = 0,
	             std::vector<uint32_t> list = {}) {
		passes::MInst mi;
		mi.inst = nir::Inst {op, static_cast<uint8_t>(type), flags, a, b, c};
		mi.list = std::move(list);
		mi.location = location;
		mi.region = region;
		return append(std::move(mi));
	}
	/// A new name for a value of type `t` that is defined later.
	nir::Ref reserve(nir::TypeId t) {
		const auto uid = fn_.freshUid();
		type_.resize(fn_.nextUid, nir::TypeId::Void);
		type_[uid] = t;
		return uid;
	}
	/// Appends a copy of `mi` under a new name.
	nir::Ref append(passes::MInst mi) {
		mi.uid = reserve(static_cast<nir::TypeId>(mi.inst.type));
		at->push_back(std::move(mi));
		return at->back().uid;
	}

	nir::Ref op(nir::Op o, nir::TypeId type, nir::Ref a, uint32_t b = 0, uint32_t c = 0, uint8_t flags = 0) {
		return raw(static_cast<uint16_t>(o), type, flags, a, b, c);
	}
	nir::Ref vop(simd::VOp o, nir::TypeId type, uint32_t a, uint32_t b = 0, uint32_t c = 0, uint8_t flags = 0) {
		return raw(simd::opcodeOf(o), type, flags, a, b, c);
	}

	/// a + b for integers, or an address a plus an offset b.
	nir::Ref add(nir::Ref a, nir::Ref b) {
		const auto t = typeOf(a);
		if (isConst(b, 0)) {
			return a;
		}
		if (t != nir::TypeId::Ptr) {
			if (isConst(a, 0)) {
				return b;
			}
			if (const auto x = constOf(a), y = constOf(b); x && y) {
				return constant(t, *x + *y);
			}
		}
		return op(nir::Op::Add, t, a, b);
	}
	nir::Ref mul(nir::Ref a, nir::Ref b) {
		const auto t = typeOf(a);
		if (isConst(b, 1)) {
			return a;
		}
		if (const auto x = constOf(a), y = constOf(b); x && y) {
			return constant(t, *x * *y);
		}
		return op(nir::Op::Mul, t, a, b);
	}
	/// The logical `and` of two bools.
	nir::Ref both(nir::Ref a, nir::Ref b) {
		if (isConst(a, 1)) {
			return b;
		}
		return isConst(b, 1) ? a : op(nir::Op::And, nir::TypeId::Bool, a, b);
	}
	nir::Ref cast(nir::Ref a, nir::TypeId to, uint8_t kind) {
		if (const auto x = constOf(a); x && to != nir::TypeId::Ptr) {
			return constant(to, *nir::semantics::evalCast(kind, *x, typeOf(a), to));
		}
		return op(nir::Op::Cast, to, a, 0, 0, kind);
	}
	nir::Ref cmp(uint8_t flags, nir::Ref a, nir::Ref b) {
		return op(nir::Op::Cmp, nir::TypeId::Bool, a, b, 0, flags);
	}
	nir::Ref select(nir::Ref c, nir::Ref a, nir::Ref b) {
		if (const auto x = constOf(c)) {
			return *x != 0 ? a : b;
		}
		return a == b ? a : op(nir::Op::Select, typeOf(a), c, a, b);
	}
	nir::Ref load(nir::TypeId t, nir::Ref address) {
		return op(nir::Op::Load, t, address);
	}
	/// A call of the intrinsic `name`, which has no side effects and does not throw.
	nir::Ref callPure(std::string_view name, nir::TypeId result, std::vector<nir::Ref> args) {
		const auto& registry = ext::ExtensionRegistry::instance();
		const uint32_t id = *registry.findIntrinsic(name);
		const auto* info = registry.intrinsic(id);
		nir::CalleeRecord record {};
		record.kind = static_cast<uint8_t>(nir::CalleeKind::Intrinsic);
		record.target = nir::internIntrinsic(out_, id);
		record.signature =
		    out_.internSignature(info->signature[0], std::span<const nir::TypeWord>(info->signature).subspan(1));
		record.attrs = info->attrs;
		args.insert(args.begin(), static_cast<uint32_t>(args.size()));
		args.push_back(nir::NO_UNWIND);
		args.push_back(nir::NONE);
		return raw(static_cast<uint16_t>(nir::Op::Call), result, 0, out_.internCallee(record), 0, 0, std::move(args));
	}
	void store(nir::Ref address, nir::Ref value) {
		op(nir::Op::Store, nir::TypeId::Void, address, value);
	}
	void br(uint32_t block, const std::vector<nir::Ref>& args = {}) {
		std::vector<uint32_t> list {static_cast<uint32_t>(args.size())};
		list.insert(list.end(), args.begin(), args.end());
		raw(static_cast<uint16_t>(nir::Op::Br), nir::TypeId::Void, 0, block, 0, 0, std::move(list));
	}
	/// `probability` is the one of the true edge, 0 to 1.
	void condbr(nir::Ref c, uint32_t yes, const std::vector<nir::Ref>& yesArgs, uint32_t no,
	            const std::vector<nir::Ref>& noArgs, double probability) {
		std::vector<uint32_t> list {static_cast<uint32_t>(probability * 4294967294.0),
		                            static_cast<uint32_t>(yesArgs.size())};
		list.insert(list.end(), yesArgs.begin(), yesArgs.end());
		list.push_back(no);
		list.push_back(static_cast<uint32_t>(noArgs.size()));
		list.insert(list.end(), noArgs.begin(), noArgs.end());
		raw(static_cast<uint16_t>(nir::Op::CondBr), nir::TypeId::Void, 0, c, yes, 0, std::move(list));
	}
	/// A block argument; the arguments of a block come first in it.
	nir::Ref blockArg(nir::TypeId t) {
		return raw(static_cast<uint16_t>(nir::Op::BlockArg), t, 0, static_cast<uint32_t>(at->size()));
	}

	nir::Module& module() {
		return out_;
	}

private:
	nir::Module& out_;
	passes::MutableFunction& fn_;
	std::vector<nir::TypeId> type_;
};

} // namespace nautilus::simd
