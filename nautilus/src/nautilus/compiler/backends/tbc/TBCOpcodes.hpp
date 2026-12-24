#pragma once

#include <cstdint>

namespace nautilus::compiler::tbc {

// The TBC opcode set is generated from the X-macro lists below. Every consumer
// (the Op enum, the three dispatch skins, the name table for the disassembler)
// expands the same lists, so they cannot drift.
//
// Numeric families expand over the canonical 10-type order
//   i8, i16, i32, i64, ui8, ui16, ui32, ui64, f32, f64
// and the lowering computes `family base + type index` instead of a per-type
// switch, so this order is load-bearing (see the static_asserts at the bottom).
// Type::b and Type::ptr are mapped onto this order at lowering time (b -> ui8
// for compares, ptr -> i64/ui64).
//
// Each entry is X(NAME, (handlerExpression)). The handler expression is a
// value-op body `void(const Instr&, uint64_t*)` and is parenthesized so
// template arguments with commas survive macro expansion; consumers that only
// need the name (enum, name table) simply ignore it.

#define TBC_NUM10(X, NAME, FN)                                                                                         \
	X(NAME##_i8, (FN<int8_t>) )                                                                                        \
	X(NAME##_i16, (FN<int16_t>) )                                                                                      \
	X(NAME##_i32, (FN<int32_t>) )                                                                                      \
	X(NAME##_i64, (FN<int64_t>) )                                                                                      \
	X(NAME##_ui8, (FN<uint8_t>) )                                                                                      \
	X(NAME##_ui16, (FN<uint16_t>) )                                                                                    \
	X(NAME##_ui32, (FN<uint32_t>) )                                                                                    \
	X(NAME##_ui64, (FN<uint64_t>) )                                                                                    \
	X(NAME##_f32, (FN<float>) )                                                                                        \
	X(NAME##_f64, (FN<double>) )

#define TBC_INT8(X, NAME, FN)                                                                                          \
	X(NAME##_i8, (FN<int8_t>) )                                                                                        \
	X(NAME##_i16, (FN<int16_t>) )                                                                                      \
	X(NAME##_i32, (FN<int32_t>) )                                                                                      \
	X(NAME##_i64, (FN<int64_t>) )                                                                                      \
	X(NAME##_ui8, (FN<uint8_t>) )                                                                                      \
	X(NAME##_ui16, (FN<uint16_t>) )                                                                                    \
	X(NAME##_ui32, (FN<uint32_t>) )                                                                                    \
	X(NAME##_ui64, (FN<uint64_t>) )

// One row of the cast grid: SRC -> each of the 10 numeric types. The full grid
// is 10x10 in row-major (source-major) order so the lowering can compute
// `CAST_BASE + srcIdx * 10 + dstIdx`. Diagonal (identity) entries exist to
// keep the index math trivial; the lowering emits MOV for identity casts, so
// they are never dispatched.
#define TBC_CAST_ROW(X, S, SN)                                                                                         \
	X(CAST_##SN##_i8, (opCast<S, int8_t>) )                                                                            \
	X(CAST_##SN##_i16, (opCast<S, int16_t>) )                                                                          \
	X(CAST_##SN##_i32, (opCast<S, int32_t>) )                                                                          \
	X(CAST_##SN##_i64, (opCast<S, int64_t>) )                                                                          \
	X(CAST_##SN##_ui8, (opCast<S, uint8_t>) )                                                                          \
	X(CAST_##SN##_ui16, (opCast<S, uint16_t>) )                                                                        \
	X(CAST_##SN##_ui32, (opCast<S, uint32_t>) )                                                                        \
	X(CAST_##SN##_ui64, (opCast<S, uint64_t>) )                                                                        \
	X(CAST_##SN##_f32, (opCast<S, float>) )                                                                            \
	X(CAST_##SN##_f64, (opCast<S, double>) )

#define TBC_CAST_GRID(X)                                                                                               \
	TBC_CAST_ROW(X, int8_t, i8)                                                                                        \
	TBC_CAST_ROW(X, int16_t, i16)                                                                                      \
	TBC_CAST_ROW(X, int32_t, i32)                                                                                      \
	TBC_CAST_ROW(X, int64_t, i64)                                                                                      \
	TBC_CAST_ROW(X, uint8_t, ui8)                                                                                      \
	TBC_CAST_ROW(X, uint16_t, ui16)                                                                                    \
	TBC_CAST_ROW(X, uint32_t, ui32)                                                                                    \
	TBC_CAST_ROW(X, uint64_t, ui64)                                                                                    \
	TBC_CAST_ROW(X, float, f32)                                                                                        \
	TBC_CAST_ROW(X, double, f64)

// Small-constant materialization: writes the sign-extended 16-bit immediate in
// field `c` through the type's normal write semantics. Bool constants use the
// ui8 form; float/ptr constants always go through the constant image.
#define TBC_MOVIMM_LIST(X)                                                                                             \
	X(MOV_imm_i8, (opMovImm<int8_t>) )                                                                                 \
	X(MOV_imm_i16, (opMovImm<int16_t>) )                                                                               \
	X(MOV_imm_i32, (opMovImm<int32_t>) )                                                                               \
	X(MOV_imm_i64, (opMovImm<int64_t>) )                                                                               \
	X(MOV_imm_ui8, (opMovImm<uint8_t>) )                                                                               \
	X(MOV_imm_ui16, (opMovImm<uint16_t>) )                                                                             \
	X(MOV_imm_ui32, (opMovImm<uint32_t>) )                                                                             \
	X(MOV_imm_ui64, (opMovImm<uint64_t>) )

// Immediate-folded arithmetic (default on): right operand is a sign-extended
// 16-bit immediate in field `c`, replacing one register read + the separate
// constant materialization on the hot path (dominant loop-increment idiom).
#define TBC_IMM_ARITH_LIST(X)                                                                                          \
	X(ADD_imm_i32, (opAddImm<int32_t>) )                                                                               \
	X(ADD_imm_i64, (opAddImm<int64_t>) )                                                                               \
	X(SUB_imm_i32, (opSubImm<int32_t>) )                                                                               \
	X(SUB_imm_i64, (opSubImm<int64_t>) )                                                                               \
	X(MUL_imm_i32, (opMulImm<int32_t>) )                                                                               \
	X(MUL_imm_i64, (opMulImm<int64_t>) )

// Indexed addresses: `a = b + index(c) * scale`, the address of an array element in one dispatch instead of a cast, a
// multiplication and an addition. The index is an i32 (sign- or zero-extended) or an i64 register. The order is
// index type * 4 + log2(scale); scale 1 of an i64 index is a plain ADD_i64 and only keeps the family regular.
#define TBC_ADDR_LIST(X)                                                                                               \
	X(ADDR_i32_x1, (opAddr<int32_t, 1>) )                                                                              \
	X(ADDR_i32_x2, (opAddr<int32_t, 2>) )                                                                              \
	X(ADDR_i32_x4, (opAddr<int32_t, 4>) )                                                                              \
	X(ADDR_i32_x8, (opAddr<int32_t, 8>) )                                                                              \
	X(ADDR_ui32_x1, (opAddr<uint32_t, 1>) )                                                                            \
	X(ADDR_ui32_x2, (opAddr<uint32_t, 2>) )                                                                            \
	X(ADDR_ui32_x4, (opAddr<uint32_t, 4>) )                                                                            \
	X(ADDR_ui32_x8, (opAddr<uint32_t, 8>) )                                                                            \
	X(ADDR_i64_x1, (opAddr<int64_t, 1>) )                                                                              \
	X(ADDR_i64_x2, (opAddr<int64_t, 2>) )                                                                              \
	X(ADDR_i64_x4, (opAddr<int64_t, 4>) )                                                                              \
	X(ADDR_i64_x8, (opAddr<int64_t, 8>) )

// Indexed loads and stores: `a = [b + index(c) * sizeof(T)]` and `[a + index(c) * sizeof(T)] = b`, an ADDR and the
// access in one dispatch. One row per index type (in the order of ADDR), with the six value types an access is emitted
// with (a slot holds the zero-extended value, so a load does not care about signedness).
#define TBC_INDEXED_ROW(X, NAME, FN, I, IN)                                                                            \
	X(NAME##_i8_##IN, (FN<int8_t, I>) )                                                                                \
	X(NAME##_i16_##IN, (FN<int16_t, I>) )                                                                              \
	X(NAME##_i32_##IN, (FN<int32_t, I>) )                                                                              \
	X(NAME##_i64_##IN, (FN<int64_t, I>) )                                                                              \
	X(NAME##_f32_##IN, (FN<float, I>) )                                                                                \
	X(NAME##_f64_##IN, (FN<double, I>) )

#define TBC_INDEXED_LIST(X)                                                                                            \
	TBC_INDEXED_ROW(X, LOADX, opLoadIndexed, int32_t, i32)                                                             \
	TBC_INDEXED_ROW(X, LOADX, opLoadIndexed, uint32_t, ui32)                                                           \
	TBC_INDEXED_ROW(X, LOADX, opLoadIndexed, int64_t, i64)                                                             \
	TBC_INDEXED_ROW(X, STOREX, opStoreIndexed, int32_t, i32)                                                           \
	TBC_INDEXED_ROW(X, STOREX, opStoreIndexed, uint32_t, ui32)                                                         \
	TBC_INDEXED_ROW(X, STOREX, opStoreIndexed, int64_t, i64)

// Accumulation, two instructions of an aggregation in one: `a += [b + index(c) * sizeof(T)]`, in the order of the index
// and value types of LOADX (and an i64 sum of i32 elements), and `a += b * c`. These are the only opcodes that also
// read the register they write.
#define TBC_ACCUMULATE_ROW(X, I, IN)                                                                                   \
	X(ADDX_i32_##IN, (opAddIndexed<int32_t, I>) )                                                                      \
	X(ADDX_i64_##IN, (opAddIndexed<int64_t, I>) )                                                                      \
	X(ADDX_f32_##IN, (opAddIndexed<float, I>) )                                                                        \
	X(ADDX_f64_##IN, (opAddIndexed<double, I>) )                                                                       \
	X(ADDX_i32to64_##IN, (opAddIndexed<int64_t, I, int32_t>) )

#define TBC_ACCUMULATE_LIST(X)                                                                                         \
	TBC_ACCUMULATE_ROW(X, int32_t, i32)                                                                                \
	TBC_ACCUMULATE_ROW(X, uint32_t, ui32)                                                                              \
	TBC_ACCUMULATE_ROW(X, int64_t, i64)                                                                                \
	X(MULADD_i32, (opMulAdd<int32_t>) )                                                                                \
	X(MULADD_i64, (opMulAdd<int64_t>) )                                                                                \
	X(MULADD_f32, (opMulAdd<float>) )                                                                                  \
	X(MULADD_f64, (opMulAdd<double>) )

// Saturating float to integer conversion (D11): NaN becomes 0, out-of-range values the nearest bound.
#define TBC_FTOI_LIST(X)                                                                                               \
	TBC_INT8(X, FTOI_f32, opFloatToInt32Source)                                                                        \
	TBC_INT8(X, FTOI_f64, opFloatToInt64Source)

// The upper half of a 64-bit product, for divisions by a constant (stitched code only).
#define TBC_MULHI_LIST(X)                                                                                              \
	X(MULHI_i64, (opMulHigh<int64_t>) )                                                                                \
	X(MULHI_ui64, (opMulHigh<uint64_t>) )

// Every 1-word value opcode: executes its body, then falls through to the next
// instruction word. Comparison families are contiguous in EQ,NE,LT,LE,GT,GE
// order (matching ir::CompareOperation::Comparator) so the lowering computes
// `EQ_i8 + comparator * 10 + typeIdx`.
#define TBC_VALUE_OPCODE_LIST(X)                                                                                       \
	X(NOP, (opNop))                                                                                                    \
	X(MOV, (opMov))                                                                                                    \
	TBC_MOVIMM_LIST(X)                                                                                                 \
	TBC_IMM_ARITH_LIST(X)                                                                                              \
	TBC_ACCUMULATE_LIST(X)                                                                                             \
	TBC_COMPUTE_OPCODE_LIST(X)

// Together with the accumulation the value opcodes that the copy-and-patch JIT has stencils for
// (jit/TBCStencilOps.hpp); it encodes the ones with an immediate itself.
#define TBC_COMPUTE_OPCODE_LIST(X)                                                                                     \
	TBC_NUM10(X, ADD, opAdd)                                                                                           \
	TBC_NUM10(X, SUB, opSub)                                                                                           \
	TBC_NUM10(X, MUL, opMul)                                                                                           \
	TBC_NUM10(X, DIV, opDiv)                                                                                           \
	TBC_INT8(X, MOD, opMod)                                                                                            \
	TBC_NUM10(X, EQ, opEq)                                                                                             \
	TBC_NUM10(X, NE, opNe)                                                                                             \
	TBC_NUM10(X, LT, opLt)                                                                                             \
	TBC_NUM10(X, LE, opLe)                                                                                             \
	TBC_NUM10(X, GT, opGt)                                                                                             \
	TBC_NUM10(X, GE, opGe)                                                                                             \
	X(AND_b, (opAnd))                                                                                                  \
	X(OR_b, (opOr))                                                                                                    \
	X(NOT_b, (opNot))                                                                                                  \
	TBC_NUM10(X, LOAD, opLoad)                                                                                         \
	X(LOAD_b, (opLoad<bool>) )                                                                                         \
	TBC_NUM10(X, STORE, opStore)                                                                                       \
	X(STORE_b, (opStore<bool>) )                                                                                       \
	TBC_NUM10(X, LOAD_off, opLoadOff)                                                                                  \
	X(LOAD_off_b, (opLoadOff<bool>) )                                                                                  \
	TBC_NUM10(X, STORE_off, opStoreOff)                                                                                \
	X(STORE_off_b, (opStoreOff<bool>) )                                                                                \
	TBC_INT8(X, BAND, opBand)                                                                                          \
	X(BAND_b, (opBand<bool>) )                                                                                         \
	TBC_INT8(X, BOR, opBor)                                                                                            \
	X(BOR_b, (opBor<bool>) )                                                                                           \
	TBC_INT8(X, BXOR, opBxor)                                                                                          \
	X(BXOR_b, (opBxor<bool>) )                                                                                         \
	TBC_INT8(X, SHL, opShl)                                                                                            \
	TBC_INT8(X, SHR, opShr)                                                                                            \
	X(BNOT_i64, (opBnot))                                                                                              \
	/* negate: float sign-flip */                                                                                      \
	X(NEG_f32, (opNeg<float>) )                                                                                        \
	X(NEG_f64, (opNeg<double>) )                                                                                       \
	TBC_CAST_GRID(X)                                                                                                   \
	TBC_ADDR_LIST(X)                                                                                                   \
	TBC_INDEXED_LIST(X)                                                                                                \
	TBC_FTOI_LIST(X)                                                                                                   \
	TBC_MULHI_LIST(X)

template <class T>
struct WideProductOf {
	__extension__ using type = __int128;
};
template <>
struct WideProductOf<uint64_t> {
	__extension__ using type = unsigned __int128;
};
template <class T>
constexpr T mulHigh(T l, T r) {
	return static_cast<T>((static_cast<typename WideProductOf<T>::type>(l) * r) >> 64);
}

// Predicates of the compare-and-branch and compare-and-select forms. The negated ones exist for floats only, where
// `!(l < r)` is not `l >= r` if one of them is NaN.
template <class T>
constexpr bool cmpEq(T l, T r) {
	return l == r;
}
template <class T>
constexpr bool cmpNe(T l, T r) {
	return l != r;
}
template <class T>
constexpr bool cmpLt(T l, T r) {
	return l < r;
}
template <class T>
constexpr bool cmpLe(T l, T r) {
	return l <= r;
}
template <class T>
constexpr bool cmpGt(T l, T r) {
	return l > r;
}
template <class T>
constexpr bool cmpGe(T l, T r) {
	return l >= r;
}
template <class T>
constexpr bool cmpNlt(T l, T r) {
	return !(l < r);
}
template <class T>
constexpr bool cmpNle(T l, T r) {
	return !(l <= r);
}
template <class T>
constexpr bool cmpNgt(T l, T r) {
	return !(l > r);
}
template <class T>
constexpr bool cmpNge(T l, T r) {
	return !(l >= r);
}

// Control opcodes with hand-written handlers in every dispatch skin (they modify ip / fp / the VM stack).
//   JMP      signed 32-bit relative offset in b|c<<16             (1 word)
//   CJMP     a=cond, taken offset in b|c<<16, else fall through   (1 word)
//   CJMPN    the same, taken if the condition is false            (1 word)
//   RET      a=result register (kNoReg for void)                  (1 word)
//   CALL     a=dst (kNoReg for void), b=function idx, c=callsite  (1 word)
//   CALL_EXT a=dst, b=callsite idx                                (1 word)
//   CALL_IND a=dst, b=function-pointer register, c=callsite idx   (1 word)
//   HALT     terminates the dispatch loop of an entry frame       (1 word)
//   TRAP     never emitted; throws on dispatch (encoding bugs)    (1 word)
#define TBC_CONTROL_SIMPLE_LIST(X)                                                                                     \
	X(JMP)                                                                                                             \
	X(CJMP)                                                                                                            \
	X(CJMPN)                                                                                                           \
	X(RET)                                                                                                             \
	X(CALL)                                                                                                            \
	X(CALL_EXT)                                                                                                        \
	X(CALL_IND)                                                                                                        \
	X(CHECK_PENDING)                                                                                                   \
	X(HALT)                                                                                                            \
	X(TRAP)

// CALL_EXT of a target with N integer or pointer arguments, all of them in registers of the C calling convention (see
// classifyCallSite): the handler loads them and calls. Only for the interpreter; the stitcher picks its own form.
#define TBC_CALL_NATIVE_LIST(X)                                                                                        \
	X(CALLN_0, 0)                                                                                                      \
	X(CALLN_1, 1)                                                                                                      \
	X(CALLN_2, 2)                                                                                                      \
	X(CALLN_3, 3)                                                                                                      \
	X(CALLN_4, 4)                                                                                                      \
	X(CALLN_5, 5)                                                                                                      \
	X(CALLN_6, 6)

// ── Two-word opcodes: everything from SELECT to the end of the enum ─────────
//   SELECT   a=dst, b=cond, c=trueReg;  word1.a=falseReg
//   MOV2     a=b, then c=word1.a: two moves in a row (interpreter only)

// Fused compare-and-branch superinstructions (default on): a=lhs, b=rhs, taken offset as signed 32-bit in
// word1.a|word1.b<<16, else continue at the signed 16-bit offset in word1.c (2: fall through). Ordered pred-major over
// {i32,i64} so the flattener computes `CJMP_EQ_i32 + pred * 2 + isI64`; the unsigned orderings and the floats (with the
// negated predicates) follow in the same way.
#define TBC_COMPARE_INT_LIST(X, NAME)                                                                                  \
	X(NAME##_EQ_i32, int32_t, cmpEq)                                                                                   \
	X(NAME##_EQ_i64, int64_t, cmpEq)                                                                                   \
	X(NAME##_NE_i32, int32_t, cmpNe)                                                                                   \
	X(NAME##_NE_i64, int64_t, cmpNe)                                                                                   \
	X(NAME##_LT_i32, int32_t, cmpLt)                                                                                   \
	X(NAME##_LT_i64, int64_t, cmpLt)                                                                                   \
	X(NAME##_LE_i32, int32_t, cmpLe)                                                                                   \
	X(NAME##_LE_i64, int64_t, cmpLe)                                                                                   \
	X(NAME##_GT_i32, int32_t, cmpGt)                                                                                   \
	X(NAME##_GT_i64, int64_t, cmpGt)                                                                                   \
	X(NAME##_GE_i32, int32_t, cmpGe)                                                                                   \
	X(NAME##_GE_i64, int64_t, cmpGe)                                                                                   \
	X(NAME##_LT_ui32, uint32_t, cmpLt)                                                                                 \
	X(NAME##_LT_ui64, uint64_t, cmpLt)                                                                                 \
	X(NAME##_LE_ui32, uint32_t, cmpLe)                                                                                 \
	X(NAME##_LE_ui64, uint64_t, cmpLe)                                                                                 \
	X(NAME##_GT_ui32, uint32_t, cmpGt)                                                                                 \
	X(NAME##_GT_ui64, uint64_t, cmpGt)                                                                                 \
	X(NAME##_GE_ui32, uint32_t, cmpGe)                                                                                 \
	X(NAME##_GE_ui64, uint64_t, cmpGe)

#define TBC_COMPARE_FLOAT_LIST(X, NAME)                                                                                \
	X(NAME##_EQ_f32, float, cmpEq)                                                                                     \
	X(NAME##_EQ_f64, double, cmpEq)                                                                                    \
	X(NAME##_NE_f32, float, cmpNe)                                                                                     \
	X(NAME##_NE_f64, double, cmpNe)                                                                                    \
	X(NAME##_LT_f32, float, cmpLt)                                                                                     \
	X(NAME##_LT_f64, double, cmpLt)                                                                                    \
	X(NAME##_LE_f32, float, cmpLe)                                                                                     \
	X(NAME##_LE_f64, double, cmpLe)                                                                                    \
	X(NAME##_GT_f32, float, cmpGt)                                                                                     \
	X(NAME##_GT_f64, double, cmpGt)                                                                                    \
	X(NAME##_GE_f32, float, cmpGe)                                                                                     \
	X(NAME##_GE_f64, double, cmpGe)

#define TBC_CJMP_FUSED_LIST(X)                                                                                         \
	TBC_COMPARE_INT_LIST(X, CJMP)                                                                                      \
	TBC_COMPARE_FLOAT_LIST(X, CJMP)                                                                                    \
	X(CJMP_NLT_f32, float, cmpNlt)                                                                                     \
	X(CJMP_NLT_f64, double, cmpNlt)                                                                                    \
	X(CJMP_NLE_f32, float, cmpNle)                                                                                     \
	X(CJMP_NLE_f64, double, cmpNle)                                                                                    \
	X(CJMP_NGT_f32, float, cmpNgt)                                                                                     \
	X(CJMP_NGT_f64, double, cmpNgt)                                                                                    \
	X(CJMP_NGE_f32, float, cmpNge)                                                                                     \
	X(CJMP_NGE_f64, double, cmpNge)

// Compare and select: a=dst, b=lhs, c=rhs; word1.a=trueReg, word1.b=falseReg.
#define TBC_SELECT_FUSED_LIST(X)                                                                                       \
	TBC_COMPARE_INT_LIST(X, SELECT)                                                                                    \
	TBC_COMPARE_FLOAT_LIST(X, SELECT)

// The latch of a counted loop: `a += sext(c)`, then branch if a compares with b; offset as in the fused branches
// (interpreter only).
#define TBC_LOOP_LIST(X) TBC_COMPARE_INT_LIST(X, LOOP)

// Checked integer division (D10): a=dst, b=lhs, c=rhs. If the divisor is zero, or the signed minimum is divided by -1,
// branch to the offset in word1.a|word1.b<<16 (the code that throws) and leave a alone.
#define TBC_DIV_CHECKED_LIST(X)                                                                                        \
	TBC_INT8(X, DIVC, divOp)                                                                                           \
	TBC_INT8(X, MODC, modOp)

enum class Op : uint16_t {
#define TBC_ENUM_V(name, fn) name,
	TBC_VALUE_OPCODE_LIST(TBC_ENUM_V)
#undef TBC_ENUM_V
#define TBC_ENUM_C(name) name,
	    TBC_CONTROL_SIMPLE_LIST(TBC_ENUM_C)
#undef TBC_ENUM_C
#define TBC_ENUM_N(name, argc) name,
	        TBC_CALL_NATIVE_LIST(TBC_ENUM_N)
#undef TBC_ENUM_N
	            SELECT,
	MOV2,
#define TBC_ENUM_F(name, ctype, cmp) name,
	TBC_CJMP_FUSED_LIST(TBC_ENUM_F) TBC_SELECT_FUSED_LIST(TBC_ENUM_F) TBC_LOOP_LIST(TBC_ENUM_F)
#undef TBC_ENUM_F
#define TBC_ENUM_V(name, fn) name,
	    TBC_DIV_CHECKED_LIST(TBC_ENUM_V)
#undef TBC_ENUM_V
	        COUNT,
};

constexpr uint16_t opIndex(Op op) {
	return static_cast<uint16_t>(op);
}

constexpr uint16_t kOpCount = opIndex(Op::COUNT);

/// The number of instruction words of an opcode.
constexpr uint32_t opWords(uint16_t op) {
	return op >= opIndex(Op::SELECT) ? 2 : 1;
}

/// Whether an opcode branches to the offset in its second word (packedOffsetLoHi).
constexpr bool branchesFromSecondWord(uint16_t op) {
	return (op >= opIndex(Op::CJMP_EQ_i32) && op <= opIndex(Op::CJMP_NGE_f64)) ||
	       (op >= opIndex(Op::LOOP_EQ_i32) && op < kOpCount);
}

// The lowering's base + index arithmetic relies on the family layout produced
// by the lists above; pin the corners so a reordering cannot silently corrupt
// the opcode math.
static_assert(opIndex(Op::ADD_f64) == opIndex(Op::ADD_i8) + 9);
static_assert(opIndex(Op::MOD_ui64) == opIndex(Op::MOD_i8) + 7);
static_assert(opIndex(Op::NE_i8) == opIndex(Op::EQ_i8) + 10);
static_assert(opIndex(Op::GE_f64) == opIndex(Op::EQ_i8) + 59);
static_assert(opIndex(Op::LOAD_b) == opIndex(Op::LOAD_i8) + 10);
static_assert(opIndex(Op::STORE_b) == opIndex(Op::STORE_i8) + 10);
static_assert(opIndex(Op::LOAD_off_b) == opIndex(Op::LOAD_off_i8) + 10);
static_assert(opIndex(Op::STORE_off_b) == opIndex(Op::STORE_off_i8) + 10);
static_assert(opIndex(Op::BAND_b) == opIndex(Op::BAND_i8) + 8);
static_assert(opIndex(Op::BOR_b) == opIndex(Op::BOR_i8) + 8);
static_assert(opIndex(Op::BXOR_b) == opIndex(Op::BXOR_i8) + 8);
static_assert(opIndex(Op::CAST_f64_f64) == opIndex(Op::CAST_i8_i8) + 99);
static_assert(opIndex(Op::MOV_imm_ui64) == opIndex(Op::MOV_imm_i8) + 7);
static_assert(opIndex(Op::CJMP_GE_i64) == opIndex(Op::CJMP_EQ_i32) + 11);
static_assert(opIndex(Op::CJMP_GE_ui64) == opIndex(Op::CJMP_LT_ui32) + 7);
static_assert(opIndex(Op::ADDR_i64_x8) == opIndex(Op::ADDR_i32_x1) + 11);
static_assert(opIndex(Op::CJMP_GE_f64) == opIndex(Op::CJMP_EQ_f32) + 11);
static_assert(opIndex(Op::CJMP_NGE_f64) == opIndex(Op::CJMP_NLT_f32) + 7);
static_assert(opIndex(Op::SELECT_GE_ui64) == opIndex(Op::SELECT_EQ_i32) + 19);
static_assert(opIndex(Op::SELECT_GE_f64) == opIndex(Op::SELECT_EQ_f32) + 11);
static_assert(opIndex(Op::LOOP_GE_ui64) == opIndex(Op::LOOP_EQ_i32) + 19);
static_assert(opIndex(Op::LOADX_f64_i64) == opIndex(Op::LOADX_i8_i32) + 17);
static_assert(opIndex(Op::STOREX_f64_i64) == opIndex(Op::STOREX_i8_i32) + 17);
static_assert(opIndex(Op::ADDX_i32to64_i64) == opIndex(Op::ADDX_i32_i32) + 14);
static_assert(opIndex(Op::MULADD_f64) == opIndex(Op::MULADD_i32) + 3);
static_assert(opIndex(Op::FTOI_f64_i8) == opIndex(Op::FTOI_f32_i8) + 8);
static_assert(opIndex(Op::MULHI_ui64) == opIndex(Op::MULHI_i64) + 1);
static_assert(opIndex(Op::MODC_i8) == opIndex(Op::DIVC_i8) + 8);
static_assert(opIndex(Op::MODC_ui64) + 1 == kOpCount);
static_assert(opIndex(Op::CALLN_6) == opIndex(Op::CALLN_0) + 6);
static_assert(kOpCount < 65535);

const char* opName(Op op);

} // namespace nautilus::compiler::tbc
