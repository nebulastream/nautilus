// Copy-and-patch stencil source for the tbc backend.
//
// This translation unit is NOT compiled into libnautilus. It is the input to tools/stencils/build_stencils.py, which
// compiles it for each target with a pinned flag set and harvests every stencil_<OPCODE>__<placement> function into
// jit/generated/stencils_<arch>_<fmt>.inc.
//
// Every function computes one opcode (TBCStencilOps.hpp) for one placement of its operands and jumps to the code of the
// next instruction. The placement has one letter for each of the instruction fields a, b, c and d (d: field a of the
// second word):
//
//   m  the operand is in its slot of the frame (or the field is not a register)
//   r  the operand is in a machine register of its own
//   b, c, d  only for a result: it is written to the register that operand b, c or d is read from
//
// All registers that can hold operands ("pins") are parameters of the function and are passed on unchanged, so a
// stencil that does not use one keeps it intact. Which pin an operand is in is not known here: the script compiles the
// file with two assignments (TBC_STENCIL_ASSIGNMENT), finds the register fields of the instructions by comparing the
// results, and the stitcher patches them.
//
// The other holes are the slot offsets, the immediate and the two branch targets:
//  - x86-64: the addresses of the _JIT_* symbols below, as relocations of the small code model
//  - AArch64: magic numbers in the instructions that access slots and load the immediate (TBC_SLOT_*, TBC_IMMEDIATE);
//    only the branches are relocations, because those are the same for ELF and Mach-O
//
// Stencils are leaf code: no calls, no stack frame, no jump tables, no globals. Read-only literal pools are allowed on
// x86-64.
#include "nautilus/compiler/backends/tbc/jit/TBCStencilOps.hpp"

#if !defined(__clang__)
#error "stencils must be compiled with clang (musttail + preserve_none)"
#endif

#ifndef TBC_STENCIL_ASSIGNMENT
#define TBC_STENCIL_ASSIGNMENT 0
#endif

using namespace nautilus::compiler::tbc;
using namespace nautilus::compiler::tbc::jit;

#define STENCIL_CC __attribute__((preserve_none))

extern "C" {
extern char _JIT_A;
extern char _JIT_B;
extern char _JIT_C;
extern char _JIT_D;
uint64_t STENCIL_CC _JIT_TARGET();   // the code of the instruction a branch goes to if it is taken
uint64_t STENCIL_CC _JIT_CONTINUE(); // the code of the next instruction
}

