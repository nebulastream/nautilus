/* nautilus/rt/runtime.h as a C compiler reads it. */
#include <nautilus/rt/runtime.h>

int nautilus_rt_test_abi_from_c(void);

int nautilus_rt_test_abi_from_c(void) {
	return NAUTILUS_RT_ABI == 1 && nautilus_rt_abi_1 == NAUTILUS_RT_ABI;
}
