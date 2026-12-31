/*
 * Nautilus C API: compiling ahead of time.
 *
 * An object for the linker with a C function for each exported function of a module, and the header that declares them.
 * A program that links it needs neither this library nor LLVM, only the small library nautilus-rt:
 *
 *     NautilusBytes object;
 *     NautilusString header;
 *     if (nautilus_executable_emit_object(exe, NULL, &object, &header) == NAUTILUS_OK) { ... write both to files ... }
 *
 * What the module calls or points to must have a name that the linker finds: refer to it by name, or give the engine a
 * namer. The library needs the MLIR backend for this, whatever backend the executable runs on.
 */
#ifndef NAUTILUS_C_AOT_H
#define NAUTILUS_C_AOT_H

#include "nautilus/c/common.h"
#include "nautilus/c/engine.h"
#include "nautilus/c/ir.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Where the emitted functions get the addresses of the runtime bindings from. */
typedef int32_t NautilusAotBindings;
enum {
	/* From their caller: a pointer to a struct that the header declares is the first parameter of every function. */
	NAUTILUS_AOT_BINDINGS_CONTEXT = 0,
	/* From the linker: each binding is an object that the application defines. */
	NAUTILUS_AOT_BINDINGS_SYMBOLS = 1,
};

typedef int32_t NautilusAotOutput;
enum {
	/* A relocatable object, from the backend `mlir`. */
	NAUTILUS_AOT_OUTPUT_OBJECT = 0,
	/* The text of a C++ file for Clang (with -fno-finite-loops) or GCC, from the backend `cpp`. `cpu` has no meaning.
	 */
	NAUTILUS_AOT_OUTPUT_CPP = 1,
};

/* Zeros are the defaults. */
typedef struct {
	/* Exported function `f` becomes the symbol `<prefix>f`. If `data` is NULL: the name of the module and an
	 * underscore, or nothing for a module without a name. */
	NautilusStringRef prefix;
	/* "generic" (the baseline of the architecture, also if empty), "host", or the name of a CPU as LLVM knows it. */
	NautilusStringRef cpu;
	NautilusAotBindings bindings;
	/* What `object` of the functions below is. */
	NautilusAotOutput output;
} NautilusAotOptions;

/* Compiles the module of an executable into an object and its C header. `options` and `header` may be NULL. Fails with
 * NAUTILUS_ERROR_UNAVAILABLE if the module has something that is valid in this process only, or if this build makes no
 * objects; nautilus_last_error_diagnostic() is then a code of the family NAUT-A (docs/diagnostics.md). */
NAUTILUS_C_API NautilusStatus nautilus_executable_emit_object(NautilusExecutableRef executable,
                                                              const NautilusAotOptions* options, NautilusBytes* object,
                                                              NautilusString* header);

/* The same for a finished module that has no imports, without compiling it for this process. */
NAUTILUS_C_API NautilusStatus nautilus_ir_emit_object(NautilusIrModuleRef module, const NautilusAotOptions* options,
                                                      NautilusBytes* object, NautilusString* header);

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_AOT_H */