namespace {

#define SINLINE inline __attribute__((always_inline))

enum Place : int { M, R, B, C, D };

template <class T>
constexpr bool kIsNone = __is_same(T, None) || __is_void(T);
template <class T>
constexpr bool kIsRegister = !kIsNone<T> && !__is_same(T, Imm);
template <class T>
constexpr bool kIsFloat = __is_same(T, float) || __is_same(T, double);

// ── Frame slots and immediates ──────────────────────────────────────────────

#if defined(__x86_64__)

template <int Field>
SINLINE uint64_t patched() {
	const char* symbol = Field == 0 ? &_JIT_A : Field == 1 ? &_JIT_B : Field == 2 ? &_JIT_C : &_JIT_D;
	return reinterpret_cast<uint64_t>(symbol);
}

template <class T, int Field>
SINLINE T loadSlot(const uint64_t* fp) {
	T value;
	__builtin_memcpy(&value, reinterpret_cast<const char*>(fp) + patched<Field>(), sizeof(T));
	return value;
}

SINLINE void storeSlotA(uint64_t* fp, uint64_t bits) {
	*reinterpret_cast<uint64_t*>(reinterpret_cast<char*>(fp) + patched<0>()) = bits;
}
SINLINE void storeSlotA(uint64_t* fp, double value) {
	__builtin_memcpy(reinterpret_cast<char*>(fp) + patched<0>(), &value, sizeof(value));
}
SINLINE void storeSlotA(uint64_t* fp, float value) {
	// the whole slot at once: a later 64-bit load of it could not be forwarded from two stores
	__asm__ volatile("movsd %0, _JIT_A(%1)" : : "x"(value), "r"(fp));
}

/// The compiler takes a symbol address for a non-negative number, so it may load it with a 32-bit move, which is wrong
/// for a negative immediate of a 64-bit operation. `Extended` is for the cases where it does (the generator checks).
template <bool Extended>
SINLINE int64_t immediate() {
	if constexpr (Extended) {
		int64_t value;
		__asm__("movq $_JIT_C, %0" : "=r"(value));
		return value;
	}
	return reinterpret_cast<int64_t>(&_JIT_C);
}

#elif defined(__aarch64__)

// Byte offsets of the slots 0xA11, 0xB22, 0xC33 and 0xD44, and an immediate that nothing else uses.
#define TBC_SLOT_A "#0x5088"
#define TBC_SLOT_B "#0x5910"
#define TBC_SLOT_C "#0x6198"
#define TBC_SLOT_D "#0x6a20"
#define TBC_IMMEDIATE "#0x5c3d"

#define TBC_LOAD_SLOT(constraint, modifier)                                                                            \
	if constexpr (Field == 0) {                                                                                        \
		__asm__ volatile("ldr %" modifier "0, [%1, " TBC_SLOT_A "]" : constraint(value) : "r"(fp));                    \
	} else if constexpr (Field == 1) {                                                                                 \
		__asm__ volatile("ldr %" modifier "0, [%1, " TBC_SLOT_B "]" : constraint(value) : "r"(fp));                    \
	} else if constexpr (Field == 2) {                                                                                 \
		__asm__ volatile("ldr %" modifier "0, [%1, " TBC_SLOT_C "]" : constraint(value) : "r"(fp));                    \
	} else {                                                                                                           \
		__asm__ volatile("ldr %" modifier "0, [%1, " TBC_SLOT_D "]" : constraint(value) : "r"(fp));                    \
	}

template <class T, int Field>
SINLINE T loadSlot(const uint64_t* fp) {
	if constexpr (kIsFloat<T>) {
		T value;
		TBC_LOAD_SLOT("=w", "d")
		return value;
	} else {
		uint64_t value;
		TBC_LOAD_SLOT("=r", "x")
		if constexpr (__is_same(T, bool)) {
			return (value & 1) != 0;
		} else {
			return static_cast<T>(value);
		}
	}
}

SINLINE void storeSlotA(uint64_t* fp, uint64_t bits) {
	__asm__ volatile("str %x0, [%1, " TBC_SLOT_A "]" : : "r"(bits), "r"(fp));
}
SINLINE void storeSlotA(uint64_t* fp, double value) {
	__asm__ volatile("str %d0, [%1, " TBC_SLOT_A "]" : : "w"(value), "r"(fp));
}
SINLINE void storeSlotA(uint64_t* fp, float value) {
	__asm__ volatile("str %d0, [%1, " TBC_SLOT_A "]" : : "w"(value), "r"(fp));
}

template <bool>
SINLINE int64_t immediate() {
	int64_t value;
	__asm__("mov %0, " TBC_IMMEDIATE : "=r"(value));
	return value;
}

#else
#error "no stencils for this architecture"
#endif

// ── Operands ────────────────────────────────────────────────────────────────

/// The type of the parameter that carries an operand if it is in a floating-point register.
template <class T>
struct FloatParameterOf {
	using type = double;
};
template <>
struct FloatParameterOf<float> {
	using type = float;
};
template <class T>
using FloatParameter = typename FloatParameterOf<T>::type;

/// The operand a result shares its register with, or the result itself.
template <class Op, int PA>
struct ResultHome {
	using type = typename Op::Result;
};
template <class Op>
struct ResultHome<Op, B> {
	using type = typename Op::B;
};
template <class Op>
struct ResultHome<Op, C> {
	using type = typename Op::C;
};
template <class Op>
struct ResultHome<Op, D> {
	using type = typename Op::D;
};

template <class Op>
using FieldA = decltype([] {
	if constexpr (kIsNone<typename Op::Result>) {
		return typename Op::A {};
	} else {
		return typename Op::Result {};
	}
}());

/// Whether a placement makes sense for the operands of an opcode.
template <class Op, int PA, int PB, int PC, int PD>
constexpr bool isValid() {
	if constexpr ((PB == R && !kIsRegister<typename Op::B>) || (PC == R && !kIsRegister<typename Op::C>) ||
	              (PD == R && !kIsRegister<typename Op::D>) ) {
		return false;
	} else if constexpr (PA == M) {
		return true;
	} else if constexpr (PA == R) {
		return kIsRegister<FieldA<Op>>;
	} else if constexpr (kIsNone<typename Op::Result> || !kIsNone<typename Op::A> || (PA == B && PB != R) ||
	                     (PA == C && PC != R) || (PA == D && PD != R)) {
		return false;
	} else {
		using Home = typename ResultHome<Op, PA>::type;
		using Result = typename Op::Result;
		if constexpr (kIsFloat<Result> || kIsFloat<Home>) {
			return __is_same(Result, Home);
		} else {
			return true;
		}
	}
}

template <class FA, class FB, class FC, class FD>
struct Pins {
	uint64_t ia, ib, ic, id;
	FA fa;
	FB fb;
	FC fc;
	FD fd;
};

template <class T, int Place, int Field, bool ExtendImmediate, class P>
SINLINE T read(const uint64_t* fp, const P& pins) {
	if constexpr (kIsNone<T>) {
		return T {};
	} else if constexpr (__is_same(T, Imm)) {
		return Imm {immediate<ExtendImmediate>()};
	} else if constexpr (Place == M) {
		return loadSlot<T, Field>(fp);
	} else if constexpr (kIsFloat<T>) {
		if constexpr (Field == 0) {
			return pins.fa;
		} else if constexpr (Field == 1) {
			return pins.fb;
		} else if constexpr (Field == 2) {
			return pins.fc;
		} else {
			return pins.fd;
		}
	} else {
		const uint64_t bits = Field == 0 ? pins.ia : Field == 1 ? pins.ib : Field == 2 ? pins.ic : pins.id;
		if constexpr (__is_same(T, bool)) {
			return (bits & 1) != 0;
		} else {
			return static_cast<T>(bits);
		}
	}
}

/// Writes the result with the slot normalization of TBCHandlers.hpp: bools are 0 or 1, narrow integers zero-extended.
template <class T, int Place, class P>
SINLINE void write(uint64_t* fp, P& pins, T value) {
	if constexpr (kIsFloat<T>) {
		if constexpr (Place == M) {
			storeSlotA(fp, value);
		} else if constexpr (Place == R) {
			pins.fa = value;
		} else if constexpr (Place == B) {
			pins.fb = value;
		} else if constexpr (Place == C) {
			pins.fc = value;
		} else {
			pins.fd = value;
		}
	} else {
		const uint64_t bits = static_cast<typename ops::UnsignedOf<T>::type>(value);
		if constexpr (Place == M) {
			storeSlotA(fp, bits);
		} else {
			(Place == R ? pins.ia : Place == B ? pins.ib : Place == C ? pins.ic : pins.id) = bits;
		}
	}
}

/// Executes the opcode and returns whether it branches.
template <class Op, int PA, int PB, int PC, int PD, class P>
SINLINE bool execute(uint64_t* fp, P& pins) {
	if constexpr (!isValid<Op, PA, PB, PC, PD>()) {
		return false;
	} else {
		// 64-bit arithmetic, except for the addition to a register, which becomes an address computation
		constexpr bool extend =
		    __is_same(typename Op::B, int64_t) && (PB == M || !__is_base_of(ops::opAddImm<int64_t>, Op));
		const auto a = read<typename Op::A, PA, 0, extend>(fp, pins);
		const auto b = read<typename Op::B, PB, 1, extend>(fp, pins);
		const auto c = read<typename Op::C, PC, 2, extend>(fp, pins);
		const auto d = read<typename Op::D, PD, 3, extend>(fp, pins);
		if constexpr (Op::checked) {
			if (Op::fails(b, c)) {
				return true;
			}
		}
		if constexpr (Op::branches) {
			return Op::run(a, b, c, d);
		} else if constexpr (__is_void(typename Op::Result)) {
			Op::run(a, b, c, d);
			return false;
		} else {
			write<typename Op::Result, PA>(fp, pins, Op::run(a, b, c, d));
			return false;
		}
	}
}

} // namespace

