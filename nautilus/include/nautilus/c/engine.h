/*
 * Nautilus C API: engines and executables.
 *
 * An engine holds the configuration (the options of docs/options.md, e.g. "engine.backend") and compiles the modules
 * built with nautilus/c/builder.h through the pipeline of the C++ engine: the same conversion, backends, tiers and
 * option layering. It may be used from several threads at once.
 *
 *     NautilusEngineRef engine = nautilus_engine_create(NULL);
 *     NautilusExecutableRef exe = nautilus_engine_compile(engine, module, NULL);
 *     NautilusScalar arg = nautilus_scalar_i64(10), result;
 *     if (nautilus_executable_call(exe, nautilus_string_ref("sum_to"), &arg, 1, &result) == NAUTILUS_OK) { ... }
 *     nautilus_executable_dispose(exe);
 *     nautilus_engine_dispose(engine);
 */
#ifndef NAUTILUS_C_ENGINE_H
#define NAUTILUS_C_ENGINE_H

#include "nautilus/c/builder.h"
#include "nautilus/c/common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Owned by the caller. */
typedef struct NautilusOpaqueEngine* NautilusEngineRef;

/* Compiled code for the functions of a module. Owned by the caller. */
typedef struct NautilusOpaqueExecutable* NautilusExecutableRef;

/* Creates an engine. `options` (may be NULL) is copied. Fails with NAUTILUS_ERROR_UNAVAILABLE if "engine.backend" names
 * a backend this build does not have, and with NAUTILUS_ERROR_INVALID_ARGUMENT if "engine.compilation" is false: a
 * module built through the C API has no uncompiled form to run. */
NAUTILUS_C_API NautilusEngineRef nautilus_engine_create(NautilusOptionsRef options);
NAUTILUS_C_API void nautilus_engine_dispose(NautilusEngineRef engine);

/* The backend ("asmjit", "mlir", ..., or "tiered(<tier0>,<tier1>)"). Borrowed from the engine. */
NAUTILUS_C_API NautilusStringRef nautilus_engine_backend_name(NautilusEngineRef engine);

/* Installs the function that gives native addresses their names (nautilus/c/common.h), and the one that finds them
 * again. Both must be set before the engine compiles or loads its first module, else NAUTILUS_ERROR_INVALID_STATE.
 * `user` is passed on to the function, and must stay valid for as long as the engine and its executables. */
NAUTILUS_C_API NautilusStatus nautilus_engine_set_namer(NautilusEngineRef engine, NautilusSymbolNamer namer,
                                                        void* user);
NAUTILUS_C_API NautilusStatus nautilus_engine_set_resolver(NautilusEngineRef engine, NautilusSymbolResolver resolver,
                                                           void* user);

/* Compiles a module whose functions are all finished. The module can be compiled again, by this or another engine, but
 * no longer extended. `overrides` (may be NULL) are layered on the options of the engine for this compile. Runtime
 * bindings, names and functions of other modules that the module refers to must be there, else
 * NAUTILUS_ERROR_LINK_FAILED. */
NAUTILUS_C_API NautilusExecutableRef nautilus_engine_compile(NautilusEngineRef engine, NautilusModuleRef module,
                                                             NautilusOptionsRef overrides);

NAUTILUS_C_API void nautilus_executable_dispose(NautilusExecutableRef executable);

/* -- Calls --------------------------------------------------------------- */

/* A value with its type: an argument or the result of nautilus_executable_call(). */
typedef struct {
	NautilusType type;
	uint32_t reserved; /* zero */
	union {
		bool b;
		int8_t i8;
		int16_t i16;
		int32_t i32;
		int64_t i64;
		uint8_t u8;
		uint16_t u16;
		uint32_t u32;
		uint64_t u64;
		float f32;
		double f64;
		void* ptr;
	} as;
} NautilusScalar;

static inline NautilusScalar nautilus_scalar_i32(int32_t value) {
	NautilusScalar scalar = {NAUTILUS_TYPE_I32, 0, {0}};
	scalar.as.i32 = value;
	return scalar;
}
static inline NautilusScalar nautilus_scalar_i64(int64_t value) {
	NautilusScalar scalar = {NAUTILUS_TYPE_I64, 0, {0}};
	scalar.as.i64 = value;
	return scalar;
}
static inline NautilusScalar nautilus_scalar_f64(double value) {
	NautilusScalar scalar = {NAUTILUS_TYPE_F64, 0, {0}};
	scalar.as.f64 = value;
	return scalar;
}
static inline NautilusScalar nautilus_scalar_ptr(void* value) {
	NautilusScalar scalar = {NAUTILUS_TYPE_PTR, 0, {0}};
	scalar.as.ptr = value;
	return scalar;
}

/* Calls an exported function. The arguments must have the types of its parameters. `result` receives the result with
 * its type; it may be NULL if the function returns nothing or the result is not wanted. If the function throws, the
 * call returns NAUTILUS_ERROR_EXCEPTION with the message of the exception as the last error. */
