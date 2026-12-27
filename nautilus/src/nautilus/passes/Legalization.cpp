#include "nautilus/passes/Legalization.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/ExtensionIds.hpp"
#include "nautilus/passes/MutableFunction.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <iterator>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace nautilus::passes {

using nir::isExtension;
using nir::NONE;
using nir::Op;
using nir::Ref;
using nir::TypeId;
using nir::TypeWord;

bool usesExtensions(const nir::Module& module) {
	if (nir::extensionBits(module.insts) != 0) {
		return true;
	}
	// (the constants of extension types are the ones with bytes in the pool, however small: most modules have none)
	const auto constants = module.consts.records();
	return !module.consts.bytes().empty() && std::any_of(constants.begin(), constants.end(), [](const auto& constant) {
		return nir::isExtension(static_cast<TypeId>(constant.type));
	});
}

namespace {

/// The alignment code (13 §5.6) of a guaranteed alignment of `align` bytes for an access of `natural` bytes.
uint8_t alignmentCode(uint32_t align, uint32_t natural) {
	if (align >= natural) {
		return 0;
	}
	uint8_t code = 1;
	while ((1u << code) <= align) {
		++code;
	}
	return code;
}

/// The bytes an access with this code guarantees.
uint32_t alignmentOf(uint8_t code, uint32_t natural) {
	return code == 0 ? natural : 1u << (code - 1);
}

class Legalizer {
public:
	Legalizer(const nir::Module& in, const ExtensionTarget& target)
	    : in_(in), target_(target), registry_(ext::ExtensionRegistry::instance()), out_(copyForRewrite(in)) {
	}

	nir::Module run() {
		// the signatures first: a call is rewritten with its callee, which may come later in the module
		functionSignature_.reserve(in_.functions.size());
		for (const auto& function : in_.functions) {
			functionSignature_.push_back(internalSignature(function));
		}
		callees_.assign(in_.callees.size(), std::nullopt);
		convertInternalCallees();
		for (uint32_t f = 0; f < in_.functions.size(); ++f) {
			lowerFunction(f);
		}
		return std::move(out_);
	}

private:
	// ---- types ---------------------------------------------------------------------------------------------------

	const ext::TypeInfo& typeInfo(TypeId type) const {
		const auto* info = registry_.type(static_cast<uint8_t>(type));
		if (info == nullptr) {
			throw UnsupportedExtension("the extension type #" + std::to_string(static_cast<unsigned>(type)) +
			                           " is not registered");
		}
		return *info;
	}
	bool kept(TypeId type) const {
		return !isExtension(type) || (target_.keepsType && target_.keepsType(type));
	}
	bool lowered(TypeWord word) const {
		return !kept(nir::typeOf(word));
	}
	/// Whether the type is lowered to its parts rather than to a slot.
	bool inParts(TypeId type) const {
		const auto& info = typeInfo(type);
		return info.regClass == ext::RegClass::MultiPart && info.size == 8u * info.parts;
	}

	// ---- signatures and callees ------------------------------------------------------------------------------------

	/// How the callee of a call takes the values of extension types.
	struct Convention {
		uint32_t callee = NONE;
		bool outPointer = false;
		std::vector<bool> byPointer; // per parameter
	};

	/// `signature` with the types in `convert` through pointers.
	template <class Convert>
	uint32_t convertSignature(uint32_t signature, const Convert& convert, Convention& convention) {
		const auto record = out_.signatures[signature];
		std::vector<TypeWord> params;
		TypeWord result = record.result;
		const auto pointer = nir::makeTypeWord(TypeId::Ptr);
		if (convert(record.result)) {
			convention.outPointer = true;
			result = nir::makeTypeWord(TypeId::Void);
			params.push_back(pointer);
		}
		for (uint32_t p = 0; p < record.paramCount; ++p) {
			const auto word = out_.paramType(record, p);
			convention.byPointer.push_back(convert(word));
			params.push_back(convention.byPointer.back() ? pointer : word);
		}
		return out_.internSignature(result, params);
	}

	/// The attributes of a function whose values of extension types moved behind pointers: it now reads its arguments'
	/// slots and writes the one of its result (13 §4.6.2: bits 0 and 1 speak of memory reached through arguments).
	static uint32_t convertAttributes(uint32_t attrs, const Convention& convention) {
		if (std::find(convention.byPointer.begin(), convention.byPointer.end(), true) != convention.byPointer.end()) {
			attrs &= ~uint32_t(nir::AttrNoArgRead);
		}
		return convention.outPointer ? attrs & ~uint32_t(nir::AttrNoArgWrite) : attrs;
	}

	bool usesLoweredTypes(uint32_t signature) const {
		const auto& record = out_.signatures[signature];
		bool any = lowered(record.result);
		for (uint32_t p = 0; p < record.paramCount; ++p) {
			any = any || lowered(out_.paramType(record, p));
		}
		return any;
	}

