#include "CApiTestUtil.hpp"
#include "nautilus/c/builder.h"
#include "nautilus/c/specialization.h"
#include <catch2/catch_test_macros.hpp>
#include <string>

namespace nautilus::capi::test {

namespace {

/// f(x, d) = x / d, for a `d` that hardly changes.
struct Division {
	NautilusProfileRef divisor = nautilus_profile_create(NAUTILUS_PROFILE_VALUE, NAUTILUS_TYPE_I64);
	NautilusSpeculation decided {};
	int builds = 0;
	const char* failure = nullptr;

	~Division() {
		nautilus_profile_dispose(divisor);
	}
	NautilusModuleRef build() {
		builds++;
		const auto module = nautilus_module_create();
		const NautilusType types[] = {NAUTILUS_TYPE_I64, NAUTILUS_TYPE_I64};
		const auto f =
		    nautilus_module_add_function(module, str("f"), NAUTILUS_TYPE_I64, types, 2, NAUTILUS_LINKAGE_EXPORTED);
		const auto x = nautilus_build_param(f, 0);
		const auto d = nautilus_build_param(f, 1);
		CHECK(nautilus_profile_decide(divisor, 4, str("file.c"), 7, &decided) == NAUTILUS_OK);
		if (decided.action == NAUTILUS_SPECULATION_GUARD) {
			const auto expected = nautilus_build_int(f, NAUTILUS_TYPE_I64, static_cast<int64_t>(decided.values[0]));
			nautilus_begin_if(f, nautilus_build_compare(f, NAUTILUS_CMP_EQ, d, expected));
			nautilus_build_return(f, nautilus_build_binary(f, NAUTILUS_OP_DIV, x, expected));
			nautilus_end_if(f);
		}
		if (decided.action != NAUTILUS_SPECULATION_NOTHING) {
			CHECK(nautilus_build_profile_record(f, divisor, d) == NAUTILUS_OK);
		}
		nautilus_build_return(f, nautilus_build_binary(f, NAUTILUS_OP_DIV, x, d));
		CHECK(nautilus_function_finish(f) == NAUTILUS_OK);
		return module;
	}
	static NautilusModuleRef callback(void* user, NautilusStringRef* error) {
		auto& self = *static_cast<Division*>(user);
		if (self.failure != nullptr) {
			*error = str(self.failure);
			return nullptr;
		}
		return self.build();
	}
};

int64_t call(NautilusSpecializedRef specialized, int64_t x, int64_t d) {
	const NautilusScalar arguments[] = {nautilus_scalar_i64(x), nautilus_scalar_i64(d)};
	NautilusScalar result {};
	CHECK(nautilus_callable_call(nautilus_specialized_enter(specialized, 0), arguments, 2, &result) == NAUTILUS_OK);
	return result.as.i64;
}

} // namespace

TEST_CASE("specialization C API: a module is compiled again for its profile", "[specialization][c-api]") {
	for (const auto* backend : backends()) {
		INFO(backend);
		const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
		Division division;
		NautilusSpecializationSettings settings;
		nautilus_specialization_settings_init(&settings);
		settings.automatic = false;
		settings.background = false;
		settings.name = str("division");
		const auto specialized =
		    nautilus_specialized_create(engine.get(), &Division::callback, &division, &settings, nullptr);
		INFO(lastError());
		REQUIRE(specialized != nullptr);
		size_t index = 99;
		REQUIRE(nautilus_specialized_find(specialized, str("f"), &index) == NAUTILUS_OK);
		CHECK(index == 0);
		CHECK(nautilus_specialized_find(specialized, str("g"), &index) == NAUTILUS_ERROR_NOT_FOUND);
		CHECK(nautilus_specialized_enter(specialized, 1) == nullptr);

		CHECK(nautilus_specialized_mode(specialized) == NAUTILUS_SPECIALIZATION_PROFILE);
		CHECK(division.decided.action == NAUTILUS_SPECULATION_RECORD);
		for (int64_t i = 0; i < 100; i++) {
			CHECK(call(specialized, i, 5) == i / 5);
		}
		REQUIRE(nautilus_specialized_specialize(specialized) == NAUTILUS_OK);
		CHECK(nautilus_specialized_mode(specialized) == NAUTILUS_SPECIALIZATION_SPECULATE);
		CHECK(division.decided.action == NAUTILUS_SPECULATION_GUARD);
		REQUIRE(division.decided.value_count == 1);
		CHECK(division.decided.values[0] == 5);
		CHECK(call(specialized, 21, 5) == 4);
		CHECK(nautilus_specialized_deoptimizations(specialized) == 0);
		CHECK(call(specialized, 21, 7) == 3);
		CHECK(nautilus_specialized_deoptimizations(specialized) == 1);
		CHECK(nautilus_specialized_specializations(specialized) == 1);
		CHECK(nautilus_specialized_wait(specialized, -1));
		CHECK(nautilus_specialized_release_replaced(specialized) == 1);

		NautilusString text {};
		REQUIRE(nautilus_specialized_explain(specialized, &text) == NAUTILUS_OK);
		CHECK(std::string(text.data, text.length).find("division") != std::string::npos);
		nautilus_string_dispose(text);
		nautilus_specialized_dispose(specialized);
	}
}

TEST_CASE("specialization C API: a builder can fail", "[specialization][c-api]") {
	const Engine engine(nautilus_engine_create(nullptr));
	Division division;
	division.failure = "there is no table";
	CHECK(nautilus_specialized_create(engine.get(), &Division::callback, &division, nullptr, nullptr) == nullptr);
	CHECK(lastError().find("there is no table") != std::string::npos);
}

TEST_CASE("specialization C API: profiles and assumptions", "[specialization][c-api]") {
	CHECK(nautilus_profile_create(NAUTILUS_PROFILE_VALUE, NAUTILUS_TYPE_VOID) == nullptr);
	CHECK(nautilus_profile_create(99, NAUTILUS_TYPE_I64) == nullptr);
	const auto range = nautilus_profile_create(NAUTILUS_PROFILE_RANGE, NAUTILUS_TYPE_U32);
	REQUIRE(range != nullptr);
	// nobody asks for a version outside of a specialized module
	NautilusSpeculation speculation {};
	speculation.action = 99;
	CHECK(nautilus_profile_decide(range, 4, str(""), 0, &speculation) == NAUTILUS_OK);
	CHECK(speculation.action == NAUTILUS_SPECULATION_NOTHING);
	CHECK(nautilus_assumption_invalidate(range) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	nautilus_profile_dispose(range);

	const auto assumption = nautilus_profile_create(NAUTILUS_PROFILE_ASSUMPTION, NAUTILUS_TYPE_VOID);
	REQUIRE(assumption != nullptr);
	CHECK(nautilus_assumption_is_valid(assumption));
	CHECK(nautilus_assumption_invalidate(assumption) == NAUTILUS_OK);
	CHECK_FALSE(nautilus_assumption_is_valid(assumption));
	nautilus_profile_dispose(assumption);
	nautilus_profile_dispose(nullptr);
}

} // namespace nautilus::capi::test
