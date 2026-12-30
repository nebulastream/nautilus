/*
 * Nautilus C API: shared definitions.
 *
 * Everything the other headers of the API have in common: versioning, error reporting, strings, options and types. The
 * guide is docs/c-api.md.
 *
 * Conventions
 * -----------
 * The API is designed to be bound mechanically (e.g. with Rust bindgen) and wrapped safely:
 *
 * - ABI types. Enumerations are fixed-width integer typedefs with explicit constant values that never change meaning;
 *   unknown values are rejected with NAUTILUS_ERROR_INVALID_ARGUMENT instead of being undefined behavior. Booleans are
 *   C99 `bool`.
 * - Handles. Every object is an opaque pointer typedef (`...Ref`). Handles that own resources have a matching
 *   `_dispose` function, which accepts NULL. All other handles are borrowed from an owner and documented so.
 * - Errors. A function that creates an object returns its handle, or NULL on failure. Any other function that can fail
 *   returns a NautilusStatus and writes its results through out-parameters, which are left untouched on failure. Every
 *   failure records a status code and message for the calling thread, readable with nautilus_last_error_code() and
 *   nautilus_last_error_message(). Successful calls do not clear it. No C++ exception ever crosses the API.
 * - Strings. Input strings are NautilusStringRef: a pointer and a length, not NUL-terminated (although they may be).
 *   Borrowed output strings are NautilusStringRef too, and are additionally NUL-terminated. Owned output strings are
 *   NautilusString and must be released with nautilus_string_dispose().
 *
 * Thread safety
 * -------------
 * - A module, its functions and their values may be moved to another thread, but must not be used from two threads at
 *   once.
 * - An engine may be used from several threads at once.
 * - An executable may be called and queried from several threads at once. It stays valid after the module and the
 * engine that produced it are disposed.
 * - Options objects are not thread-safe; functions that take one copy it.
 * - The last error is per thread.
 */
#ifndef NAUTILUS_C_COMMON_H
#define NAUTILUS_C_COMMON_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#if defined(_WIN32)
#if defined(NAUTILUS_C_API_BUILD)
#define NAUTILUS_C_API __declspec(dllexport)
#else
#define NAUTILUS_C_API
#endif
#elif defined(__EMSCRIPTEN__) && defined(NAUTILUS_C_API_BUILD)
/* Emscripten exports from a module what is marked as used. */
#define NAUTILUS_C_API __attribute__((used, visibility("default")))
#elif defined(__GNUC__)
#define NAUTILUS_C_API __attribute__((visibility("default")))
#else
#define NAUTILUS_C_API
#endif