	Convention internalSignature(const nir::FunctionRecord& function) {
		Convention convention;
		if (!usesLoweredTypes(function.signature)) {
			convention.callee = function.signature;
			convention.byPointer.assign(out_.signatures[function.signature].paramCount, false);
			return convention;
		}
		if (function.visibility != static_cast<uint8_t>(nir::Visibility::Internal)) {
			throw UnsupportedExtension("the exported function '" + std::string(in_.name(function.nameId)) +
			                           "' has an extension type in its signature, which this backend cannot pass by "
			                           "value");
		}
		convention.callee = convertSignature(function.signature, [&](TypeWord w) { return lowered(w); }, convention);
		return convention;
	}

	/// The entries of the callee table for functions of the module, changed in place with the signatures of the
	/// functions: an entry that nothing calls has to match its function as well (NIR-V032).
	void convertInternalCallees() {
		bool changed = false;
		for (uint32_t c = 0; c < in_.callees.size(); ++c) {
			const auto& record = in_.callees[c];
			if (record.kind == static_cast<uint8_t>(nir::CalleeKind::Internal) && usesLoweredTypes(record.signature)) {
				const auto& convention = functionSignature_[record.target];
				out_.callees[c].signature = convention.callee;
				out_.callees[c].attrs = convertAttributes(record.attrs, convention);
				changed = true;
			}
		}
		if (changed) {
			out_.rebuildIndexes();
		}
	}

	/// The callee to call instead of `callee`, and how it takes its arguments.
	const Convention& calleeOf(uint32_t callee) {
		if (callees_[callee]) {
			return *callees_[callee];
		}
		Convention convention;
		auto record = in_.callees[callee];
		const auto kind = static_cast<nir::CalleeKind>(record.kind);
		if (kind == nir::CalleeKind::Intrinsic) {
			// a C function in the pointer convention, whatever the backend keeps itself
			record.signature =
			    convertSignature(record.signature, [](TypeWord w) { return isExtension(nir::typeOf(w)); }, convention);
			record.attrs = convertAttributes(record.attrs, convention);
			convention.callee = out_.internCallee(record);
		} else if (!usesLoweredTypes(record.signature)) {
			convention.callee = callee;
			convention.byPointer.assign(out_.signatures[record.signature].paramCount, false);
		} else if (kind == nir::CalleeKind::Internal) {
			convention = functionSignature_[record.target];
			convention.callee = callee; // see convertInternalCallees
		} else {
			throw UnsupportedExtension(
			    "a call of an external or imported function passes a value of an extension type, which this backend "
			    "cannot pass by value; register the function as an intrinsic");
		}
		callees_[callee] = std::move(convention);
		return *callees_[callee];
	}

	uint32_t intrinsicCallee(uint32_t intrinsic) {
		const auto [entry, inserted] = intrinsicCallees_.try_emplace(intrinsic, NONE);
		if (inserted) {
			const auto& info = *registry_.intrinsic(intrinsic);
			nir::CalleeRecord record {};
			record.kind = static_cast<uint8_t>(nir::CalleeKind::Intrinsic);
			record.signature =
			    out_.internSignature(info.signature[0], std::span<const uint32_t>(info.signature).subspan(1));
			record.attrs = info.attrs;
			record.target = nir::internIntrinsic(out_, intrinsic);
			entry->second = out_.internCallee(record);
		}
		return entry->second;
	}

	// ---- the values of the function --------------------------------------------------------------------------------

	/// Where a value of a lowered type is.
	struct Place {
		enum class Kind : uint8_t { None, Parts, Slot, Address } kind = Kind::None;
		uint32_t slot = NONE;   // Slot: the alloca
		Ref address = NONE;     // Address: a pointer parameter
		std::vector<Ref> parts; // Parts
		uint32_t block = NONE;  // the block that defines it
		uint32_t lastUse = 0;   // in that block: the position of the last instruction that reads it
		bool blockLocal = true; // no other block reads it
	};

	/// The free slots of one size and alignment, the one that was freed first in front. A function has few sizes, and
	/// a slot of another size is never looked at when one is asked for.
	struct FreeSlots {
		uint32_t size, align;
		std::vector<uint32_t> slots;
		size_t next = 0; // the slots before this one are in use again
	};
	FreeSlots& freeSlotsOf(uint32_t size, uint32_t align) {
		for (auto& free : freeSlots_) {
			if (free.size == size && free.align == align) {
				return free;
			}
		}
		return freeSlots_.emplace_back(FreeSlots {size, align, {}, 0});
	}

	Ref append(MInst inst) {
		inst.uid = fn_.freshUid();
		inst.location = location_;
		inst.region = region_;
		const auto uid = inst.uid;
		code_->push_back(std::move(inst));
		return uid;
	}
	Ref emit(Op op, TypeId type, uint8_t flags, uint32_t a, uint32_t b = 0, uint32_t c = 0) {
		MInst mi;
		mi.inst = nir::Inst {static_cast<uint16_t>(op), static_cast<uint8_t>(type), flags, a, b, c};
		return append(std::move(mi));
	}
	Ref constant(TypeId type, uint64_t bits) {
		return out_.consts.intern(type, nir::Provenance::Literal, bits);
	}
	Ref offsetBy(Ref address, uint32_t offset) {
		return offset == 0 ? address : emit(Op::Add, TypeId::Ptr, 0, address, constant(TypeId::I64, offset));
	}
	TypeId typeOf(Ref value) const {
		return nir::isConstRef(value) ? static_cast<TypeId>(out_.consts.record(value).type) : types_[value];
	}

