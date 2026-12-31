// `memcpy` and `memmove` of a small constant size as loads and stores. As a call, the copy of a 16-byte string or of
// the initial state of an aggregate costs every caller-saved register that is live across it, on top of the call
// itself.

#include "AsmJitCopyIntrinsics.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cstdint>
#include <cstring>

namespace nautilus::compiler::asmjit {
namespace {

constexpr uint32_t VECTOR_SIZE = 16;
constexpr size_t MAX_PARTS = 4;
constexpr uint32_t MAX_SIZE = MAX_PARTS * VECTOR_SIZE;

/// The bytes that one load and one store copy.
struct Part {
	uint32_t offset;
	uint32_t size; ///< a power of two up to VECTOR_SIZE
};

struct Parts {
	std::array<Part, MAX_PARTS> parts;
	size_t count = 0;
};

/// The last part overlaps the one before it where that saves a part: 15 bytes are 8 at 0 and 8 at 7.
constexpr Parts partsOf(uint32_t size) {
	Parts result;
	for (uint32_t offset = 0; offset < size;) {
		const uint32_t rest = size - offset;
		uint32_t part = std::min(std::bit_ceil(rest), VECTOR_SIZE);
		if (part > size) {
			part = std::bit_floor(rest);
		}
		result.parts[result.count++] = {std::min(offset, size - part), part};
		offset += part;
	}
	return result;
}

#if defined(__x86_64__) || defined(_M_X64) || defined(__i386__)

using namespace ::asmjit;
using namespace ::asmjit::x86;

/// Loads all parts before it stores any, since the parts, and with `memmove` the two areas, may overlap.
void emitCopy(AsmJitCompiler& cc, const Gp& to, const Gp& from, const Parts& copy) {
	std::array<Reg, MAX_PARTS> values;
	for (size_t i = 0; i < copy.count; ++i) {
		const auto [offset, size] = copy.parts[i];
		const Mem source = ptr(from, static_cast<int32_t>(offset), size);
		if (size == VECTOR_SIZE) {
			const Vec value = cc.new_xmm();
			cc.movups(value, source);
			values[i] = value;
			continue;
		}
		const Gp value = newInt64(cc);
		if (size == 8) {
			cc.mov(value, source);
		} else if (size == 4) {
			cc.mov(value.r32(), source);
		} else {
			cc.movzx(value.r32(), source);
		}
		values[i] = value;
	}
	for (size_t i = 0; i < copy.count; ++i) {
		const auto [offset, size] = copy.parts[i];
		const Mem target = ptr(to, static_cast<int32_t>(offset), size);
		if (size == VECTOR_SIZE) {
			cc.movups(target, values[i].as<Vec>());
			continue;
		}
		const Gp value = values[i].as<Gp>();
		cc.mov(target, size == 8 ? value : size == 4 ? Gp(value.r32()) : size == 2 ? Gp(value.r16()) : Gp(value.r8()));
	}
}

#else

using namespace ::asmjit;
using namespace ::asmjit::a64;

/// Whether part `i` and the next one are two vectors in a row, which `ldp` and `stp` copy at once.
bool startsPair(const Parts& copy, size_t i) {
	return i + 1 < copy.count && copy.parts[i].size == VECTOR_SIZE && copy.parts[i + 1].size == VECTOR_SIZE &&
	       copy.parts[i + 1].offset == copy.parts[i].offset + VECTOR_SIZE;
}

/// Loads all parts before it stores any, since the parts, and with `memmove` the two areas, may overlap.
void emitCopy(AsmJitCompiler& cc, const Gp& to, const Gp& from, const Parts& copy) {
	std::array<Reg, MAX_PARTS> values;
	for (size_t i = 0; i < copy.count; ++i) {
		values[i] = copy.parts[i].size == VECTOR_SIZE ? Reg(cc.new_vec_q()) : Reg(newInt64(cc));
	}
	for (size_t i = 0; i < copy.count; ++i) {
		const auto [offset, size] = copy.parts[i];
		const Mem source = ptr(from, static_cast<int32_t>(offset));
		if (startsPair(copy, i)) {
			cc.ldp(values[i].as<Vec>(), values[i + 1].as<Vec>(), source);
			++i;
		} else if (size == VECTOR_SIZE) {
			cc.ldur(values[i].as<Vec>(), source);
		} else if (const Gp value = values[i].as<Gp>(); size == 8) {
			cc.ldur(value.x(), source);
		} else if (size == 4) {
			cc.ldur(value.w(), source);
		} else if (size == 2) {
			cc.ldurh(value.w(), source);
		} else {
			cc.ldurb(value.w(), source);
		}
	}
	for (size_t i = 0; i < copy.count; ++i) {
		const auto [offset, size] = copy.parts[i];
		const Mem target = ptr(to, static_cast<int32_t>(offset));
		if (startsPair(copy, i)) {
			cc.stp(values[i].as<Vec>(), values[i + 1].as<Vec>(), target);
			++i;
		} else if (size == VECTOR_SIZE) {
			cc.stur(values[i].as<Vec>(), target);
		} else if (const Gp value = values[i].as<Gp>(); size == 8) {
			cc.stur(value.x(), target);
		} else if (size == 4) {
			cc.stur(value.w(), target);
		} else if (size == 2) {
			cc.sturh(value.w(), target);
		} else {
			cc.sturb(value.w(), target);
		}
	}
}

#endif

bool handleCopy(IntrinsicCallContext& ctx) {
	const auto size = ctx.immediate(2);
	if (!size.has_value() || static_cast<uint64_t>(*size) > MAX_SIZE) {
		return false;
	}
	const Gp to = std::get<Gp>(ctx.args[0]);
	emitCopy(ctx.cc, to, std::get<Gp>(ctx.args[1]), partsOf(static_cast<uint32_t>(*size)));
	if (ctx.resultIsUsed) {
		// in a register of its own: the lowering may compute the only user of the result in place
		const Gp result = newInt64(ctx.cc);
		ctx.cc.mov(result, to);
		ctx.result = AsmReg(result);
	}
	return true;
}

} // namespace

const AsmJitIntrinsic* copyIntrinsic(IntrinsicTarget target) {
	void* (*const copy)(void*, const void*, size_t) = &std::memcpy;
	void* (*const move)(void*, const void*, size_t) = &std::memmove;
	if (target != reinterpret_cast<void*>(copy) && target != reinterpret_cast<void*>(move)) {
		return nullptr;
	}
	constexpr uint32_t SIZE_OPERAND = 1u << 2;
	static const AsmJitIntrinsic intrinsic {handleCopy, SIZE_OPERAND};
	return &intrinsic;
}

} // namespace nautilus::compiler::asmjit