// ── Pins ────────────────────────────────────────────────────────────────────
//
// The parameters in the order in which preserve_none assigns the registers. The frame pointer and the VM context come
// first; x86-64 has them in r12 and r13, AArch64 in x20 and x21. `s*` are scratch registers, whose contents are not
// passed on. The generator knows the register of each parameter (build_stencils.py: ASSIGNMENTS), and so does the
// stitcher (kIntPins).

#if TBC_STENCIL_ASSIGNMENT == 0
#define TBC_FIVE(a, b, c, d, x) a, b, c, d, x
#else
#define TBC_FIVE(a, b, c, d, x) x, a, b, c, d
#endif

#if defined(__x86_64__)
// r14 r15 | rdi rsi | rdx rcx | r8 r9 r11
#define TBC_INT_ORDER(P, S, p0, p1, p2, p3, p4) P p0, P p1, P x1, P x2, S s0, S s1, P p2, P p3, P p4
#else
// x22-x28 | x0 x1 x2 | x3-x7
#define TBC_INT_ORDER(P, S, p0, p1, p2, p3, p4)                                                                        \
	P p0, P p1, P p2, P p3, P p4, P x1, P x2, S s0, S s1, S s2, P x3, P x4, P x5, P x6, P x7
#endif
#define TBC_FLOAT_ORDER(P, p0, p1, p2, p3, p4) p0, p1, p2, p3, p4, P y1, P y2, P y3
#define TBC_EXPAND(MACRO, ...) MACRO(__VA_ARGS__)