	/// A slot nothing else uses. The slots of values that only their block reads, and of temporaries, are used again
	/// for other such values; a value that another block reads keeps its slot for itself, since a loop may run any
	/// block while it is live.
	uint32_t newSlot(TypeId type, bool shared) {
		const auto& info = typeInfo(type);
		if (shared) {
			if (auto& free = freeSlotsOf(info.size, info.align); free.next != free.slots.size()) {
				return free.slots[free.next++];
			}
		}
		fn_.allocas.push_back(nir::AllocaRecord {info.size, info.align});
		return static_cast<uint32_t>(fn_.allocas.size() - 1);
	}
	void freeSlot(uint32_t slot) {
		freeSlotsOf(fn_.allocas[slot].size, fn_.allocas[slot].align).slots.push_back(slot);
	}
	/// A slot that is free again after the instruction being lowered.
	Ref temporary(TypeId type) {
		temporaries_.push_back(newSlot(type, true));
		return slotAddress(temporaries_.back());
	}
	Ref slotAddress(uint32_t slot) {
		return emit(Op::Alloca, TypeId::Ptr, 0, slot);
	}

	std::span<const std::byte> constantBytes(Ref value) {
		const auto& record = out_.consts.record(value);
		return out_.consts.wideBytes(record, typeInfo(static_cast<TypeId>(record.type)).size);
	}

	/// The parts of a value of a multi-part type that is lowered.
	std::vector<Ref> partsOf(Ref value) {
		if (!nir::isConstRef(value)) {
			return places_[value].parts;
		}
		const auto bytes = constantBytes(value);
		std::vector<uint64_t> words(bytes.size() / 8);
		std::memcpy(words.data(), bytes.data(), words.size() * 8);
		std::vector<Ref> parts;
		for (auto word : words) {
			parts.push_back(constant(TypeId::I64, word));
		}
		return parts;
	}

	/// A pointer to the bytes of a value of an extension type, for a reader that does not write them.
	Ref addressOf(Ref value) {
		const auto type = typeOf(value);
		if (nir::isConstRef(value)) {
			const auto view = constantBytes(value);
			const std::vector<std::byte> bytes(view.begin(), view.end());
			return emit(Op::DataAddr, TypeId::Ptr, 0, out_.internData(bytes, typeInfo(type).align));
		}
		const auto& place = places_[value];
		switch (place.kind) {
		case Place::Kind::Slot:
			return slotAddress(place.slot);
		case Place::Kind::Address:
			return place.address;
		case Place::Kind::Parts: {
			const auto address = temporary(type);
			storeParts(address, partsOf(value), 0);
			return address;
		}
		case Place::Kind::None:
			break;
		}
		const auto address = temporary(type);
		emit(Op::Store, TypeId::Void, 0, address, value);
		return address;
	}

	void storeParts(Ref address, const std::vector<Ref>& parts, uint8_t code) {
		for (uint32_t p = 0; p < parts.size(); ++p) {
			emit(Op::Store, TypeId::Void, code, offsetBy(address, 8 * p), parts[p]);
		}
	}
	std::vector<Ref> loadParts(Ref address, uint32_t count, uint8_t code) {
		std::vector<Ref> parts;
		for (uint32_t p = 0; p < count; ++p) {
			parts.push_back(emit(Op::Load, TypeId::I64, code, offsetBy(address, 8 * p)));
		}
		return parts;
	}

	/// Copies a value of `type` between two addresses that are equal or do not overlap.
	void copy(TypeId type, Ref to, uint32_t toAlign, Ref from, uint32_t fromAlign) {
		const auto& info = typeInfo(type);
		if (info.copyIntrinsic != NONE && target_.expandsCall &&
		    target_.expandsCall(registry_.intrinsic(info.copyIntrinsic)->fallback)) {
			call(intrinsicCallee(info.copyIntrinsic), {to, from}, TypeId::Void);
			return;
		}
		uint32_t offset = 0;
		for (const auto piece : {TypeId::I64, TypeId::I32, TypeId::I16, TypeId::I8}) {
			const auto size = nir::sizeOf(piece);
			for (; offset + size <= info.size; offset += size) {
				const auto value = emit(Op::Load, piece, alignmentCode(fromAlign, size), offsetBy(from, offset));
				emit(Op::Store, TypeId::Void, alignmentCode(toAlign, size), offsetBy(to, offset), value);
			}
		}
	}

	Ref call(uint32_t callee, const std::vector<Ref>& args, TypeId result) {
		MInst mi;
		mi.inst = nir::Inst {static_cast<uint16_t>(Op::Call), static_cast<uint8_t>(result), 0, callee, 0, 0};
		mi.list.push_back(static_cast<uint32_t>(args.size()));
		mi.list.insert(mi.list.end(), args.begin(), args.end());
		mi.list.push_back(nir::NO_UNWIND);
		mi.list.push_back(NONE);
		return append(std::move(mi));
	}

