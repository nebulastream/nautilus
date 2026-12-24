#include "nautilus/api/c/CApiInternal.hpp"
#include "nautilus/c/profiling.h"
#include "nautilus/profiling/counters.hpp"
#include "nautilus/profiling/sampler.hpp"

using namespace nautilus;
using namespace nautilus::capi;

struct NautilusOpaqueCounters {
	profiling::CounterSet set;
};
struct NautilusOpaqueSampler {
	profiling::Sampler sampler;
};

namespace {

static_assert(NAUTILUS_SAMPLE_JIT == static_cast<int>(profiling::SymbolOrigin::Jit));
static_assert(NAUTILUS_SAMPLE_HOST == static_cast<int>(profiling::SymbolOrigin::Host));
static_assert(NAUTILUS_SAMPLE_UNRESOLVED == static_cast<int>(profiling::SymbolOrigin::Unresolved));

NautilusStringRef borrowView(std::string_view text) noexcept {
	return {text.data(), text.size()};
}

template <typename F>
NautilusStatus on(NautilusCountersRef counters, F&& body) {
	return status([&] {
		require(counters != nullptr, "counters is NULL");
		body(counters->set);
	});
}
template <typename F>
NautilusStatus on(NautilusSamplerRef sampler, F&& body) {
	return status([&] {
		require(sampler != nullptr, "sampler is NULL");
		body(sampler->sampler);
	});
}

} // namespace

NautilusCountersRef nautilus_counters_create(const NautilusStringRef* events, size_t count, uint16_t max_threads) {
	return guarded<NautilusCountersRef>(nullptr, [&] {
		require(events != nullptr || count == 0, "events is NULL");
		if (count == 0 && max_threads == 0) {
			return new NautilusOpaqueCounters {profiling::CounterSet()};
		}
		std::vector<std::string> names;
		for (size_t i = 0; i < count; ++i) {
			names.emplace_back(view(events[i]));
		}
		if (names.empty()) {
			names = profiling::CounterSet().events();
		}
		return new NautilusOpaqueCounters {profiling::CounterSet(std::move(names), max_threads)};
	});
}
void nautilus_counters_dispose(NautilusCountersRef counters) {
	delete counters;
}
bool nautilus_counters_available(NautilusCountersRef counters) {
	return counters != nullptr && counters->set.available();
}
NautilusStringRef nautilus_counters_unavailable_reason(NautilusCountersRef counters) {
	return counters == nullptr ? NautilusStringRef {} : borrowView(counters->set.unavailableReason());
}
NautilusStatus nautilus_counters_start(NautilusCountersRef counters) {
	return on(counters, [](auto& set) { set.start(); });
}
NautilusStatus nautilus_counters_stop(NautilusCountersRef counters) {
	return on(counters, [](auto& set) { set.stop(); });
}
NautilusStatus nautilus_counters_stop_all(NautilusCountersRef counters) {
	return on(counters, [](auto& set) { set.stopAll(); });
}
NautilusStatus nautilus_counters_reset(NautilusCountersRef counters) {
	return on(counters, [](auto& set) { set.reset(); });
}
size_t nautilus_counters_result_count(NautilusCountersRef counters) {
	return counters == nullptr ? 0 : counters->set.result().entries().size();
}
NautilusStatus nautilus_counters_result(NautilusCountersRef counters, size_t index, NautilusStringRef* name,
                                        double* value) {
	return on(counters, [&](auto& set) {
		const auto& entries = set.result().entries();
		require(index < entries.size() && name != nullptr && value != nullptr,
		        "no such result, or name or value is NULL");
		*name = borrow(entries[index].name);
		*value = entries[index].value;
	});
}
NautilusStatus nautilus_counters_table(NautilusCountersRef counters, NautilusString* out) {
	return on(counters, [&](auto& set) {
		require(out != nullptr, "out is NULL");
		*out = own(set.result().table());
	});
}

NautilusSamplerRef nautilus_sampler_create(const NautilusSamplerSettings* settings) {
	return guarded<NautilusSamplerRef>(nullptr, [&] {
		profiling::Sampler::Options options;
		if (settings != nullptr) {
			if (settings->event.length != 0) {
				options.event = view(settings->event);
			}
			if (settings->period != 0) {
				options.period = settings->period;
			}
			if (settings->buffer_pages != 0) {
				options.bufferPages = settings->buffer_pages;
			}
			options.maxThreads = settings->max_threads;
			options.callchain = settings->callchain;
		}
		return new NautilusOpaqueSampler {profiling::Sampler(std::move(options))};
	});
}
void nautilus_sampler_dispose(NautilusSamplerRef sampler) {
	delete sampler;
}
bool nautilus_sampler_available(NautilusSamplerRef sampler) {
	return sampler != nullptr && sampler->sampler.available();
}
NautilusStringRef nautilus_sampler_unavailable_reason(NautilusSamplerRef sampler) {
	return sampler == nullptr ? NautilusStringRef {} : borrowView(sampler->sampler.unavailableReason());
}
NautilusStatus nautilus_sampler_start(NautilusSamplerRef sampler) {
	return on(sampler, [](auto& s) { s.start(); });
}
NautilusStatus nautilus_sampler_stop(NautilusSamplerRef sampler) {
	return on(sampler, [](auto& s) { s.stop(); });
}
NautilusStatus nautilus_sampler_stop_all(NautilusSamplerRef sampler) {
	return on(sampler, [](auto& s) { s.stopAll(); });
}
NautilusStatus nautilus_sampler_reset(NautilusSamplerRef sampler) {
	return on(sampler, [](auto& s) { s.reset(); });
}
uint64_t nautilus_sampler_total(NautilusSamplerRef sampler) {
	return sampler == nullptr ? 0 : sampler->sampler.report().total();
}
uint64_t nautilus_sampler_jit_samples(NautilusSamplerRef sampler) {
	return sampler == nullptr ? 0 : sampler->sampler.report().jitSamples();
}
size_t nautilus_sampler_site_count(NautilusSamplerRef sampler) {
	return sampler == nullptr ? 0 : sampler->sampler.report().sites().size();
}
NautilusStatus nautilus_sampler_site(NautilusSamplerRef sampler, size_t index, NautilusSampleSite* out) {
	return on(sampler, [&](auto& s) {
		const auto& sites = s.report().sites();
		require(index < sites.size() && out != nullptr, "no such site, or out is NULL");
		const auto& site = sites[index];
		*out = {borrow(site.symbol), site.samples, site.share, static_cast<NautilusSampleOrigin>(site.origin)};
	});
}
NautilusStatus nautilus_sampler_report(NautilusSamplerRef sampler, NautilusSampleReport report, NautilusString* out) {
	return on(sampler, [&](auto& s) {
		require(out != nullptr, "out is NULL");
		const auto& r = s.report();
		switch (report) {
		case NAUTILUS_SAMPLE_REPORT_TABLE:
			*out = own(r.table());
			return;
		case NAUTILUS_SAMPLE_REPORT_CSV:
			*out = own(r.csv());
			return;
		case NAUTILUS_SAMPLE_REPORT_FOLDED_STACKS:
			*out = own(r.foldedStacks());
			return;
		case NAUTILUS_SAMPLE_REPORT_FLAME_GRAPH:
			*out = own(r.flameGraph());
			return;
		case NAUTILUS_SAMPLE_REPORT_SOURCE:
			*out = own(r.annotateSource());
			return;
		default:
			throw ApiError(NAUTILUS_ERROR_INVALID_ARGUMENT, "unknown report");
		}
	});
}
