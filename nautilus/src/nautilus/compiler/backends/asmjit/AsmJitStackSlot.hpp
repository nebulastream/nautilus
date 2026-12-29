#pragma once

#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include <algorithm>
#include <asmjit/core.h>
#include <cstdint>

namespace nautilus::compiler::asmjit {

/// The largest alignment that AsmJit gives a stack slot. On x86 it realigns the frame, up to 64 bytes. Its AArch64
/// prologue ignores every alignment above that of SP. Neither reports an error.
template <class Compiler>
constexpr uint32_t maxStackSlotAlignment() {
	return requires(Compiler& cc) { cc.lea(cc.new_gp_ptr(), cc.new_stack(8, 8)); } ? 64 : 16;
}

/// A stack slot for an object of any alignment. One that AsmJit cannot align is larger, and its address is rounded up.
template <class Compiler>
auto newAlignedStackSlot(Compiler& cc, uint32_t size, uint32_t align) {
	constexpr auto native = maxStackSlotAlignment<Compiler>();
	return cc.new_stack(size + (align > native ? align - native : 0), std::clamp<uint32_t>(align, 1, native));
}

/// The most that the stack slots of a function may take. AsmJit's AArch64 prologue subtracts less than 16 MiB.
template <class Compiler>
constexpr uint64_t maxStackSlotBytes() {
	return maxStackSlotAlignment<Compiler>() == 64 ? nirbackend::MAX_STACK_SLOT_BYTES : uint64_t {1} << 24;
}

/// Sets `address` to the address of the object in a slot from `newAlignedStackSlot` with the same alignment.
template <class Compiler, class Gp, class Mem>
void loadStackSlotAddress(Compiler& cc, const Gp& address, const Mem& slot, uint32_t align) {
	constexpr auto native = maxStackSlotAlignment<Compiler>();
	if constexpr (native == 64) {
		cc.lea(address, slot);
	} else {
		cc.load_address_of(address, slot);
	}
	if (align > native) {
		auto constant = cc.new_gp64(); // too large for an immediate of `add` on AArch64 if the alignment is
		cc.mov(constant, uint64_t {align - native});
		if constexpr (native == 64) {
			cc.add(address, constant);
			cc.and_(address, -static_cast<int64_t>(align));
		} else {
			cc.add(address, address, constant);
			cc.and_(address, address, ~(uint64_t {align} - 1));
		}
	}
}

} // namespace nautilus::compiler::asmjit
