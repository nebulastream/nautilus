#pragma once

#include "nautilus/compiler/backends/tbc/TBCOpcodes.hpp"

namespace nautilus::compiler::tbc {

/// By opIndex.
inline constexpr const char* kOpNames[] = {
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

} // namespace nautilus::compiler::tbc
