#pragma once

// The mapping between the attributes of the C++ API (`FunctionAttributes`) and the guarantee bits of NIR
// (13-nir-spec.md §4.6.2). One definition for the tracers, the link step and the tests.

#include "nautilus/common/FunctionAttributes.hpp"
#include "nautilus/nir/Records.hpp"
#include <cstdint>

namespace nautilus::nir {

/// The bits of `a`: `modRefInfo` and `argMemOnly` give the memory bits, `noUnwind` and `willReturn` their own. A
/// declared `pure` or `readonly` (a callee that writes nothing) also gets `willReturn`: a callee with no side effects
/// is declared to terminate (§4.6.2, 06 §3.3). `AttrDeclared` marks bits that a user stated.
inline uint32_t attributeBits(const FunctionAttributes& a) {
	uint32_t bits = 0;
	const bool readsNothing = a.modRefInfo == ModRefInfo::NoModRef || a.modRefInfo == ModRefInfo::Mod;
	const bool writesNothing = a.modRefInfo == ModRefInfo::NoModRef || a.modRefInfo == ModRefInfo::Ref;
	if (writesNothing) {
		bits |= AttrNoArgWrite | AttrNoOtherWrite;
	}
	if (readsNothing) {
		bits |= AttrNoArgRead | AttrNoOtherRead;
	}
	if (a.argMemOnly) {
		bits |= AttrNoOtherRead | AttrNoOtherWrite;
	}
	if (a.willReturn || (a.declared && writesNothing)) {
		bits |= AttrWillReturn;
	}
	if (a.noUnwind) {
		bits |= AttrNoUnwind;
	}
	if (a.declared) {
		bits |= AttrDeclared;
	}
	return bits;
}

/// The attributes that state `bits`, as far as `FunctionAttributes` can: a half guarantee (no read through arguments
/// only) is none it can state.
inline FunctionAttributes attributesFromBits(uint32_t bits) {
	constexpr uint32_t noRead = AttrNoArgRead | AttrNoOtherRead;
	constexpr uint32_t noWrite = AttrNoArgWrite | AttrNoOtherWrite;
	constexpr uint32_t noOther = AttrNoOtherRead | AttrNoOtherWrite;
	const bool reads = (bits & noRead) != noRead;
	const bool writes = (bits & noWrite) != noWrite;
	FunctionAttributes attributes;
	attributes.modRefInfo =
	    reads ? (writes ? ModRefInfo::ModRef : ModRefInfo::Ref) : (writes ? ModRefInfo::Mod : ModRefInfo::NoModRef);
	attributes.argMemOnly = (reads || writes) && (bits & noOther) == noOther;
	attributes.willReturn = (bits & AttrWillReturn) != 0;
	attributes.noUnwind = (bits & AttrNoUnwind) != 0;
	attributes.declared = (bits & AttrDeclared) != 0;
	return attributes;
}

} // namespace nautilus::nir