	/// The slot of the result of the instruction `uid`.
	Ref resultSlot(uint32_t uid, TypeId type) {
		auto& place = places_[uid];
		place.kind = Place::Kind::Slot;
		place.slot = newSlot(type, place.blockLocal);
		return slotAddress(place.slot);
	}
	void setParts(uint32_t uid, std::vector<Ref> parts) {
		places_[uid].kind = Place::Kind::Parts;
		places_[uid].parts = std::move(parts);
	}
	/// Makes `value` the replacement of the instruction `uid`.
	void replace(uint32_t uid, Ref value) {
		replacement_[uid] = value;
	}

	/// Where a function that returns a value of `type` through a pointer writes it: the slot of the result, or a
	/// temporary whose contents `finishResult` loads.
	Ref resultAddress(uint32_t uid, TypeId type) {
		return kept(type) || inParts(type) ? temporary(type) : resultSlot(uid, type);
	}
	void finishResult(uint32_t uid, TypeId type, Ref address) {
		if (kept(type)) {
			replace(uid, emit(Op::Load, type, 0, address));
		} else if (inParts(type)) {
			setParts(uid, loadParts(address, typeInfo(type).parts, 0));
		}
	}

	// ---- extension operations
	// ----------------------------------------------------------------------------------------

	class Expander final : public ext::ExpandContext {
	public:
		Expander(Legalizer& legalizer, uint8_t instFlags, std::vector<std::vector<Ref>> operands, size_t parts)
		    : legalizer_(legalizer), operands_(std::move(operands)), result(parts, NONE) {
			flags = instFlags;
		}
		Ref operand(uint32_t operand, uint32_t part) const override {
			return operands_.at(operand).at(part);
		}
		Ref emit(Op op, TypeId type, uint8_t instFlags, uint32_t a, uint32_t b, uint32_t c) override {
			return legalizer_.emit(op, type, instFlags, a, b, c);
		}
		Ref constant(TypeId type, uint64_t bits) override {
			return legalizer_.constant(type, bits);
		}
		void setResult(uint32_t part, Ref value) override {
			result.at(part) = value;
		}

	private:
		Legalizer& legalizer_;
		std::vector<std::vector<Ref>> operands_;

	public:
		std::vector<Ref> result;
	};

	void lowerOperation(MInst& mi) {
		const auto& info = *registry_.op(mi.inst.op);
		const auto resultType = static_cast<TypeId>(mi.inst.type);
		bool keepsAll = kept(resultType), anyKeptExtension = isExtension(resultType) && kept(resultType);
		std::vector<Ref> operands;
		forEachValue(std::as_const(mi), [&](const Ref& r) {
			operands.push_back(r);
			const auto type = typeOf(r);
			keepsAll = keepsAll && kept(type);
			anyKeptExtension = anyKeptExtension || (isExtension(type) && kept(type));
		});
		if (keepsAll && target_.lowersOp && target_.lowersOp(mi.inst.op)) {
			keep(mi);
			return;
		}
		const bool hasFallback = info.nativeFallback != nullptr;
		if (!hasFallback && !info.expand) {
			throw UnsupportedExtension("NIR-V072: the extension operation '" + info.name +
			                           "' is restricted to other targets and has no fallback");
		}
		const bool expandsCall = hasFallback && target_.expandsCall && target_.expandsCall(info.nativeFallback);
		if (info.expand && (!hasFallback || (target_.useExpansions && !expandsCall && !anyKeptExtension))) {
			expandOperation(mi, info, resultType, operands);
			return;
		}
		// the fields and payload words in order (04 §3.3)
		std::vector<Ref> args;
		const auto address = isExtension(resultType) ? resultAddress(mi.uid, resultType) : NONE;
		if (address != NONE) {
			args.push_back(address);
		}
		for (auto r : operands) {
			args.push_back(isExtension(typeOf(r)) ? addressOf(r) : r);
		}
		const auto result =
		    call(intrinsicCallee(info.fallbackIntrinsic), args, address != NONE ? TypeId::Void : resultType);
		if (address != NONE) {
			finishResult(mi.uid, resultType, address);
		} else if (resultType != TypeId::Void) {
			replace(mi.uid, result);
		}
	}

	void expandOperation(MInst& mi, const ext::ExtOpInfo& info, TypeId resultType, const std::vector<Ref>& operands) {
		std::vector<std::vector<Ref>> values;
		for (auto r : operands) {
			const auto type = typeOf(r);
			values.push_back(!isExtension(type) || kept(type) ? std::vector<Ref> {r}
			                 : inParts(type)                  ? partsOf(r)
			                                                  : std::vector<Ref> {addressOf(r)});
		}
		const bool resultParts = isExtension(resultType) && !kept(resultType) && inParts(resultType);
		const size_t count = resultType == TypeId::Void ? 0 : resultParts ? typeInfo(resultType).parts : 1;
		Expander context(*this, mi.inst.flags, std::move(values), count);
		info.expand(context);
		if (std::find(context.result.begin(), context.result.end(), NONE) != context.result.end()) {
			throw UnsupportedExtension("the expansion of '" + info.name + "' does not set its result");
		}
		if (resultParts) {
			setParts(mi.uid, std::move(context.result));
		} else if (isExtension(resultType) && !kept(resultType)) {
			// the address of the value the expansion built in memory
			copy(resultType, resultSlot(mi.uid, resultType), typeInfo(resultType).align, context.result[0],
			     typeInfo(resultType).align);
		} else if (count != 0) {
			replace(mi.uid, context.result[0]);
		}
	}

