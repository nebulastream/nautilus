#include "nautilus/compiler/backends/tbc/jit/TBCStencils.hpp"
#include "nautilus/compiler/backends/tbc/TBCOpNames.hpp"
#include "nautilus/compiler/backends/tbc/jit/TBCStencilOps.hpp"
#include <algorithm>
#include <array>
#include <type_traits>

namespace nautilus::compiler::tbc::jit {

// Select the generated stencil table matching this build's target. The .inc files are checked in and regenerated on
// demand via the tbc-regen-stencils CMake target (tools/stencils/build_stencils.py).
namespace gen {
#if defined(__x86_64__) && defined(__ELF__)
#include "generated/stencils_x86_64_elf.inc"
#define TBC_JIT_HAVE_STENCILS 1
#elif defined(__aarch64__) && defined(__ELF__)
#include "generated/stencils_aarch64_elf.inc"
#define TBC_JIT_HAVE_STENCILS 1
#elif defined(__aarch64__) && defined(__APPLE__) && defined(__MACH__)
#include "generated/stencils_arm64_macho.inc"
#define TBC_JIT_HAVE_STENCILS 1
#endif
} // namespace gen

namespace {

constexpr const StencilTable* stencilTable() {
#ifdef TBC_JIT_HAVE_STENCILS
	return &gen::kTable;
#else
	return nullptr;
#endif
}

template <class T>
constexpr OperandUse useOf(OperandRole role) {
	if constexpr (std::is_same_v<T, None> || std::is_void_v<T>) {
		return {};
	} else if constexpr (std::is_same_v<T, Imm>) {
		return {OperandRole::Immediate, RegClass::None};
	} else {
		return {role, std::is_floating_point_v<T> ? RegClass::Float : RegClass::Int};
	}
}

template <class Op>
constexpr OpcodeOperands describe() {
	constexpr bool writes = !std::is_void_v<typename Op::Result>;
	constexpr bool reads = !std::is_same_v<typename Op::A, None>;
	return {writes ? useOf<typename Op::Result>(reads ? OperandRole::ReadWrite : OperandRole::Write)
	               : useOf<typename Op::A>(OperandRole::Read),
	        useOf<typename Op::B>(OperandRole::Read), useOf<typename Op::C>(OperandRole::Read),
	        useOf<typename Op::D>(OperandRole::Read)};
}

constexpr std::array<OpcodeOperands, kOpCount> describeOpcodes() {
	using namespace ops;
	std::array<OpcodeOperands, kOpCount> table {};
#define TBC_DESCRIBE(name, type) table[opIndex(Op::name)] = describe<TBC_STRIP_PARENTHESES type>();
	TBC_STENCIL_LIST(TBC_DESCRIBE)
	TBC_IMM_ARITH_LIST(TBC_DESCRIBE)
#undef TBC_DESCRIBE
#define TBC_DESCRIBE(name, type, predicate)                                                                            \
	table[opIndex(Op::name)] = describe<BranchOnCompare<type, predicate<type>>>();
	TBC_CJMP_FUSED_LIST(TBC_DESCRIBE)
#undef TBC_DESCRIBE
	// copies whole slots, whatever is in them
	auto& select = table[opIndex(Op::SELECT)];
	select.a.cls = select.c.cls = select.d.cls = RegClass::None;
	for (auto& entry : table) {
		const OperandUse uses[] = {entry.a, entry.b, entry.c, entry.d};
		for (uint32_t i = 0; i < 4; ++i) {
			const auto role = uses[i].role;
			const bool isRead = role == OperandRole::Read || role == OperandRole::ReadWrite;
			entry.reads |= static_cast<uint8_t>(uint32_t {isRead} << i);
			entry.registers |= static_cast<uint8_t>(uint32_t {isRead || role == OperandRole::Write} << i);
		}
		entry.updates = entry.a.role == OperandRole::ReadWrite;
		entry.writes = entry.updates || entry.a.role == OperandRole::Write;
		entry.immediate = entry.c.role == OperandRole::Immediate;
	}
	return table;
}

} // namespace

constexpr std::array<OpcodeOperands, kOpCount> kOperands = describeOpcodes();

constexpr ResolvedStencils::ResolvedStencils(const StencilTable* table) : table_(table) {
	index_.fill(kMissing);
	if (table == nullptr) {
		return;
	}
	const auto* end = table->opcodes + table->opcodeCount;
	const auto resolve = [&](uint32_t op, const char* name) {
		// The generator sorts them. The builtin is one step of a constant evaluation, whose length compilers limit;
		// comparing std::string_views takes a few steps per character.
		const auto* found =
		    std::lower_bound(table->opcodes, end, name, [](const StencilOpcode& entry, const char* wanted) {
			    return __builtin_strcmp(entry.name, wanted) < 0;
		    });
		if (found == end || __builtin_strcmp(found->name, name) != 0) {
			return;
		}
		for (uint32_t i = 0; i < found->variantCount; ++i) {
			const auto& variant = table->variants[found->firstVariant + i];
			index_[op * kPlacementCount + variant.placement] = variant.stencil;
		}
	};
	for (uint16_t op = 0; op < kOpCount; ++op) {
		resolve(op, kOpNames[op]);
	}
	resolve(kSelectFloat, "SELECT_FLOAT");
}

constinit const ResolvedStencils kStencils(stencilTable());

} // namespace nautilus::compiler::tbc::jit
