/*
 * Nautilus C API: the specialization plugin, code that is compiled again for what its profiles have seen
 * (docs/specialization.md).
 *
 * A specialized module compiles the module that a callback builds, once for each version. The callback asks
 * nautilus_profile_decide() what to do at a profile, and builds that:
 *
 *   - RECORD: nautilus_build_profile_record(), then the code for any value;
 *   - GUARD: a condition that holds if the speculation does. The arm where it holds is the code for what is expected.
 *     The other arm calls nautilus_build_profile_record() and goes on with the code for any value;
 *   - NOTHING: the code for any value.
 *
 * In the code for any value behind a failed guard, further guards are not worth having: treat GUARD as NOTHING there.
 *
 * The hints ("specialization.assume_range", ...) are intrinsics, see nautilus_build_call_intrinsic().
 */
#ifndef NAUTILUS_C_SPECIALIZATION_H
#define NAUTILUS_C_SPECIALIZATION_H

#include "nautilus/c/builder.h"
#include "nautilus/c/common.h"
#include "nautilus/c/engine.h"

#ifdef __cplusplus
extern "C" {
#endif

/* -- Profiles ------------------------------------------------------------- */

typedef int32_t NautilusProfileKind;
enum {
	NAUTILUS_PROFILE_VALUE = 0,     /* the values of an integer or a pointer: one, up to four, or any */
	NAUTILUS_PROFILE_RANGE = 1,     /* the smallest and the largest value of an integer */
	NAUTILUS_PROFILE_CONDITION = 2, /* which way a condition went */
	NAUTILUS_PROFILE_BRANCH = 3,    /* whether code that is expected not to run was reached */
	/* A fact that holds until nautilus_assumption_invalidate(). */
	NAUTILUS_PROFILE_ASSUMPTION = 4,
};

/* Owned by the caller. Compiled code refers to it by address: it must outlive the code. Any thread may use it. */
typedef struct NautilusOpaqueProfile* NautilusProfileRef;

/* `type` is the type of the value of a VALUE or RANGE profile, else NAUTILUS_TYPE_VOID. */
NAUTILUS_C_API NautilusProfileRef nautilus_profile_create(NautilusProfileKind kind, NautilusType type);
NAUTILUS_C_API void nautilus_profile_dispose(NautilusProfileRef profile);

/* For good. Code that asks after this does not rely on the fact any more. */
NAUTILUS_C_API NautilusStatus nautilus_assumption_invalidate(NautilusProfileRef assumption);
NAUTILUS_C_API bool nautilus_assumption_is_valid(NautilusProfileRef assumption);

typedef int32_t NautilusSpeculationAction;
enum {
	NAUTILUS_SPECULATION_NOTHING = 0,
	NAUTILUS_SPECULATION_RECORD = 1,
	NAUTILUS_SPECULATION_GUARD = 2,
};

typedef struct {
	NautilusSpeculationAction action;
	/* Of a VALUE: how many of `values` to expect, the most frequent first. */
	uint32_t value_count;
	/* As 64 bits, a signed value sign-extended. Of a RANGE: the bounds, both inclusive. Of a CONDITION: 1 if it is
	 * expected to be true, else 0. */
	uint64_t values[4];
	/* Of a RANGE: which of the bounds the guard has to check. */
	bool check_low, check_high;
	/* Of a CONDITION: the probability that it is true, negative if unknown. */
	double probability;
} NautilusSpeculation;

/* What the version that is being compiled does at `profile`; NOTHING outside of the callback of a specialized module. It
 * is the same for every use of the profile in the version. `max_values` limits the values of a VALUE to expect, 1 to 4.
 * `file` and `line` are the place of the use, for reports. */
NAUTILUS_C_API NautilusStatus nautilus_profile_decide(NautilusProfileRef profile, uint32_t max_values,
                                                      NautilusStringRef file, uint32_t line, NautilusSpeculation* out);

/* Records `value` in the profile, and counts a failed guard if the version speculates. `value` has the type of the
 * profile, is a BOOL for a CONDITION, and is ignored for a BRANCH and an ASSUMPTION. */
NAUTILUS_C_API NautilusStatus nautilus_build_profile_record(NautilusFunctionRef function, NautilusProfileRef profile,
                                                            NautilusValue value);
/* Whether the assumption holds when the code runs: the condition of its guard. */
NAUTILUS_C_API NautilusValue nautilus_build_assumption_holds(NautilusFunctionRef function,
                                                             NautilusProfileRef assumption);

/* -- Specialized modules -------------------------------------------------- */

/* What a version was compiled for. */
typedef int32_t NautilusSpecializationMode;
enum {
	NAUTILUS_SPECIALIZATION_PROFILE = 0,
	NAUTILUS_SPECIALIZATION_SPECULATE = 1,
	NAUTILUS_SPECIALIZATION_GENERIC = 2,
};

/* Builds the module of a version and hands it over. All its functions must be finished, and every version must have the
 * same exported functions. Never called by two threads at once, but with `background` on a thread of the library. On
 * failure it returns NULL, with the reason in `error` (valid until the next call) or, if that is left empty, as the last
 * error of the thread. */
typedef NautilusModuleRef (*NautilusSpecializedBuilder)(void* user, NautilusStringRef* error);
/* A compilation has ended; `error` is empty if the version is in use. With `final`, no other one is tried. */
typedef void (*NautilusSpecializationListener)(void* user, NautilusSpecializationMode mode, uint64_t nanoseconds,
                                               NautilusStringRef error, bool final);

/* docs/specialization.md describes them. The options "specialization.*" of the engine win over them. */
typedef struct {
	uint64_t warmup_calls;
	uint64_t deoptimization_threshold;
	uint32_t max_specializations;
	uint32_t max_failures;
	bool automatic;
	bool background;
	bool enabled;
	NautilusStringRef name;
	NautilusSpecializationListener listener; /* may be NULL */
	void* listener_user;
} NautilusSpecializationSettings;
/* The defaults. */
NAUTILUS_C_API void nautilus_specialization_settings_init(NautilusSpecializationSettings* settings);

/* Owned by the caller. */
typedef struct NautilusOpaqueSpecialized* NautilusSpecializedRef;

/* Compiles the first version, which records the profiles. The engine must outlive the result. `settings` and `overrides`
 * (as in nautilus_engine_compile()) may be NULL. */
NAUTILUS_C_API NautilusSpecializedRef nautilus_specialized_create(NautilusEngineRef engine,
                                                                  NautilusSpecializedBuilder builder, void* user,
                                                                  const NautilusSpecializationSettings* settings,
                                                                  NautilusOptionsRef overrides);
/* Waits for a compilation that is running. No call may be running. */
NAUTILUS_C_API void nautilus_specialized_dispose(NautilusSpecializedRef specialized);

/* The index of an exported function, which is the same in every version. */
NAUTILUS_C_API NautilusStatus nautilus_specialized_find(NautilusSpecializedRef specialized, NautilusStringRef name,
                                                        size_t* index);
/* The function to run for one call, which is counted: ask again for the next call. NULL for an unknown index. */
NAUTILUS_C_API NautilusCallableRef nautilus_specialized_enter(NautilusSpecializedRef specialized, size_t index);

/* Compiles for what the profiles have seen so far, and returns when that version is in use. */
NAUTILUS_C_API NautilusStatus nautilus_specialized_specialize(NautilusSpecializedRef specialized);
/* Waits until no compilation is queued or running, for at most `timeout_ms` milliseconds, or without a limit if it is
 * negative. Returns false if the time was over first. */
NAUTILUS_C_API bool nautilus_specialized_wait(NautilusSpecializedRef specialized, int64_t timeout_ms);
/* Frees the versions that were replaced, and returns their number. No call may be running. */
NAUTILUS_C_API size_t nautilus_specialized_release_replaced(NautilusSpecializedRef specialized);

NAUTILUS_C_API NautilusSpecializationMode nautilus_specialized_mode(NautilusSpecializedRef specialized);
/* How often it was compiled for its profiles, and how many guards have failed. */
NAUTILUS_C_API uint32_t nautilus_specialized_specializations(NautilusSpecializedRef specialized);
NAUTILUS_C_API uint64_t nautilus_specialized_deoptimizations(NautilusSpecializedRef specialized);
/* What it is doing and what the code relies on, as text. */
NAUTILUS_C_API NautilusStatus nautilus_specialized_explain(NautilusSpecializedRef specialized, NautilusString* out);

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_SPECIALIZATION_H */