	// ---- core instructions
	// -------------------------------------------------------------------------------------------

	/// Appends the instruction unchanged; its operands of core and kept types are replaced at the end.
	void keep(MInst& mi) {
		code_->push_back(std::move(mi));
	}

	void lowerInstruction(MInst& mi) {
		location_ = mi.location;
		region_ = mi.region;
		if (mi.inst.op >= nir::FIRST_EXTENSION_OP) {
			lowerOperation(mi);
			return;
		}
		const auto type = static_cast<TypeId>(mi.inst.type);
		switch (static_cast<Op>(mi.inst.op)) {
		case Op::Load:
			if (!kept(type)) {
				const auto code = static_cast<uint8_t>(mi.inst.flags & 0xF);
				const auto align = alignmentOf(code, typeInfo(type).align);
				if (inParts(type)) {
					setParts(mi.uid, loadParts(mi.inst.a, typeInfo(type).parts, alignmentCode(align, 8)));
				} else {
					copy(type, resultSlot(mi.uid, type), typeInfo(type).align, mi.inst.a, align);
				}
				return;
			}
			break;
		case Op::Store: {
			const auto stored = typeOf(mi.inst.b);
			if (!kept(stored)) {
				const auto code = static_cast<uint8_t>(mi.inst.flags & 0xF);
				const auto align = alignmentOf(code, typeInfo(stored).align);
				if (inParts(stored)) {
					storeParts(mi.inst.a, partsOf(mi.inst.b), alignmentCode(align, 8));
				} else {
					copy(stored, mi.inst.a, align, addressOf(mi.inst.b), typeInfo(stored).align);
				}
				return;
			}
			break;
		}
		case Op::Select:
			if (!kept(type)) {
				lowerSelect(mi, type);
				return;
			}
			break;
		case Op::Call:
			lowerCall(mi, type);
			return;
		case Op::CallIndirect:
			if (usesLoweredTypes(mi.inst.b)) {
				throw UnsupportedExtension(
				    "an indirect call passes a value of an extension type, which this backend cannot pass by value");
			}
			break;
		case Op::FuncAddr:
			if (calleeOf(mi.inst.a).callee != mi.inst.a) {
				throw UnsupportedExtension("the address of a function with an extension type in its signature, "
				                           "which this backend cannot pass by value");
			}
			break;
		case Op::Ret:
			if (mi.inst.a != NONE && !kept(typeOf(mi.inst.a))) {
				const auto returned = typeOf(mi.inst.a);
				const auto align = typeInfo(returned).align;
				if (inParts(returned)) {
					storeParts(outPointer_, partsOf(mi.inst.a), 0);
				} else {
					copy(returned, outPointer_, align, addressOf(mi.inst.a), align);
				}
				mi.inst.a = NONE;
			}
			break;
		default:
			break;
		}
		keep(mi);
	}

	void lowerSelect(MInst& mi, TypeId type) {
		if (inParts(type)) {
			const auto taken = partsOf(mi.inst.b), other = partsOf(mi.inst.c);
			std::vector<Ref> parts;
			for (size_t p = 0; p < taken.size(); ++p) {
				parts.push_back(emit(Op::Select, TypeId::I64, 0, mi.inst.a, taken[p], other[p]));
			}
			setParts(mi.uid, std::move(parts));
			return;
		}
		const auto align = typeInfo(type).align;
		const auto taken = addressOf(mi.inst.b), other = addressOf(mi.inst.c);
		const auto source = emit(Op::Select, TypeId::Ptr, 0, mi.inst.a, taken, other);
		copy(type, resultSlot(mi.uid, type), align, source, align);
	}

	void lowerCall(MInst& mi, TypeId type) {
		const auto& convention = calleeOf(mi.inst.a);
		mi.inst.a = convention.callee;
		std::vector<uint32_t> list {0};
		Ref address = NONE;
		if (convention.outPointer) {
			address = resultAddress(mi.uid, type);
			list.push_back(address);
			mi.inst.type = static_cast<uint8_t>(TypeId::Void);
		}
		const uint32_t argc = mi.list[0];
		for (uint32_t i = 0; i < argc; ++i) {
			const auto arg = mi.list[1 + i];
			list.push_back(convention.byPointer[i] ? addressOf(arg) : arg);
		}
		list[0] = static_cast<uint32_t>(list.size() - 1);
		list.insert(list.end(), mi.list.begin() + 1 + argc, mi.list.end());
		mi.list = std::move(list);
		const auto uid = mi.uid;
		if (convention.outPointer) {
			mi.uid = fn_.freshUid(); // the call defines nothing now: the old name is the loaded value's
		}
		keep(mi);
		if (convention.outPointer) {
			finishResult(uid, type, address);
		}
	}

	// ---- control flow
	// --------------------------------------------------------------------------------------------------