#define TBC_NOTHING
#define TBC_PARAMETERS(FA, FB, FC, FD)                                                                                 \
	uint64_t *fp, void *ctx, TBC_EXPAND(TBC_INT_ORDER, uint64_t, uint64_t, TBC_FIVE(ia, ib, ic, id, x0)),              \
	    TBC_EXPAND(TBC_FLOAT_ORDER, double, TBC_FIVE(FA fa, FB fb, FC fc, FD fd, double y0))
#define TBC_ARGUMENTS                                                                                                  \
	fp, ctx, TBC_EXPAND(TBC_INT_ORDER, TBC_NOTHING, TBC_NOTHING, TBC_FIVE(pins.ia, pins.ib, pins.ic, pins.id, x0)),    \
	    TBC_EXPAND(TBC_FLOAT_ORDER, TBC_NOTHING, TBC_FIVE(pins.fa, pins.fb, pins.fc, pins.fd, y0))

namespace {
template <class FA, class FB, class FC, class FD>
using Continuation = uint64_t(STENCIL_CC*)(TBC_PARAMETERS(FA, FB, FC, FD));
}

// ── Stencils ────────────────────────────────────────────────────────────────

// A placement that makes no sense for the opcode compiles to a bare `return 0`, which the generator skips.
#define TBC_STENCIL(name, placement, PA, PB, PC, PD, Op)                                                               \
	extern "C" uint64_t STENCIL_CC stencil_##name##__##placement(                                                      \
	    TBC_PARAMETERS(FloatParameter<FieldA<Op>>, FloatParameter<typename Op::B>, FloatParameter<typename Op::C>,     \
	                   FloatParameter<typename Op::D>)) {                                                              \
		if constexpr (!isValid<Op, PA, PB, PC, PD>()) {                                                                \
			return 0;                                                                                                  \
		} else {                                                                                                       \
			using Next = Continuation<decltype(fa), decltype(fb), decltype(fc), decltype(fd)>;                         \
			uint64_t s0_, s1_, s2_;                                                                                    \
			Pins<decltype(fa), decltype(fb), decltype(fc), decltype(fd)> pins {ia, ib, ic, id, fa, fb, fc, fd};        \
			if (__builtin_expect(execute<Op, PA, PB, PC, PD>(fp, pins), 0)) {                                          \
				TBC_FORGET_SCRATCH                                                                                     \
				[[clang::musttail]] return (reinterpret_cast<Next>(&_JIT_TARGET))(TBC_ARGUMENTS);                      \
			}                                                                                                          \
			TBC_FORGET_SCRATCH                                                                                         \
			[[clang::musttail]] return (reinterpret_cast<Next>(&_JIT_CONTINUE))(TBC_ARGUMENTS);                        \
		}                                                                                                              \
	}