NAUTILUS_C_API NautilusStatus nautilus_executable_call(NautilusExecutableRef executable, NautilusStringRef name,
                                                       const NautilusScalar* args, size_t arg_count,
                                                       NautilusScalar* result);

/* An exported function of an executable. It is borrowed from the executable, and calling it saves the lookup of the
 * name. It moves to the optimized tier as calls by name do. */
typedef const struct NautilusOpaqueCallable* NautilusCallableRef;

/* The exported function `name`, or NULL with NAUTILUS_ERROR_NOT_FOUND. */
NAUTILUS_C_API NautilusCallableRef nautilus_executable_find(NautilusExecutableRef executable, NautilusStringRef name);
/* The exported functions in the order of their names; NULL for an index out of range. */
NAUTILUS_C_API size_t nautilus_executable_function_count(NautilusExecutableRef executable);
NAUTILUS_C_API NautilusCallableRef nautilus_executable_function(NautilusExecutableRef executable, size_t index);

NAUTILUS_C_API NautilusStringRef nautilus_callable_name(NautilusCallableRef callable);
/* The signature. A function of a loaded image has I64 for every 64-bit integer (nautilus/c/image.h), which
 * nautilus_callable_any_sign() tells. An index out of range is NAUTILUS_TYPE_VOID. */
NAUTILUS_C_API NautilusType nautilus_callable_result(NautilusCallableRef callable);
NAUTILUS_C_API size_t nautilus_callable_param_count(NautilusCallableRef callable);
NAUTILUS_C_API NautilusType nautilus_callable_param(NautilusCallableRef callable, size_t index);
NAUTILUS_C_API bool nautilus_callable_any_sign(NautilusCallableRef callable);

/* As nautilus_executable_call(). */
NAUTILUS_C_API NautilusStatus nautilus_callable_call(NautilusCallableRef callable, const NautilusScalar* args,
                                                     size_t arg_count, NautilusScalar* result);

/* The entry point of an exported function, to be cast to its C signature: the fast way to call it. It is valid while
 * the executable is alive, and keeps the tier the function had when it was asked for. Fails with
 * NAUTILUS_ERROR_MAY_THROW for a function that may throw, because an exception cannot unwind through C frames: one with
 * an integer division whose divisor is not a constant that rules it out, or one that calls such a function. */
NAUTILUS_C_API NautilusStatus nautilus_executable_function_pointer(NautilusExecutableRef executable,
                                                                   NautilusStringRef name,
                                                                   NautilusFunctionPointer* out);

/* -- Tiers ---------------------------------------------------------------- */

/* An engine with two tiers compiles a module with a fast backend first, and again with an optimizing one, which
 * replaces the code when it is ready ("engine.tiered.promotion" in docs/options.md). By default a function is compiled
 * again when it was called often enough, and the calls through this API count. */

/* 0 while a function of the executable runs the code of the first of two tiers, otherwise 1. */
NAUTILUS_C_API int32_t nautilus_executable_tier(NautilusExecutableRef executable);

typedef int32_t NautilusPromotionState;
enum {
	/* There is one tier, or nobody has asked for the second one yet. */
	NAUTILUS_PROMOTION_NONE = 0,
	NAUTILUS_PROMOTION_QUEUED = 1,
	NAUTILUS_PROMOTION_RUNNING = 2,
	NAUTILUS_PROMOTION_DONE = 3,
	/* The second compile failed, was cancelled, or was not admitted. The module stays on the first tier. */
	NAUTILUS_PROMOTION_FAILED = 4,
	NAUTILUS_PROMOTION_CANCELLED = 5,
	NAUTILUS_PROMOTION_SKIPPED = 6,
};
/* `error` (may be NULL) receives the message of a failed promotion, which is empty for another state. */
NAUTILUS_C_API NautilusStatus nautilus_executable_promotion(NautilusExecutableRef executable,
                                                            NautilusPromotionState* state, NautilusString* error);
/* Asks for the second tier now. Returns whether this call queued it. */
NAUTILUS_C_API bool nautilus_executable_promote(NautilusExecutableRef executable);
/* Waits until no promotion is queued or running, for at most `timeout_ms` milliseconds, or without a limit if it is
 * negative. Returns false if the time was over first. */
NAUTILUS_C_API bool nautilus_executable_wait_for_promotion(NautilusExecutableRef executable, int64_t timeout_ms);

/* What the engine knows about the executable, as text: tiers, backends, functions, and whether an image of it would be
 * portable. */
NAUTILUS_C_API NautilusStatus nautilus_executable_explain(NautilusExecutableRef executable, NautilusString* out);

/* -- Errors of native functions ------------------------------------------ */

/* Reports an error from a native function that compiled code called. The function then returns normally, with any
 * result. The error takes effect at the next nautilus_build_check_raised() in the compiled code, or, without one, when
 * nautilus_executable_call() returns. Until then further errors of the thread are dropped. */
NAUTILUS_C_API void nautilus_raise(NautilusStringRef message);

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_ENGINE_H */