	/// The arguments of the block with uid `block`, lowered: `args` keeps the ones in parts and of kept types, and the
	/// ones in slots are copied.
	std::vector<Ref> edgeArguments(uint32_t block, const std::vector<Ref>& args) {
		const auto& params = blockParams_[blockIndex_[block]];
		std::vector<Ref> result;
		struct Move {
			TypeId type;
			uint32_t slot;
			Ref value;
			bool aliased = false;
		};
		std::vector<Move> moves;
		for (size_t i = 0; i < args.size(); ++i) {
			const auto type = types_[params[i]];
			if (kept(type)) {
				result.push_back(args[i]);
			} else if (inParts(type)) {
				const auto parts = partsOf(args[i]);
				result.insert(result.end(), parts.begin(), parts.end());
			} else if (const auto slot = places_[params[i]].slot;
			           nir::isConstRef(args[i]) || places_[args[i]].slot != slot) {
				moves.push_back({type, slot, args[i]});
			}
		}
		// the copies happen at once: a source that another copy overwrites is saved first
		if (moves.size() > 1) {
			++edge_;
			written_.resize(fn_.allocas.size(), 0);
			for (const auto& move : moves) {
				written_[move.slot] = edge_;
			}
		}
		for (auto& move : moves) {
			if (nir::isConstRef(move.value)) {
				continue;
			}
			const uint32_t source = places_[move.value].slot;
			move.aliased = moves.size() > 1 && source != NONE && written_[source] == edge_;
		}
		std::vector<Ref> sources;
		for (const auto& move : moves) {
			auto source = addressOf(move.value);
			if (move.aliased) {
				const auto saved = temporary(move.type);
				copy(move.type, saved, typeInfo(move.type).align, source, typeInfo(move.type).align);
				source = saved;
			}
			sources.push_back(source);
		}
		for (size_t i = 0; i < moves.size(); ++i) {
			const auto align = typeInfo(moves[i].type).align;
			copy(moves[i].type, slotAddress(moves[i].slot), align, sources[i], align);
		}
		return result;
	}

	bool hasSlotParams(uint32_t block) const {
		const auto& params = blockParams_[blockIndex_[block]];
		return std::any_of(params.begin(), params.end(),
		                   [&](uint32_t uid) { return !kept(types_[uid]) && !inParts(types_[uid]); });
	}

	void lowerTerminator(MInst& mi, std::vector<MBlock>& blocks) {
		location_ = mi.location;
		region_ = mi.region;
		switch (static_cast<Op>(mi.inst.op)) {
		case Op::Br: {
			const std::vector<Ref> args(mi.list.begin() + 1, mi.list.end());
			mi.list = edgeArguments(mi.inst.a, args);
			mi.list.insert(mi.list.begin(), static_cast<uint32_t>(mi.list.size()));
			keep(mi);
			return;
		}
		case Op::CondBr: {
			const uint32_t probability = mi.list[0], trueCount = mi.list[1];
			const std::vector<Ref> trueArgs(mi.list.begin() + 2, mi.list.begin() + 2 + trueCount);
			uint32_t falseBlock = mi.list[2 + trueCount];
			const std::vector<Ref> falseArgs(mi.list.begin() + 4 + trueCount, mi.list.end());
			auto* here = code_;
			std::vector<MBlock> splits;
			// copies into slots belong to one edge only, so such an edge gets a block of its own
			auto edge = [&](uint32_t& target, const std::vector<Ref>& args) {
				if (!hasSlotParams(target)) {
					return edgeArguments(target, args);
				}
				MBlock split;
				split.uid = fn_.freshBlockUid();
				code_ = &split.insts;
				MInst branch;
				branch.inst = nir::Inst {static_cast<uint16_t>(Op::Br), 0, 0, target, 0, 0};
				branch.list = edgeArguments(target, args);
				branch.list.insert(branch.list.begin(), static_cast<uint32_t>(branch.list.size()));
				append(std::move(branch));
				code_ = here;
				target = split.uid;
				splits.push_back(std::move(split));
				return std::vector<Ref> {};
			};
			const auto lowTrue = edge(mi.inst.b, trueArgs);
			const auto lowFalse = edge(falseBlock, falseArgs);
			mi.list = {probability, static_cast<uint32_t>(lowTrue.size())};
			mi.list.insert(mi.list.end(), lowTrue.begin(), lowTrue.end());
			mi.list.push_back(falseBlock);
			mi.list.push_back(static_cast<uint32_t>(lowFalse.size()));
			mi.list.insert(mi.list.end(), lowFalse.begin(), lowFalse.end());
			keep(mi);
			for (auto& split : splits) {
				blocks.push_back(std::move(split));
			}
			return;
		}
		default:
			lowerInstruction(mi);
		}
	}

	// ---- functions
	// -----------------------------------------------------------------------------------------------------

