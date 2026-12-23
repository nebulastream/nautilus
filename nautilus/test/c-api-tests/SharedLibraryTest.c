/* Links libnautilus-c and nothing else, as a binding does, and runs the programs with the default options. */
#include "CApiPrograms.h"
#include <stdio.h>

int main(void) {
	if (nautilus_c_api_version() != NAUTILUS_C_API_VERSION) {
		printf("the library has another version than the headers\n");
		return 1;
	}
	NautilusIrModuleRef module = nautilus_ir_module_create();
	int failures = c_api_check_programs(NULL);
	if (c_api_build_ir_programs(module) != NAUTILUS_OK) {
		printf("%s\n", nautilus_last_error_message().data);
		++failures;
	} else {
		failures += c_api_check_ir_programs(NULL, module);
	}
	nautilus_ir_module_dispose(module);
	return failures == 0 ? 0 : 1;
}
