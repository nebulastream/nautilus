#include "kernels.h"
#include "saved.h"

int main(void) {
	return kernels_quotient(42, 6) == 7 && kernels_width(255) == 8 && saved_twice(21) == 42 ? 0 : 1;
}