	void lowerFunction(uint32_t f) {
		fn_ = decode(in_, f);
		const auto& convention = functionSignature_[f];
		if (convention.callee != fn_.record.signature) {
			fn_.record.signature = convention.callee;
			fn_.record.attrs = convertAttributes(fn_.record.attrs, convention);
		}
		freeSlots_.clear();
		temporaries_.clear();
		analyze();

		// a definition is lowered before its uses: reverse postorder, whatever the layout is; the unreachable blocks go
		std::vector<std::vector<MBlock>> lowered(fn_.blocks.size());
		for (const uint32_t b : reversePostorder()) {
			auto& block = fn_.blocks[b];
			auto& blocks = lowered[b]; // the block, and the edges out of it that need a block of their own
			blocks.emplace_back();
			blocks[0].uid = block.uid;
			blocks[0].flags = block.flags;
			std::vector<MInst> code;
			code_ = &code;
			// The slots of the temporaries are free after the instruction, and so is the slot of a value that only this
			// block reads, after the last instruction that reads it. The values wait in a list per position, in the
			// order of their definitions, so that an instruction looks at the values that end with it only.
			lastReaders_.assign(block.insts.size(), {NONE, NONE});
			auto release = [&](uint32_t position) {
				for (auto slot : temporaries_) {
					freeSlot(slot);
				}
				temporaries_.clear();
				for (uint32_t uid = lastReaders_[position].first; uid != NONE; uid = nextLocal_[uid]) {
					freeSlot(places_[uid].slot);
				}
			};
			auto freeAfterLastUse = [&](uint32_t uid, uint32_t position) {
				auto& [first, last] = lastReaders_[std::max(places_[uid].lastUse, position)];
				(first == NONE ? first : nextLocal_[last]) = uid;
				last = uid;
				nextLocal_[uid] = NONE;
			};
			const uint32_t args = block.argCount();
			lowerParameters(b, args, convention);
			for (uint32_t i = args; i < block.insts.size(); ++i) {
				auto& mi = block.insts[i];
				const auto uid = mi.uid;
				if (i + 1 == block.insts.size()) {
					lowerTerminator(mi, blocks);
				} else {
					lowerInstruction(mi);
				}
				if (places_[uid].kind == Place::Kind::Slot && places_[uid].blockLocal) {
					freeAfterLastUse(uid, i);
				}
				release(i);
			}
			blocks[0].insts = std::move(code);
		}
		fn_.blocks.clear();
		for (auto& blocks : lowered) {
			std::move(blocks.begin(), blocks.end(), std::back_inserter(fn_.blocks));
		}
		replacement_.resize(fn_.nextUid, NONE);
		substitute(fn_, replacement_);
		encode(fn_, out_);
	}

	std::vector<uint32_t> reversePostorder() const {
		std::vector<std::vector<uint32_t>> next(fn_.blocks.size());
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			for (const auto& mi : fn_.blocks[b].insts) {
				forEachBlock(mi, [&](const uint32_t& uid) { next[b].push_back(blockIndex_[uid]); });
			}
		}
		std::vector<uint32_t> order;
		std::vector<char> seen(fn_.blocks.size(), 0);
		std::vector<std::pair<uint32_t, size_t>> work {{0, 0}};
		seen[0] = 1;
		while (!work.empty()) {
			auto& [b, i] = work.back();
			if (i == next[b].size()) {
				order.push_back(b);
				work.pop_back();
				continue;
			}
			const auto to = next[b][i++];
			if (!seen[to]) {
				seen[to] = 1;
				work.emplace_back(to, 0);
			}
		}
		std::reverse(order.begin(), order.end());
		return order;
	}

	/// The block arguments: those of kept types stay, those in parts become one argument per part, those in slots go.
	/// The parameters of the function are what its converted signature says.
	void lowerParameters(uint32_t b, uint32_t count, const Convention& convention) {
		auto& block = fn_.blocks[b];
		uint32_t position = 0;
		auto parameter = [&](TypeId type, uint32_t uid) {
			MInst mi;
			mi.inst = nir::Inst {static_cast<uint16_t>(Op::BlockArg), static_cast<uint8_t>(type), 0, position++, 0, 0};
			mi.uid = uid == NONE ? fn_.freshUid() : uid;
			mi.location = location_;
			mi.region = region_;
			code_->push_back(mi);
			return mi.uid;
		};
		if (b == 0) {
			outPointer_ = convention.outPointer ? parameter(TypeId::Ptr, NONE) : NONE;
		}
		for (uint32_t i = 0; i < count; ++i) {
			const auto& mi = block.insts[i];
			const auto type = static_cast<TypeId>(mi.inst.type);
			location_ = mi.location;
			region_ = mi.region;
			if (kept(type)) {
				parameter(type, mi.uid);
			} else if (b == 0) {
				const auto address = parameter(TypeId::Ptr, NONE);
				places_[mi.uid].kind = Place::Kind::Address;
				places_[mi.uid].address = address;
			} else if (inParts(type)) {
				// the names of the parts were given by `analyze`: a use may have been lowered before this block
				for (auto part : places_[mi.uid].parts) {
					parameter(TypeId::I64, part);
				}
			}
		}
		if (b == 0) {
			// a parameter in parts is loaded once, on entry
			for (uint32_t i = 0; i < count; ++i) {
				const auto uid = block.insts[i].uid;
				const auto type = static_cast<TypeId>(block.insts[i].inst.type);
				if (!kept(type) && inParts(type)) {
					setParts(uid, loadParts(places_[uid].address, typeInfo(type).parts, 0));
				}
			}
		}
	}

