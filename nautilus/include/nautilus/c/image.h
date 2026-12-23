/*
 * Nautilus C API: saving, inspecting and loading compiled modules.
 *
 * An image holds a compiled module in a form that does not depend on the backend. Loading it compiles it again, but skips
 * the building and the conversion of the module. It contains the functions of other modules that the module calls, but not
 * the memory of its runtime bindings, which every load provides (nautilus_options_set_binding()).
 *
 *     NautilusBytes image;
 *     if (nautilus_executable_save(exe, NULL, NULL, &image) == NAUTILUS_OK) { ... write image.data ... }
 *
 *     NautilusExecutableRef loaded = nautilus_engine_load(other_engine, bytes, size, NULL);
 *
 * An image is portable, which means that other processes can load it, if every native address in the module has a name:
 * because the module refers to it by name, because the namer of the engine named it, or because the namer of
 * nautilus_executable_save() does. An image with an unnamed address loads in the process that saved it only.
 *
 * Images are not a sandbox: they are checked for consistency, but what they contain runs. Load only images you trust.
 */
#ifndef NAUTILUS_C_IMAGE_H
#define NAUTILUS_C_IMAGE_H

#include "nautilus/c/builder.h"
#include "nautilus/c/common.h"
#include "nautilus/c/engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Writes the module of an executable as an image. Equal modules give equal bytes. `namer` (may be NULL) names the
 * addresses that have no name yet, in the image only. */
NAUTILUS_C_API NautilusStatus nautilus_executable_save(NautilusExecutableRef executable, NautilusSymbolNamer namer,
                                                       void* user, NautilusBytes* out);

/* Compiles an image. `overrides` (may be NULL) are layered on the options of the engine for this load, and give the image
 * its runtime bindings. Fails with NAUTILUS_ERROR_INVALID_IMAGE for bytes that are no loadable image, and with
 * NAUTILUS_ERROR_LINK_FAILED for a missing binding or name.
 *
 * An image does not record whether a 64-bit integer is signed: nautilus_executable_call() takes an I64 and a U64 for
 * each, and returns an I64. */
NAUTILUS_C_API NautilusExecutableRef nautilus_engine_load(NautilusEngineRef engine, const void* image, size_t size,
                                                          NautilusOptionsRef overrides);

/* -- Inspection ---------------------------------------------------------- */

/* What an image says about itself. Owned by the caller. The strings are borrowed from it. */
typedef struct NautilusOpaqueImageInfo* NautilusImageInfoRef;

/* Reads the tables of an image. It is not verified, and need not be loadable in this process. */
NAUTILUS_C_API NautilusImageInfoRef nautilus_image_inspect(const void* image, size_t size);
NAUTILUS_C_API void nautilus_image_info_dispose(NautilusImageInfoRef info);

/* Whether other processes can load the image. */
NAUTILUS_C_API bool nautilus_image_info_is_portable(NautilusImageInfoRef info);
/* The name of the module; empty if it has none. */
NAUTILUS_C_API NautilusStringRef nautilus_image_info_module_name(NautilusImageInfoRef info);
/* All of it as text. */
NAUTILUS_C_API NautilusStatus nautilus_image_info_print(NautilusImageInfoRef info, NautilusString* out);

/* The functions that nautilus_executable_call() finds. An index out of range gives an empty name and
 * NAUTILUS_TYPE_VOID. */
NAUTILUS_C_API size_t nautilus_image_info_function_count(NautilusImageInfoRef info);
NAUTILUS_C_API NautilusStringRef nautilus_image_info_function_name(NautilusImageInfoRef info, size_t function);
NAUTILUS_C_API NautilusType nautilus_image_info_function_result(NautilusImageInfoRef info, size_t function);
NAUTILUS_C_API size_t nautilus_image_info_function_param_count(NautilusImageInfoRef info, size_t function);
NAUTILUS_C_API NautilusType nautilus_image_info_function_param(NautilusImageInfoRef info, size_t function,
                                                               size_t param);

/* The runtime bindings that a load must provide. `size` and `align` may be NULL. */
NAUTILUS_C_API size_t nautilus_image_info_binding_count(NautilusImageInfoRef info);
NAUTILUS_C_API NautilusStringRef nautilus_image_info_binding(NautilusImageInfoRef info, size_t binding, uint32_t* size,
                                                             uint32_t* align);

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_IMAGE_H */
