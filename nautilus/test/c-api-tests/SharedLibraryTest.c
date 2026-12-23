/* Links libnautilus-c and nothing else, as a binding does, and runs the programs with the default options. */
#include "CApiPrograms.h"
#include <stdio.h>

int main(void) {
	if (nautilus_c_api_version() != NAUTILUS_C_API_VERSION) {
		printf("the library has another version than the headers\n");
		return 1;
	}
	return c_api_check_programs(NULL) == 0 ? 0 : 1;
}
