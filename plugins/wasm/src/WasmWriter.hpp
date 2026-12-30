#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

// The pieces of the WebAssembly binary format that the lowering writes (WebAssembly Core Specification 3.0, §5): LEB128
// integers, names, sections, and the opcodes by name. Nothing here knows about NIR.
namespace nautilus::wasm::detail {

/// A value type. `ExnRef` is the reference to a caught exception of the exception-handling proposal.
enum class ValType : uint8_t {
	I32 = 0x7F,
	I64 = 0x7E,
	F32 = 0x7D,
	F64 = 0x7C,
	V128 = 0x7B,
	FuncRef = 0x70,
	ExnRef = 0x69
};

/// The block type of a construct without parameters and results.
constexpr uint8_t BLOCK_VOID = 0x40;

/// Section ids, in the order in which a module has to list them (the tag section sits between memory and global).
enum class Section : uint8_t {
	Custom = 0,
	Type = 1,
	Import = 2,
	Function = 3,
	Table = 4,
	Memory = 5,
	Global = 6,
	Export = 7,
	Element = 9,
	Code = 10,
	Data = 11,
};

/// What an import or an export is.
enum class ExternKind : uint8_t { Function = 0, Table = 1, Memory = 2, Global = 3 };

// Opcodes. The numeric instructions of i32, i64, f32 and f64 are laid out alike, so the lowering computes most of them
// from the first of a group; the names below are the ones it uses directly.
namespace op {
constexpr uint8_t UNREACHABLE = 0x00;
constexpr uint8_t BLOCK = 0x02;
constexpr uint8_t LOOP = 0x03;
constexpr uint8_t IF = 0x04;
constexpr uint8_t ELSE = 0x05;
constexpr uint8_t THROW_REF = 0x0A;
constexpr uint8_t END = 0x0B;
constexpr uint8_t BR = 0x0C;
constexpr uint8_t BR_IF = 0x0D;
constexpr uint8_t BR_TABLE = 0x0E;
constexpr uint8_t RETURN = 0x0F;
constexpr uint8_t CALL = 0x10;
constexpr uint8_t CALL_INDIRECT = 0x11;
constexpr uint8_t DROP = 0x1A;
constexpr uint8_t SELECT = 0x1B;
constexpr uint8_t TRY_TABLE = 0x1F;
constexpr uint8_t LOCAL_GET = 0x20;
constexpr uint8_t LOCAL_SET = 0x21;
constexpr uint8_t LOCAL_TEE = 0x22;
constexpr uint8_t GLOBAL_GET = 0x23;
constexpr uint8_t GLOBAL_SET = 0x24;

constexpr uint8_t I32_LOAD = 0x28;
constexpr uint8_t I64_LOAD = 0x29;
constexpr uint8_t F32_LOAD = 0x2A;
constexpr uint8_t F64_LOAD = 0x2B;
constexpr uint8_t I32_LOAD8_U = 0x2D;
constexpr uint8_t I32_LOAD16_U = 0x2F;
constexpr uint8_t I32_STORE = 0x36;
constexpr uint8_t I64_STORE = 0x37;
constexpr uint8_t F32_STORE = 0x38;
constexpr uint8_t F64_STORE = 0x39;
constexpr uint8_t I32_STORE8 = 0x3A;
constexpr uint8_t I32_STORE16 = 0x3B;

constexpr uint8_t I32_CONST = 0x41;
constexpr uint8_t I64_CONST = 0x42;
constexpr uint8_t F32_CONST = 0x43;
constexpr uint8_t F64_CONST = 0x44;

// comparisons: eqz, eq, ne, lt_s, lt_u, gt_s, gt_u, le_s, le_u, ge_s, ge_u from I32_EQZ and from I64_EQZ; eq, ne, lt,
// gt, le, ge from F32_EQ and from F64_EQ
constexpr uint8_t I32_EQZ = 0x45;
constexpr uint8_t I32_EQ = 0x46;
constexpr uint8_t I32_NE = 0x47;
constexpr uint8_t I32_LT_S = 0x48;
constexpr uint8_t I32_LT_U = 0x49;
constexpr uint8_t I32_GT_S = 0x4A;
constexpr uint8_t I64_EQZ = 0x50;
constexpr uint8_t I64_EQ = 0x51;
constexpr uint8_t F32_EQ = 0x5B;
constexpr uint8_t F64_EQ = 0x61;

// integer arithmetic: clz, ctz, popcnt, add, sub, mul, div_s, div_u, rem_s, rem_u, and, or, xor, shl, shr_s, shr_u,
// rotl, rotr from I32_CLZ and from I64_CLZ
constexpr uint8_t I32_CLZ = 0x67;
constexpr uint8_t I32_ADD = 0x6A;
constexpr uint8_t I32_SUB = 0x6B;
constexpr uint8_t I32_AND = 0x71;
constexpr uint8_t I32_OR = 0x72;
constexpr uint8_t I32_XOR = 0x73;
constexpr uint8_t I64_CLZ = 0x79;
constexpr uint8_t I64_ADD = 0x7C;
constexpr uint8_t I64_SUB = 0x7D;
/// The offsets of the integer operations from `I32_CLZ` and `I64_CLZ`.
enum IntOp : uint8_t {
	CLZ = 0,
	CTZ = 1,
	POPCNT = 2,
	ADD = 3,
	SUB = 4,
	MUL = 5,
	DIV_S = 6,
	DIV_U = 7,
	REM_S = 8,
	REM_U = 9,
	AND = 10,
	OR = 11,
	XOR = 12,
	SHL = 13,
	SHR_S = 14,
	SHR_U = 15,
	ROTL = 16,
	ROTR = 17,
};

// float arithmetic: abs, neg, ceil, floor, trunc, nearest, sqrt, add, sub, mul, div, min, max, copysign from F32_ABS
// and from F64_ABS
constexpr uint8_t F32_ABS = 0x8B;
constexpr uint8_t F64_ABS = 0x99;
enum FloatOp : uint8_t {
	FABS = 0,
	FNEG = 1,
	FCEIL = 2,
	FFLOOR = 3,
	FTRUNC = 4,
	FNEAREST = 5,
	FSQRT = 6,
	FADD = 7,
	FSUB = 8,
	FMUL = 9,
	FDIV = 10,
	FCOPYSIGN = 13,
};

// conversions
constexpr uint8_t I32_WRAP_I64 = 0xA7;
constexpr uint8_t I64_EXTEND_I32_S = 0xAC;
constexpr uint8_t I64_EXTEND_I32_U = 0xAD;
constexpr uint8_t F32_CONVERT_I32_S = 0xB2;
constexpr uint8_t F32_CONVERT_I32_U = 0xB3;
constexpr uint8_t F32_CONVERT_I64_S = 0xB4;
constexpr uint8_t F32_CONVERT_I64_U = 0xB5;
constexpr uint8_t F32_DEMOTE_F64 = 0xB6;
constexpr uint8_t F64_CONVERT_I32_S = 0xB7;
constexpr uint8_t F64_CONVERT_I32_U = 0xB8;
constexpr uint8_t F64_CONVERT_I64_S = 0xB9;
constexpr uint8_t F64_CONVERT_I64_U = 0xBA;
constexpr uint8_t F64_PROMOTE_F32 = 0xBB;
constexpr uint8_t I32_REINTERPRET_F32 = 0xBC;
constexpr uint8_t I64_REINTERPRET_F64 = 0xBD;
constexpr uint8_t F32_REINTERPRET_I32 = 0xBE;
constexpr uint8_t F64_REINTERPRET_I64 = 0xBF;
constexpr uint8_t I32_EXTEND8_S = 0xC0;
constexpr uint8_t I32_EXTEND16_S = 0xC1;

/// The prefix of the saturating conversions and of the bulk memory instructions. The second byte of a conversion is
/// 0…7: i32 from f32 signed, unsigned, from f64 signed, unsigned, then the same for i64.
constexpr uint8_t PREFIX_FC = 0xFC;
constexpr uint8_t FC_MEMORY_COPY = 10;
constexpr uint8_t FC_MEMORY_FILL = 11;

// catch clauses of `try_table`
constexpr uint8_t CATCH_ALL_REF = 0x03;
} // namespace op

/// A growing sequence of bytes with the encodings of the binary format.
class Bytes {
public:
	void u8(uint8_t value) {
		data_.push_back(value);
	}
	/// An unsigned integer as LEB128.
	void u32(uint64_t value) {
		do {
			uint8_t byte = value & 0x7F;
			value >>= 7;
			data_.push_back(value != 0 ? byte | 0x80 : byte);
		} while (value != 0);
	}
	/// A signed integer as LEB128, for the immediates of `i32.const` and `i64.const`.
	void s64(int64_t value) {
		for (;;) {
			const uint8_t byte = value & 0x7F;
			value >>= 7; // arithmetic
			const bool done = (value == 0 && (byte & 0x40) == 0) || (value == -1 && (byte & 0x40) != 0);
			data_.push_back(done ? byte : byte | 0x80);
			if (done) {
				return;
			}
		}
	}
	void fixed32(uint32_t bits) {
		for (int i = 0; i < 4; ++i) {
			data_.push_back(static_cast<uint8_t>(bits >> (8 * i)));
		}
	}
	void fixed64(uint64_t bits) {
		for (int i = 0; i < 8; ++i) {
			data_.push_back(static_cast<uint8_t>(bits >> (8 * i)));
		}
	}
	/// A name: its length, then its bytes.
	void name(std::string_view text) {
		u32(text.size());
		data_.insert(data_.end(), text.begin(), text.end());
	}
	void append(const Bytes& other) {
		data_.insert(data_.end(), other.data_.begin(), other.data_.end());
	}
	void append(const uint8_t* bytes, size_t size) {
		data_.insert(data_.end(), bytes, bytes + size);
	}
	/// `content` with its length before it: a vector of bytes, a function body, a section's content.
	void sized(const Bytes& content) {
		u32(content.size());
		append(content);
	}
	/// A section, unless it is empty.
	void section(Section id, const Bytes& content) {
		if (content.size() != 0) {
			u8(static_cast<uint8_t>(id));
			sized(content);
		}
	}

	[[nodiscard]] size_t size() const {
		return data_.size();
	}
	void clear() {
		data_.clear();
	}
	[[nodiscard]] std::vector<uint8_t>& data() {
		return data_;
	}
	[[nodiscard]] const std::vector<uint8_t>& data() const {
		return data_;
	}

private:
	std::vector<uint8_t> data_;
};

} // namespace nautilus::wasm::detail
