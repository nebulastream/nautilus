/* Compiled as strict C11: the generated header is for C. */
#include "kernels.h"

int64_t aot_test_sum_from_c(void);

int64_t aot_test_sum_from_c(void) {
	int64_t values[] = {10, 20, 30};
	return kernels_sum(values, 3);
}