	/// The types of the values, the parameters of the blocks with their places, and the blocks that read each value.
	void analyze() {
		types_.assign(fn_.nextUid, TypeId::Void);
		places_.assign(fn_.nextUid, Place {});
		replacement_.assign(fn_.nextUid, NONE);
		nextLocal_.assign(fn_.nextUid, NONE);
		blockIndex_ = fn_.blockIndex();
		blockParams_.assign(fn_.blocks.size(), {});
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			for (const auto& mi : fn_.blocks[b].insts) {
				types_[mi.uid] = static_cast<TypeId>(mi.inst.type);
				places_[mi.uid].block = b;
				if (mi.inst.op == static_cast<uint16_t>(Op::BlockArg)) {
					blockParams_[b].push_back(mi.uid);
				}
			}
		}
		for (uint32_t b = 0; b < fn_.blocks.size(); ++b) {
			const auto& insts = fn_.blocks[b].insts;
			for (uint32_t i = 0; i < insts.size(); ++i) {
				forEachValue(insts[i], [&](const Ref& r) {
					if (!nir::isValueRef(r)) {
						return;
					}
					auto& place = places_[r];
					place.blockLocal = place.blockLocal && place.block == b;
					place.lastUse = std::max(place.lastUse, i);
				});
			}
		}
		for (uint32_t b = 1; b < fn_.blocks.size(); ++b) {
			for (auto uid : blockParams_[b]) {
				const auto type = types_[uid];
				if (kept(type)) {
					continue;
				}
				auto& place = places_[uid];
				if (inParts(type)) {
					place.kind = Place::Kind::Parts;
					for (uint32_t p = 0; p < typeInfo(type).parts; ++p) {
						place.parts.push_back(fn_.freshUid());
					}
				} else {
					place.kind = Place::Kind::Slot;
					place.slot = newSlot(type, false);
				}
			}
		}
	}

	const nir::Module& in_;
	const ExtensionTarget& target_;
	const ext::ExtensionRegistry& registry_;
	nir::Module out_;
	/// Per function its converted signature (in `callee`), and per callee what to call instead.
	std::vector<Convention> functionSignature_;
	std::vector<std::optional<Convention>> callees_;
	std::map<uint32_t, uint32_t> intrinsicCallees_;

	MutableFunction fn_;
	std::vector<TypeId> types_; // by uid, of the values the function had
	std::vector<Place> places_;
	std::vector<Ref> replacement_;
	std::vector<uint32_t> blockIndex_;
	std::vector<std::vector<uint32_t>> blockParams_;
	std::vector<MInst>* code_ = nullptr;
	std::vector<FreeSlots> freeSlots_;
	std::vector<uint32_t> temporaries_;
	/// Per position of the block being lowered, the first and the last of the values whose slot is free after it, and
	/// per value the next one of its position.
	std::vector<std::pair<uint32_t, uint32_t>> lastReaders_;
	std::vector<uint32_t> nextLocal_;
	/// Per slot the last edge that writes it (`edgeArguments`).
	std::vector<uint32_t> written_;
	uint32_t edge_ = 0;
	Ref outPointer_ = NONE;
	uint32_t location_ = NONE, region_ = NONE;
};

} // namespace

bool supportsExtensions(const nir::Module& module, const ExtensionTarget& target) {
	if (!target.keepsType || !target.lowersOp) {
		return !usesExtensions(module);
	}
	// (the few types of a module are asked for once)
	std::array<int8_t, 256> known {};
	const auto kept = [&](uint8_t type) {
		if (!isExtension(static_cast<TypeId>(type))) {
			return true;
		}
		if (known[type] == 0) {
			known[type] = target.keepsType(static_cast<TypeId>(type)) ? 1 : -1;
		}
		return known[type] > 0;
	};
	for (const auto& inst : module.insts) {
		if (!kept(inst.type) || (inst.op >= nir::FIRST_EXTENSION_OP && !target.lowersOp(inst.op))) {
			return false;
		}
	}
	const auto constants = module.consts.records();
	if (!std::all_of(constants.begin(), constants.end(), [&](const auto& c) { return kept(c.type); })) {
		return false;
	}
	// what a call passes by value: an intrinsic takes any extension type through a pointer (04 §3.3)
	return std::all_of(module.callees.begin(), module.callees.end(), [&](const nir::CalleeRecord& callee) {
		const bool intrinsic = callee.kind == static_cast<uint8_t>(nir::CalleeKind::Intrinsic);
		const auto passes = [&](TypeWord word) {
			const auto type = nir::typeOf(word);
			return !isExtension(type) || (!intrinsic && kept(static_cast<uint8_t>(type)));
		};
		const auto& signature = module.signatures[callee.signature];
		bool all = passes(signature.result);
		for (uint32_t p = 0; p < signature.paramCount; ++p) {
			all = all && passes(module.paramType(signature, p));
		}
		return all;
	});
}

nir::Module legalizeExtensions(const nir::Module& module, const ExtensionTarget& target) {
	return Legalizer(module, target).run();
}

} // namespace nautilus::passes
