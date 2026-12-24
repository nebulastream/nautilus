#include "nautilus/compiler/backends/tbc/jit/TBCStencils.hpp"
#include "nautilus/compiler/backends/tbc/jit/TBCStencilOps.hpp"
#include <algorithm>
#include <array>
#include <string_view>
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

const StencilTable* stencilTable() {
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

constexpr std::array<OpcodeOperands, kOpCount> kOperands = [] {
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
	return table;
}();

} // namespace

const OpcodeOperands& operandsOf(uint16_t op) {
	return kOperands[op];
}

ResolvedStencils::ResolvedStencils(const StencilTable* table) : table_(table) {
	if (table == nullptr) {
		return;
	}
	index_.assign(size_t {kOpCount + 1} * kPlacementCount, kMissing);
	const auto* end = table->opcodes + table->opcodeCount;
	const auto resolve = [&](uint32_t op, std::string_view name) {
		// the generator sorts them
		const auto* found = std::lower_bound(
		    table->opcodes, end, name, [](const StencilOpcode& entry, auto wanted) { return entry.name < wanted; });
		if (found == end || found->name != name) {
			return;
		}
		for (uint32_t i = 0; i < found->variantCount; ++i) {
			const auto& variant = table->variants[found->firstVariant + i];
			index_[op * kPlacementCount + variant.placement] = variant.stencil;
		}
	};
	for (uint16_t op = 0; op < kOpCount; ++op) {
		resolve(op, opName(static_cast<Op>(op)));
	}
	resolve(kSelectFloat, "SELECT_FLOAT");
}

const ResolvedStencils& resolvedStencils() {
	static const ResolvedStencils resolved(stencilTable());
	return resolved;
}

} // namespace nautilus::compiler::tbc::jit
