/*
 * Nautilus C API: the profiling plugin, hardware counters and a sampler (docs/profiling.md).
 *
 * Both measure the thread that calls start(), until it calls stop(). Where perf_event_open(2) is not permitted or does
 * not exist, they are not available: every call still works and the results are empty.
 */
#ifndef NAUTILUS_C_PROFILING_H
#define NAUTILUS_C_PROFILING_H

#include "nautilus/c/common.h"

#ifdef __cplusplus
extern "C" {
#endif

/* -- Counters ------------------------------------------------------------- */

/* Owned by the caller. */
typedef struct NautilusOpaqueCounters* NautilusCountersRef;

/* Counts `events` ("cycles", "instructions", "cache-misses", ...), or a default set if `count` is 0, on up to
 * `max_threads` threads, 0 for as many as the host runs at once. */
NAUTILUS_C_API NautilusCountersRef nautilus_counters_create(const NautilusStringRef* events, size_t count,
                                                            uint16_t max_threads);
NAUTILUS_C_API void nautilus_counters_dispose(NautilusCountersRef counters);

/* Whether the counters could be opened, and why not, or what was left out. The reason is borrowed. */
NAUTILUS_C_API bool nautilus_counters_available(NautilusCountersRef counters);
NAUTILUS_C_API NautilusStringRef nautilus_counters_unavailable_reason(NautilusCountersRef counters);

/* Begins and ends the window of the calling thread; stop_all() ends every window, when no thread measures any more. */
NAUTILUS_C_API NautilusStatus nautilus_counters_start(NautilusCountersRef counters);
NAUTILUS_C_API NautilusStatus nautilus_counters_stop(NautilusCountersRef counters);
NAUTILUS_C_API NautilusStatus nautilus_counters_stop_all(NautilusCountersRef counters);
/* Discards the results. */
NAUTILUS_C_API NautilusStatus nautilus_counters_reset(NautilusCountersRef counters);

/* The results, summed over the threads. `name` is borrowed until the next call that changes the counters. */
NAUTILUS_C_API size_t nautilus_counters_result_count(NautilusCountersRef counters);
NAUTILUS_C_API NautilusStatus nautilus_counters_result(NautilusCountersRef counters, size_t index,
                                                       NautilusStringRef* name, double* value);
/* The results as a table for people. */
NAUTILUS_C_API NautilusStatus nautilus_counters_table(NautilusCountersRef counters, NautilusString* out);

/* -- Sampler -------------------------------------------------------------- */

/* Owned by the caller. Compiled code has names in its report if it was compiled with the option "perf.sample". */
typedef struct NautilusOpaqueSampler* NautilusSamplerRef;

typedef struct {
	NautilusStringRef event; /* empty for "cycles" */
	uint64_t period;         /* a sample every so many events; 0 for the default */
	uint64_t buffer_pages;   /* of each thread; 0 for the default */
	uint16_t max_threads;    /* 0 for as many as the host runs at once */
	bool callchain;          /* records the callers as well */
} NautilusSamplerSettings;

/* `settings` may be NULL. */
NAUTILUS_C_API NautilusSamplerRef nautilus_sampler_create(const NautilusSamplerSettings* settings);
NAUTILUS_C_API void nautilus_sampler_dispose(NautilusSamplerRef sampler);
NAUTILUS_C_API bool nautilus_sampler_available(NautilusSamplerRef sampler);
NAUTILUS_C_API NautilusStringRef nautilus_sampler_unavailable_reason(NautilusSamplerRef sampler);

NAUTILUS_C_API NautilusStatus nautilus_sampler_start(NautilusSamplerRef sampler);
NAUTILUS_C_API NautilusStatus nautilus_sampler_stop(NautilusSamplerRef sampler);
/* Ends every window and makes the report. */
NAUTILUS_C_API NautilusStatus nautilus_sampler_stop_all(NautilusSamplerRef sampler);
NAUTILUS_C_API NautilusStatus nautilus_sampler_reset(NautilusSamplerRef sampler);

/* All samples, and those in compiled code. */
NAUTILUS_C_API uint64_t nautilus_sampler_total(NautilusSamplerRef sampler);
NAUTILUS_C_API uint64_t nautilus_sampler_jit_samples(NautilusSamplerRef sampler);

typedef int32_t NautilusSampleOrigin;
enum {
	NAUTILUS_SAMPLE_JIT = 0,
	NAUTILUS_SAMPLE_HOST = 1,
	NAUTILUS_SAMPLE_UNRESOLVED = 2,
};
typedef struct {
	NautilusStringRef symbol;
	uint64_t samples;
	double share; /* percent */
	NautilusSampleOrigin origin;
} NautilusSampleSite;
/* The functions that samples were taken in, the hottest first. Borrowed until the next call that changes the sampler.
 */
NAUTILUS_C_API size_t nautilus_sampler_site_count(NautilusSamplerRef sampler);
NAUTILUS_C_API NautilusStatus nautilus_sampler_site(NautilusSamplerRef sampler, size_t index, NautilusSampleSite* out);

typedef int32_t NautilusSampleReport;
enum {
	NAUTILUS_SAMPLE_REPORT_TABLE = 0,
	NAUTILUS_SAMPLE_REPORT_CSV = 1,
	NAUTILUS_SAMPLE_REPORT_FOLDED_STACKS = 2, /* what flamegraph.pl reads */
	NAUTILUS_SAMPLE_REPORT_FLAME_GRAPH = 3,   /* SVG */
	NAUTILUS_SAMPLE_REPORT_SOURCE = 4,        /* the IR with the share of each line */
};
NAUTILUS_C_API NautilusStatus nautilus_sampler_report(NautilusSamplerRef sampler, NautilusSampleReport report,
                                                      NautilusString* out);

#ifdef __cplusplus
}
#endif

#endif /* NAUTILUS_C_PROFILING_H */
