#include "CApiTestUtil.hpp"
#include "nautilus/c/profiling.h"
#include <catch2/catch_test_macros.hpp>
#include <string>

namespace nautilus::capi::test {

static volatile uint64_t sink = 0;
static void work() {
	for (uint64_t i = 0; i < 20'000'000; i++) {
		sink = sink + i;
	}
}

// Whether the machine has counters or not, every call works; without them the results are empty and there is a reason.
TEST_CASE("profiling C API: counters", "[profiling][c-api]") {
	const NautilusStringRef events[] = {str("instructions")};
	const auto counters = nautilus_counters_create(events, 1, 1);
	REQUIRE(counters != nullptr);
	CHECK(nautilus_counters_start(counters) == NAUTILUS_OK);
	work();
	CHECK(nautilus_counters_stop(counters) == NAUTILUS_OK);
	CHECK(nautilus_counters_stop_all(counters) == NAUTILUS_OK);

	const auto count = nautilus_counters_result_count(counters);
	if (nautilus_counters_available(counters)) {
		REQUIRE(count >= 1);
		NautilusStringRef name {};
		double value = 0;
		REQUIRE(nautilus_counters_result(counters, 0, &name, &value) == NAUTILUS_OK);
		CHECK(std::string(name.data, name.length) == "instructions");
		CHECK(value > 20e6);
	} else {
		CHECK(nautilus_counters_unavailable_reason(counters).length > 0);
	}
	CHECK(nautilus_counters_result(counters, count, nullptr, nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	NautilusString table {};
	CHECK(nautilus_counters_table(counters, &table) == NAUTILUS_OK);
	nautilus_string_dispose(table);
	CHECK(nautilus_counters_reset(counters) == NAUTILUS_OK);
	nautilus_counters_dispose(counters);
	nautilus_counters_dispose(nullptr);
}

TEST_CASE("profiling C API: sampler", "[profiling][c-api]") {
	NautilusSamplerSettings settings {};
	settings.max_threads = 1;
	settings.period = 100'000;
	const auto sampler = nautilus_sampler_create(&settings);
	REQUIRE(sampler != nullptr);
	CHECK(nautilus_sampler_start(sampler) == NAUTILUS_OK);
	work();
	CHECK(nautilus_sampler_stop(sampler) == NAUTILUS_OK);
	CHECK(nautilus_sampler_stop_all(sampler) == NAUTILUS_OK);

	const auto sites = nautilus_sampler_site_count(sampler);
	if (nautilus_sampler_available(sampler)) {
		CHECK(nautilus_sampler_total(sampler) > 0);
		CHECK(nautilus_sampler_jit_samples(sampler) == 0);
		REQUIRE(sites > 0);
		NautilusSampleSite site {};
		REQUIRE(nautilus_sampler_site(sampler, 0, &site) == NAUTILUS_OK);
		CHECK(site.samples > 0);
		CHECK(site.origin != NAUTILUS_SAMPLE_JIT);
	} else {
		CHECK(nautilus_sampler_unavailable_reason(sampler).length > 0);
		CHECK(sites == 0);
	}
	CHECK(nautilus_sampler_site(sampler, sites, nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	for (NautilusSampleReport report = NAUTILUS_SAMPLE_REPORT_TABLE; report <= NAUTILUS_SAMPLE_REPORT_SOURCE;
	     report++) {
		NautilusString text {};
		CHECK(nautilus_sampler_report(sampler, report, &text) == NAUTILUS_OK);
		nautilus_string_dispose(text);
	}
	NautilusString text {};
	CHECK(nautilus_sampler_report(sampler, 99, &text) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_sampler_report(sampler, NAUTILUS_SAMPLE_REPORT_TABLE, nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_sampler_reset(sampler) == NAUTILUS_OK);
	CHECK(nautilus_sampler_total(sampler) == 0);
	CHECK(nautilus_sampler_site_count(sampler) == 0);
	nautilus_sampler_dispose(sampler);
}

TEST_CASE("profiling C API: defaults and arguments that are NULL", "[profiling][c-api]") {
	// no events means the default ones, with and without a number of threads
	for (const uint16_t threads : {0, 2}) {
		const auto counters = nautilus_counters_create(nullptr, 0, threads);
		REQUIRE(counters != nullptr);
		CHECK((nautilus_counters_available(counters) || nautilus_counters_unavailable_reason(counters).length > 0));
		nautilus_counters_dispose(counters);
	}
	CHECK(nautilus_counters_create(nullptr, 1, 1) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);

	CHECK_FALSE(nautilus_counters_available(nullptr));
	CHECK(nautilus_counters_unavailable_reason(nullptr).length == 0);
	CHECK(nautilus_counters_result_count(nullptr) == 0);
	CHECK(nautilus_counters_start(nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_counters_reset(nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);

	const auto sampler = nautilus_sampler_create(nullptr);
	REQUIRE(sampler != nullptr);
	nautilus_sampler_dispose(sampler);
	NautilusSamplerSettings settings {};
	settings.event = str("no-such-event"); // an error of the settings is a reason too, not a NULL
	settings.buffer_pages = 8;
	const auto unknown = nautilus_sampler_create(&settings);
	REQUIRE(unknown != nullptr);
	CHECK(nautilus_sampler_start(unknown) == NAUTILUS_OK);
	CHECK(nautilus_sampler_stop_all(unknown) == NAUTILUS_OK);
	CHECK(nautilus_sampler_unavailable_reason(unknown).length > 0);
	CHECK(nautilus_sampler_total(unknown) == 0);
	nautilus_sampler_dispose(unknown);

	CHECK_FALSE(nautilus_sampler_available(nullptr));
	CHECK(nautilus_sampler_total(nullptr) == 0);
	CHECK(nautilus_sampler_jit_samples(nullptr) == 0);
	CHECK(nautilus_sampler_site_count(nullptr) == 0);
	CHECK(nautilus_sampler_unavailable_reason(nullptr).length == 0);
	CHECK(nautilus_sampler_reset(nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	nautilus_sampler_dispose(nullptr);
}

} // namespace nautilus::capi::test