#ifdef __cplusplus
extern "C" {
#endif

/* -- Versioning ---------------------------------------------------------- */

/* The major version changes on any incompatible change to the API or ABI; the minor version when functions or
 * enumeration values are added. While the major version is 0 the API is not frozen yet. */
#define NAUTILUS_C_API_VERSION_MAJOR 0
#define NAUTILUS_C_API_VERSION_MINOR 5
#define NAUTILUS_C_API_VERSION ((NAUTILUS_C_API_VERSION_MAJOR << 16) | NAUTILUS_C_API_VERSION_MINOR)

/* Version of the library actually loaded, encoded as NAUTILUS_C_API_VERSION. Bindings should check that its major
 * version matches the headers they were generated from, and its minor version is at least theirs. */
NAUTILUS_C_API uint32_t nautilus_c_api_version(void);

/* -- Errors -------------------------------------------------------------- */

typedef int32_t NautilusStatus;
enum {
	NAUTILUS_OK = 0,
	/* A NULL handle, an out-of-range index or enumeration value, or a value of the wrong kind. */
	NAUTILUS_ERROR_INVALID_ARGUMENT = 1,
	/* An operand or argument has the wrong type. */
	NAUTILUS_ERROR_TYPE_MISMATCH = 2,
	/* The object cannot do this now, e.g. closing a construct that is not open, or extending a finished function. */
	NAUTILUS_ERROR_INVALID_STATE = 3,
	/* No function with that name. */
	NAUTILUS_ERROR_NOT_FOUND = 4,
	/* The requested backend or feature is not available in this build, or for this function. */
	NAUTILUS_ERROR_UNAVAILABLE = 5,
	/* The verifier rejected the module. */
	NAUTILUS_ERROR_VERIFICATION_FAILED = 6,
	/* The conversion, a pass or the backend failed. */
	NAUTILUS_ERROR_COMPILATION_FAILED = 7,
	NAUTILUS_ERROR_OUT_OF_MEMORY = 8,
	/* A bug in Nautilus; the message has the details. */
	NAUTILUS_ERROR_INTERNAL = 9,
	/* A value was used that is not usable here: of another function, or of a construct that is closed. */
	NAUTILUS_ERROR_STALE_HANDLE = 10,
	/* The compiled function threw: a checked division by zero, a native function that threw, or nautilus_raise(). */
	NAUTILUS_ERROR_EXCEPTION = 11,
	/* A raw function pointer was asked for a function that may throw; use nautilus_executable_call(). */
	NAUTILUS_ERROR_MAY_THROW = 12,
	/* The bytes are not an image that this library can load, or it is one of another process that only loads there. */
	NAUTILUS_ERROR_INVALID_IMAGE = 13,
	/* Something the module refers to is missing or does not match: a runtime binding, a function of another module, or
	 * a name that the resolver does not know. */
	NAUTILUS_ERROR_LINK_FAILED = 14,
};

/* -- Strings ------------------------------------------------------------- */

/* A borrowed string. `data` may be NULL only when `length` is 0. */
typedef struct {
	const char* data;
	size_t length;
} NautilusStringRef;

/* A string owned by the caller; release it with nautilus_string_dispose(). Its data is NUL-terminated. */
typedef struct {
	char* data;
	size_t length;
} NautilusString;

NAUTILUS_C_API void nautilus_string_dispose(NautilusString str);

/* Convenience for C callers: a NautilusStringRef over a NUL-terminated string. */
static inline NautilusStringRef nautilus_string_ref(const char* cstr) {
	NautilusStringRef ref;
	ref.data = cstr;
	ref.length = cstr != NULL ? strlen(cstr) : 0;
	return ref;
}

/* Bytes owned by the caller; release them with nautilus_bytes_dispose(). */
typedef struct {
	uint8_t* data;
	size_t length;
} NautilusBytes;

NAUTILUS_C_API void nautilus_bytes_dispose(NautilusBytes bytes);

/* Status of the last failed call on this thread, or NAUTILUS_OK if none has failed yet. */
NAUTILUS_C_API NautilusStatus nautilus_last_error_code(void);

/* Message of the last failed call on this thread; empty if none has failed. Valid until the next failing call on this
 * thread. */
NAUTILUS_C_API NautilusStringRef nautilus_last_error_message(void);
/* The code of that failure if it was found in the intermediate representation: "NIR-V..." by the verifier, "NIR-P..."
 * by the parser, "NIR-L..." by the loader. Empty for others. Valid as long as the message. */
NAUTILUS_C_API NautilusStringRef nautilus_last_error_diagnostic(void);

/* -- Options ------------------------------------------------------------- */

/* Engine and compilation options, as documented in docs/options.md (for example "engine.backend" or "dump.all"). */
typedef struct NautilusOpaqueOptions* NautilusOptionsRef;

NAUTILUS_C_API NautilusOptionsRef nautilus_options_create(void);
NAUTILUS_C_API void nautilus_options_dispose(NautilusOptionsRef options);
NAUTILUS_C_API NautilusStatus nautilus_options_set_bool(NautilusOptionsRef options, NautilusStringRef name, bool value);
NAUTILUS_C_API NautilusStatus nautilus_options_set_int(NautilusOptionsRef options, NautilusStringRef name,
                                                       int32_t value);
NAUTILUS_C_API NautilusStatus nautilus_options_set_double(NautilusOptionsRef options, NautilusStringRef name,
                                                          double value);
NAUTILUS_C_API NautilusStatus nautilus_options_set_string(NautilusOptionsRef options, NautilusStringRef name,
                                                          NautilusStringRef value);

/* -- Names and addresses -------------------------------------------------- */

/* The native functions and the memory that a module refers to have other addresses in every process. What a module
 * refers to by name, or by an address that a namer gives a name to, is looked up again where the module is compiled or
 * loaded, so that a saved module (nautilus/c/image.h) can be loaded in another process. */

/* The name of the function or object at `address`, the same in every process, or an empty string for one that has none.
 * The string is copied before the next call. Must not unwind. */
typedef NautilusStringRef (*NautilusSymbolNamer)(void* user, const void* address);

/* The address of what a NautilusSymbolNamer, or the caller of a builder function, named `name`; NULL if there is none.
 * nautilus_function_address() makes one from a function. May be called from several threads at once, and must not
 * unwind. */
typedef void* (*NautilusSymbolResolver)(void* user, NautilusStringRef name);

/* Uses `resolver` instead of the engine's for the compile or load these options are passed to, or for every one of the
 * engine that is created with them. `user` is passed on to it, and must stay valid for as long as the options, and the
 * engine that they are used with and its executables: it is not enough that the executable of one compile is disposed
 * of, since a tier that is being compiled in the background may still look names up. NULL takes it back. */
NAUTILUS_C_API NautilusStatus nautilus_options_set_resolver(NautilusOptionsRef options, NautilusSymbolResolver resolver,
                                                            void* user);

/* Frees what a callback was given as `user`. Must not unwind. */
typedef void (*NautilusRelease)(void* user);

/* nautilus_options_set_resolver() that takes over `user`: `release` is called with it once, when neither the options
 * nor a compile, not even one in the background, will call `resolver` again. That may be on another thread. It is also
 * called if this function fails. */
NAUTILUS_C_API NautilusStatus nautilus_options_set_owned_resolver(NautilusOptionsRef options,
                                                                  NautilusSymbolResolver resolver, void* user,
                                                                  NautilusRelease release);

/* Gives the runtime binding `name` (nautilus_build_binding()) its memory: `size` bytes at `address` with the alignment
 * `align`, both as the module states them. The memory must stay valid for as long as the compiled code runs. Options
 * with at least one binding replace all bindings of the engine they are used with. */
NAUTILUS_C_API NautilusStatus nautilus_options_set_binding(NautilusOptionsRef options, NautilusStringRef name,
                                                           void* address, uint32_t size, uint32_t align);

/* -- Types --------------------------------------------------------------- */

/* The type of a value. Signedness is part of it: it decides how a value is divided, shifted right, compared, converted
 * and passed to native functions. */
typedef int32_t NautilusType;
enum {
	NAUTILUS_TYPE_VOID = 0,
	NAUTILUS_TYPE_BOOL = 1,
	NAUTILUS_TYPE_I8 = 2,
	NAUTILUS_TYPE_I16 = 3,
	NAUTILUS_TYPE_I32 = 4,
	NAUTILUS_TYPE_I64 = 5,
	NAUTILUS_TYPE_U8 = 6,
	NAUTILUS_TYPE_U16 = 7,
	NAUTILUS_TYPE_U32 = 8,
	NAUTILUS_TYPE_U64 = 9,
	NAUTILUS_TYPE_F32 = 10,
	NAUTILUS_TYPE_F64 = 11,
	NAUTILUS_TYPE_PTR = 12,
	/* The types of plugins, such as a vector or a 128-bit integer, have numbers above this one. A number is that of the
	 * type in this process only: nautilus_ir_extension_type() in nautilus/c/ir.h finds it by the name of the type.
	 * Which functions take such types is said in builder.h and ir.h. The type of a function in an image that is not
	 * loaded is this number itself. */
	NAUTILUS_TYPE_EXTENSION = 256,
};

/* -- Loop attributes ----------------------------------------------------- */

/* What the author of a loop says about it, as a set of bits: the compiler cannot find it in the loop itself. For
 * nautilus_set_loop_attributes() of builder.h and nautilus_ir_set_loop_attributes() of ir.h. */
typedef uint32_t NautilusLoopAttributes;
enum {
	NAUTILUS_LOOP_NONE = 0,
	/* A wish: make vector code of the loop where that is possible, also without the option "simd.vectorize". Needs the
	 * SIMD plugin. */
	NAUTILUS_LOOP_VECTORIZE = 1u << 0,
	/* A wish: keep the loop scalar. Not together with NAUTILUS_LOOP_VECTORIZE. */
	NAUTILUS_LOOP_NO_VECTORIZE = 1u << 1,
	/* A promise: no memory that the loop writes overlaps other memory that the loop reads or writes, except where one
	 * iteration reads and writes the same address. A loop that does not keep it computes wrong results. */
	NAUTILUS_LOOP_NO_OVERLAP = 1u << 2,
};
/* A wish: `n` copies of the body per step of the compiled loop, from 1 (the loop stays as it is) to 65535. Read by the
 * "mlir" backend. */
#define NAUTILUS_LOOP_UNROLL(n) ((NautilusLoopAttributes) (n) << 16)

/* -- Function pointers --------------------------------------------------- */

/* A native function, as a generic function pointer. ISO C does not allow converting function pointers to or from
 * void*, but does allow converting between function pointer types, so cast to and from the real signature:
 *     int64_t (*add)(int64_t, int64_t) = (int64_t (*)(int64_t, int64_t)) fn; */
typedef void (*NautilusFunctionPointer)(void);

/* The address of a native function, as a NautilusSymbolResolver returns it and a NautilusSymbolNamer gets it. */
static inline void* nautilus_function_address(NautilusFunctionPointer function) {
	return (void*) (uintptr_t) function;
}

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_COMMON_H */
