/* Functions built through the C API, each with the C function it must behave like. Strict C11: compiling this file also
 * proves that the headers are usable from C. */
#ifndef NAUTILUS_C_API_PROGRAMS_H
#define NAUTILUS_C_API_PROGRAMS_H

#include "nautilus/c/engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Every program is an `int64_t (int64_t a, int64_t b)`. */
typedef struct {
	const char* name;
	/* Adds the function `name`, and what it calls, to the module and finishes it. */
	NautilusStatus (*build)(NautilusModuleRef module, const char* name);
	int64_t (*reference)(int64_t a, int64_t b);
} CApiProgram;

extern const CApiProgram c_api_programs[];
extern const size_t c_api_program_count;

/* Builds and runs every program for a range of arguments on an engine with the given options, and compares it with its
 * reference. Returns the number of differences and errors, which it prints. */
int c_api_check_programs(NautilusOptionsRef options);

#ifdef __cplusplus
}
#endif

#endif