#if defined(__x86_64__)
#define TBC_FORGET_SCRATCH s0 = s0_, s1 = s1_;
#else
#define TBC_FORGET_SCRATCH s0 = s0_, s1 = s1_, s2 = s2_;
#endif

#define TBC_STENCILS_OF_BRANCH(name, Op)                                                                               \
	TBC_STENCIL(name, mmmm, M, M, M, M, Op)                                                                            \
	TBC_STENCIL(name, mrmm, M, R, M, M, Op)                                                                            \
	TBC_STENCIL(name, rmmm, R, M, M, M, Op)                                                                            \
	TBC_STENCIL(name, rrmm, R, R, M, M, Op)

#define TBC_STENCILS_OF_VALUE(name, D_, PD, Op)                                                                        \
	TBC_STENCIL(name, mmm##D_, M, M, M, PD, Op)                                                                        \
	TBC_STENCIL(name, mmr##D_, M, M, R, PD, Op)                                                                        \
	TBC_STENCIL(name, mrm##D_, M, R, M, PD, Op)                                                                        \
	TBC_STENCIL(name, mrr##D_, M, R, R, PD, Op)                                                                        \
	TBC_STENCIL(name, rmm##D_, R, M, M, PD, Op)                                                                        \
	TBC_STENCIL(name, rmr##D_, R, M, R, PD, Op)                                                                        \
	TBC_STENCIL(name, rrm##D_, R, R, M, PD, Op)                                                                        \
	TBC_STENCIL(name, rrr##D_, R, R, R, PD, Op)                                                                        \
	TBC_STENCIL(name, brm##D_, B, R, M, PD, Op)                                                                        \
	TBC_STENCIL(name, brr##D_, B, R, R, PD, Op)                                                                        \
	TBC_STENCIL(name, cmr##D_, C, M, R, PD, Op)                                                                        \
	TBC_STENCIL(name, crr##D_, C, R, R, PD, Op)

#define TBC_STENCILS_OF_SELECT(name, Op)                                                                               \
	TBC_STENCILS_OF_VALUE(name, m, M, Op)                                                                              \
	TBC_STENCILS_OF_VALUE(name, r, R, Op)                                                                              \
	TBC_STENCIL(name, dmmr, D, M, M, R, Op)                                                                            \
	TBC_STENCIL(name, dmrr, D, M, R, R, Op)                                                                            \
	TBC_STENCIL(name, drmr, D, R, M, R, Op)                                                                            \
	TBC_STENCIL(name, drrr, D, R, R, R, Op)

// The alias keeps the commas of the template arguments out of the macros.
#define TBC_VALUE_STENCILS(name, type)                                                                                 \
	using Type_##name = ops::TBC_STRIP_PARENTHESES type;                                                               \
	TBC_STENCILS_OF_VALUE(name, m, M, Type_##name)
TBC_ACCUMULATE_LIST(TBC_VALUE_STENCILS)
TBC_COMPUTE_OPCODE_LIST(TBC_VALUE_STENCILS)
TBC_DIV_CHECKED_LIST(TBC_VALUE_STENCILS)

TBC_STENCILS_OF_SELECT(SELECT, ops::Select<uint64_t>)
TBC_STENCILS_OF_SELECT(SELECT_FLOAT, ops::Select<double>)

TBC_STENCILS_OF_BRANCH(CJMP, ops::BranchOnBool<true>)
TBC_STENCILS_OF_BRANCH(CJMPN, ops::BranchOnBool<false>)
#define TBC_BRANCH_STENCILS(name, type, predicate)                                                                     \
	using Type_##name = ops::BranchOnCompare<type, predicate<type>>;                                                   \
	TBC_STENCILS_OF_BRANCH(name, Type_##name)
TBC_CJMP_FUSED_LIST(TBC_BRANCH_STENCILS)
