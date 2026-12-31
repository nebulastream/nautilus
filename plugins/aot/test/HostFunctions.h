/* What the kernels of Kernels.cpp call. The generator and the program that links the kernels have a copy each. */
#ifndef NAUTILUS_AOT_TEST_HOST_FUNCTIONS_H
#define NAUTILUS_AOT_TEST_HOST_FUNCTIONS_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* a + b, and counts the call */
int64_t aot_test_add(int64_t a, int64_t b);
extern int64_t aot_test_calls;
/* throws std::out_of_range for a negative value */
int64_t aot_test_checked(int64_t value);
/* has the name of a kernel, and is another function */
int32_t twice(int32_t value);
#ifdef __cplusplus
}
#endif
#endif
