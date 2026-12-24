
#include "nautilus/compiler/backends/tbc/TBCCode.hpp"
#include "nautilus/compiler/backends/NativeClosure.hpp"
#include <sstream>

namespace nautilus::compiler::tbc {

// Out of line so TBCCode.hpp can forward-declare NativeClosure: the unique_ptr
// members need the complete type, and only this file has it.
TBCProgram::TBCProgram() = default;
TBCProgram::~TBCProgram() = default;

namespace {
const char* const kOpNames[] = {
#define TBC_NAME_V(name, fn) #name,
    TBC_VALUE_OPCODE_LIST(TBC_NAME_V)
#undef TBC_NAME_V
#define TBC_NAME_C(name) #name,
        TBC_CONTROL_SIMPLE_LIST(TBC_NAME_C)
#undef TBC_NAME_C
#define TBC_NAME_N(name, argc) #name,
            TBC_CALL_NATIVE_LIST(TBC_NAME_N)
#undef TBC_NAME_N
                "SELECT",
    "MOV2",
#define TBC_NAME_F(name, ctype, cmp) #name,
    TBC_CJMP_FUSED_LIST(TBC_NAME_F) TBC_SELECT_FUSED_LIST(TBC_NAME_F) TBC_LOOP_LIST(TBC_NAME_F)
#undef TBC_NAME_F
#define TBC_NAME_V(name, fn) #name,
        TBC_DIV_CHECKED_LIST(TBC_NAME_V)
#undef TBC_NAME_V
};
static_assert(sizeof(kOpNames) / sizeof(kOpNames[0]) == kOpCount);
} // namespace

const char* opName(Op op) {
	const auto idx = opIndex(op);
	return idx < kOpCount ? kOpNames[idx] : "<invalid>";
}

namespace {

/// Whether the c field is a sign-extended constant.
bool hasImmediate(Op op) {
	return (op >= Op::MOV_imm_i8 && op <= Op::MUL_imm_i64) || (op >= Op::LOAD_off_i8 && op <= Op::STORE_off_b);
}

} // namespace

std::string TBCFunction::toString() const {
	std::stringstream ss;
	ss << "function " << name << " (regs=" << regSlots << ", frameSlots=" << frameSlots
	   << ", allocaBytes=" << allocaBytes << ")\n";
	for (size_t pc = 0; pc < code.size();) {
		const Instr& inst = code[pc];
		const auto op = static_cast<Op>(inst.op);
		ss << "  " << pc << ":\t" << opName(op);
		switch (op) {
		case Op::JMP:
			ss << " -> " << static_cast<int64_t>(pc) + packedOffset(inst);
			break;
		case Op::CJMP:
		case Op::CJMPN:
			ss << " r" << inst.a << " -> " << static_cast<int64_t>(pc) + packedOffset(inst);
			break;
		case Op::SELECT:
			ss << " r" << inst.a << " = r" << inst.b << " ? r" << inst.c << " : r" << code[pc + 1].a;
			break;
		case Op::MOV2:
			ss << " r" << inst.a << " = r" << inst.b << ", r" << inst.c << " = r" << code[pc + 1].a;
			break;
#define TBC_CASE_N(name, argc) case Op::name:
			TBC_CALL_NATIVE_LIST(TBC_CASE_N)
#undef TBC_CASE_N
		case Op::CALL_EXT:
			ss << " site" << inst.b << (inst.a != kNoReg ? " -> r" + std::to_string(inst.a) : "");
			break;
		case Op::RET:
			if (inst.a != kNoReg) {
				ss << " r" << inst.a;
			}
			break;
		case Op::CALL:
			ss << " fn" << inst.b << " site" << inst.c << (inst.a != kNoReg ? " -> r" + std::to_string(inst.a) : "");
			break;
		case Op::CALL_IND:
			ss << " [r" << inst.b << "] site" << inst.c << (inst.a != kNoReg ? " -> r" + std::to_string(inst.a) : "");
			break;
		default:
			ss << " r" << inst.a << ", r" << inst.b;
			if (op >= Op::CJMP_EQ_i32 && op <= Op::CJMP_NGE_f64) {
				ss << " -> " << static_cast<int64_t>(pc) + packedOffsetLoHi(code[pc + 1]);
				if (const auto offset = elseOffset(code[pc + 1]); offset != 2) {
					ss << " else -> " << static_cast<int64_t>(pc) + offset;
				}
			} else if (op >= Op::SELECT_EQ_i32 && op <= Op::SELECT_GE_f64) {
				ss << ", r" << inst.c << " ? r" << code[pc + 1].a << " : r" << code[pc + 1].b;
			} else if (op >= Op::LOOP_EQ_i32 && op <= Op::LOOP_GE_ui64) {
				ss << " step " << static_cast<int16_t>(inst.c) << " -> "
				   << static_cast<int64_t>(pc) + packedOffsetLoHi(code[pc + 1]);
			} else {
				if (hasImmediate(op)) {
					ss << ", " << static_cast<int16_t>(inst.c);
				} else {
					ss << ", r" << inst.c;
				}
				if (branchesFromSecondWord(inst.op)) {
					ss << " else -> " << static_cast<int64_t>(pc) + packedOffsetLoHi(code[pc + 1]);
				}
			}
			break;
		}
		ss << "\n";
		pc += opWords(inst.op);
	}
	return ss.str();
}

} // namespace nautilus::compiler::tbc
