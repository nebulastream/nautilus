#include "CApiTestUtil.hpp"
#include "nautilus/c/builder.h"
#include "nautilus/c/specialization.h"
#include <catch2/catch_test_macros.hpp>
#include <functional>
#include <string>
#include <utility>
#include <vector>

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

namespace {

/// One exported function f, whose body a test builds, compiled for its profile whenever the test asks for it.
class Specialized {
public:
	using Body = std::function<void(NautilusFunctionRef)>;

	Specialized(const char* backend, std::vector<NautilusType> parameters, Body body)
	    : engine_(nautilus_engine_create(withOption("engine.backend", backend).get())),
	      parameters_(std::move(parameters)), body_(std::move(body)) {
		NautilusSpecializationSettings settings;
		nautilus_specialization_settings_init(&settings);
		settings.automatic = false;
		settings.background = false;
		module_ = nautilus_specialized_create(engine_.get(), &Specialized::build, this, &settings, nullptr);
		INFO(lastError());
		REQUIRE(module_ != nullptr);
	}
	~Specialized() {
		nautilus_specialized_dispose(module_);
	}
	Specialized(const Specialized&) = delete;
	Specialized& operator=(const Specialized&) = delete;

	int64_t operator()(const std::vector<NautilusScalar>& arguments) const {
		NautilusScalar result {};
		CHECK(nautilus_callable_call(nautilus_specialized_enter(module_, 0), arguments.data(), arguments.size(),
		                             &result) == NAUTILUS_OK);
		CHECK(result.type == NAUTILUS_TYPE_I64);
		return result.as.i64;
	}
	void specialize() const {
		REQUIRE(nautilus_specialized_specialize(module_) == NAUTILUS_OK);
		REQUIRE(nautilus_specialized_mode(module_) == NAUTILUS_SPECIALIZATION_SPECULATE);
	}
	[[nodiscard]] uint64_t failedGuards() const {
		return nautilus_specialized_deoptimizations(module_);
	}

private:
	static NautilusModuleRef build(void* user, NautilusStringRef*) {
		auto& self = *static_cast<Specialized*>(user);
		const auto module = nautilus_module_create();
		const auto f = nautilus_module_add_function(module, str("f"), NAUTILUS_TYPE_I64, self.parameters_.data(),
		                                            self.parameters_.size(), NAUTILUS_LINKAGE_EXPORTED);
		self.body_(f);
		CHECK(nautilus_function_finish(f) == NAUTILUS_OK);
		return module;
	}

	Engine engine_;
	std::vector<NautilusType> parameters_;
	Body body_;
	NautilusSpecializedRef module_ = nullptr;
};

struct Profile {
	Profile(NautilusProfileKind kind, NautilusType type) : ref(nautilus_profile_create(kind, type)) {
		REQUIRE(ref != nullptr);
	}
	~Profile() {
		nautilus_profile_dispose(ref);
	}
	Profile(const Profile&) = delete;
	Profile& operator=(const Profile&) = delete;

	NautilusSpeculation decide() const {
		NautilusSpeculation result {};
		CHECK(nautilus_profile_decide(ref, 1, str("file.c"), 1, &result) == NAUTILUS_OK);
		return result;
	}

	const NautilusProfileRef ref;
};

NautilusScalar scalarOf(NautilusType type, int64_t value) {
	NautilusScalar scalar {};
	scalar.type = type;
	scalar.as.i64 = value; // the narrower types read the low bytes
	return scalar;
}

} // namespace

TEST_CASE("specialization C API: the interval of an integer is guarded", "[specialization][c-api]") {
	struct Case {
		NautilusType type;
		std::vector<int64_t> seen;
		/// The bounds, rounded outward to 1, 0 and powers of two, and what is outside of them.
		int64_t low, high;
		bool checkLow, checkHigh;
		int64_t outside;
	};
	const Case cases[] = {
	    {NAUTILUS_TYPE_I8, {3, 5}, 1, 7, true, true, 9},       {NAUTILUS_TYPE_U8, {200, 1}, 1, 255, true, false, 0},
	    {NAUTILUS_TYPE_I16, {-3, 5}, -4, 7, true, true, -5},   {NAUTILUS_TYPE_U16, {0, 9}, 0, 15, false, true, 16},
	    {NAUTILUS_TYPE_I32, {-9, -2}, -16, -1, true, true, 0}, {NAUTILUS_TYPE_U32, {7}, 1, 7, true, true, 4000000000},
	    {NAUTILUS_TYPE_I64, {0, 0}, 0, 0, true, true, -1},     {NAUTILUS_TYPE_U64, {64}, 1, 127, true, true, 128},
	};
	for (const auto* backend : backends()) {
		for (const auto& c : cases) {
			CAPTURE(backend, c.type);
			const Profile profile(NAUTILUS_PROFILE_RANGE, c.type);
			NautilusSpeculation decided {};
			int guards = 0;
			const Specialized specialized(backend, {c.type}, [&](NautilusFunctionRef f) {
				const auto x = nautilus_build_param(f, 0);
				decided = profile.decide();
				if (decided.action == NAUTILUS_SPECULATION_GUARD) {
					++guards;
					auto inside = nautilus_build_bool(f, true);
					const auto require = [&](NautilusCompareOp op, uint64_t bound) {
						const auto limit = nautilus_build_int(f, c.type, static_cast<int64_t>(bound));
						inside =
						    nautilus_build_binary(f, NAUTILUS_OP_AND, inside, nautilus_build_compare(f, op, x, limit));
					};
					if (decided.check_low) {
						require(NAUTILUS_CMP_GE, decided.values[0]);
					}
					if (decided.check_high) {
						require(NAUTILUS_CMP_LE, decided.values[1]);
					}
					nautilus_begin_if(f, inside);
					nautilus_build_return(f, nautilus_build_cast(f, x, NAUTILUS_TYPE_I64));
					nautilus_end_if(f);
				}
				if (decided.action != NAUTILUS_SPECULATION_NOTHING) {
					CHECK(nautilus_build_profile_record(f, profile.ref, x) == NAUTILUS_OK);
				}
				nautilus_build_return(f, nautilus_build_cast(f, x, NAUTILUS_TYPE_I64));
			});
			CHECK(decided.action == NAUTILUS_SPECULATION_RECORD);
			for (const auto x : c.seen) {
				CHECK(specialized({scalarOf(c.type, x)}) == x);
			}
			specialized.specialize();
			REQUIRE(guards == 1);
			CHECK(static_cast<int64_t>(decided.values[0]) == c.low);
			CHECK(static_cast<int64_t>(decided.values[1]) == c.high);
			CHECK(decided.check_low == c.checkLow);
			CHECK(decided.check_high == c.checkHigh);
			for (const auto x : c.seen) {
				CHECK(specialized({scalarOf(c.type, x)}) == x);
			}
			CHECK(specialized.failedGuards() == 0);
			CHECK(specialized({scalarOf(c.type, c.outside)}) == c.outside);
			CHECK(specialized.failedGuards() == 1);
		}
	}
}

TEST_CASE("specialization C API: a condition that always went one way is guarded", "[specialization][c-api]") {
	for (const auto* backend : backends()) {
		for (const bool usual : {false, true}) {
			CAPTURE(backend, usual);
			const Profile profile(NAUTILUS_PROFILE_CONDITION, NAUTILUS_TYPE_VOID);
			NautilusSpeculation decided {};
			// 1 if the condition holds, else 2
			const Specialized specialized(backend, {NAUTILUS_TYPE_BOOL}, [&](NautilusFunctionRef f) {
				const auto condition = nautilus_build_param(f, 0);
				const auto one = nautilus_build_int(f, NAUTILUS_TYPE_I64, 1);
				const auto two = nautilus_build_int(f, NAUTILUS_TYPE_I64, 2);
				decided = profile.decide();
				if (decided.action == NAUTILUS_SPECULATION_GUARD) {
					const bool expected = decided.values[0] != 0;
					nautilus_begin_if(f, expected ? condition : nautilus_build_not(f, condition));
					nautilus_build_return(f, expected ? one : two);
					nautilus_end_if(f);
				}
				if (decided.action != NAUTILUS_SPECULATION_NOTHING) {
					CHECK(nautilus_build_profile_record(f, profile.ref, condition) == NAUTILUS_OK);
				}
				nautilus_build_return(f, nautilus_build_select(f, condition, one, two));
			});
			CHECK(decided.action == NAUTILUS_SPECULATION_RECORD);
			CHECK(decided.probability < 0);
			for (int i = 0; i < 3; ++i) {
				CHECK(specialized({boolean(usual)}) == (usual ? 1 : 2));
			}
			specialized.specialize();
			CHECK(decided.action == NAUTILUS_SPECULATION_GUARD);
			CHECK(decided.values[0] == (usual ? 1 : 0));
			CHECK(decided.probability == (usual ? 1.0 : 0.0));
			CHECK(specialized({boolean(usual)}) == (usual ? 1 : 2));
			CHECK(specialized.failedGuards() == 0);
			CHECK(specialized({boolean(!usual)}) == (usual ? 2 : 1));
			CHECK(specialized.failedGuards() == 1);

			// it went both ways now: no guard, but a probability from the three recorded calls and the failed guard
			specialized.specialize();
			CHECK(decided.action == NAUTILUS_SPECULATION_NOTHING);
			CHECK(decided.probability == (usual ? 0.75 : 0.25));
			CHECK(specialized({boolean(!usual)}) == (usual ? 2 : 1));
			CHECK(specialized.failedGuards() == 1);
		}
	}
}

TEST_CASE("specialization C API: a branch that nothing reached is guarded", "[specialization][c-api]") {
	for (const auto* backend : backends()) {
		CAPTURE(backend);
		const Profile profile(NAUTILUS_PROFILE_BRANCH, NAUTILUS_TYPE_VOID);
		NautilusSpeculation decided {};
		// |x|; a negative x is the rare case
		const Specialized specialized(backend, {NAUTILUS_TYPE_I64}, [&](NautilusFunctionRef f) {
			const auto x = nautilus_build_param(f, 0);
			nautilus_begin_if(
			    f, nautilus_build_compare(f, NAUTILUS_CMP_LT, x, nautilus_build_int(f, NAUTILUS_TYPE_I64, 0)));
			decided = profile.decide();
			if (decided.action != NAUTILUS_SPECULATION_NOTHING) {
				CHECK(nautilus_build_profile_record(f, profile.ref, NautilusValue {}) == NAUTILUS_OK);
			}
			nautilus_build_return(f, nautilus_build_neg(f, x));
			nautilus_end_if(f);
			nautilus_build_return(f, x);
		});
		CHECK(decided.action == NAUTILUS_SPECULATION_RECORD);
		CHECK(specialized({scalarOf(NAUTILUS_TYPE_I64, 4)}) == 4);
		specialized.specialize();
		CHECK(decided.action == NAUTILUS_SPECULATION_GUARD);
		CHECK(specialized({scalarOf(NAUTILUS_TYPE_I64, 5)}) == 5);
		CHECK(specialized.failedGuards() == 0);
		CHECK(specialized({scalarOf(NAUTILUS_TYPE_I64, -5)}) == 5);
		CHECK(specialized.failedGuards() == 1);
		specialized.specialize();
		CHECK(decided.action == NAUTILUS_SPECULATION_NOTHING);
		CHECK(specialized({scalarOf(NAUTILUS_TYPE_I64, -6)}) == 6);
		CHECK(specialized.failedGuards() == 1);
	}
}

TEST_CASE("specialization C API: code asks whether an assumption holds", "[specialization][c-api]") {
	for (const auto* backend : backends()) {
		CAPTURE(backend);
		const Profile profile(NAUTILUS_PROFILE_ASSUMPTION, NAUTILUS_TYPE_VOID);
		NautilusSpeculation decided {};
		const Specialized specialized(backend, {NAUTILUS_TYPE_I64}, [&](NautilusFunctionRef f) {
			const auto x = nautilus_build_param(f, 0);
			decided = profile.decide();
			if (decided.action == NAUTILUS_SPECULATION_GUARD) {
				nautilus_begin_if(f, nautilus_build_assumption_holds(f, profile.ref));
				nautilus_build_return(f, x);
				nautilus_end_if(f);
				CHECK(nautilus_build_profile_record(f, profile.ref, NautilusValue {}) == NAUTILUS_OK);
			}
			nautilus_build_return(f, nautilus_build_neg(f, x));
		});
		specialized.specialize();
		CHECK(decided.action == NAUTILUS_SPECULATION_GUARD);
		CHECK(specialized({scalarOf(NAUTILUS_TYPE_I64, 3)}) == 3);
		CHECK(specialized.failedGuards() == 0);
		REQUIRE(nautilus_assumption_invalidate(profile.ref) == NAUTILUS_OK);
		CHECK(specialized({scalarOf(NAUTILUS_TYPE_I64, 3)}) == -3);
		CHECK(specialized.failedGuards() == 1);
		specialized.specialize();
		CHECK(decided.action == NAUTILUS_SPECULATION_NOTHING);
		CHECK(specialized({scalarOf(NAUTILUS_TYPE_I64, 3)}) == -3);
		CHECK(specialized.failedGuards() == 1);
	}
	// what is not an assumption has no flag
	const Module module(nautilus_module_create());
	const auto f = addFunction(module, "f", NAUTILUS_TYPE_VOID, {});
	const Profile branch(NAUTILUS_PROFILE_BRANCH, NAUTILUS_TYPE_VOID);
	(void) nautilus_build_assumption_holds(f, branch.ref);
	CHECK(lastError().find("not an assumption") != std::string::npos);
	CHECK_FALSE(nautilus_assumption_is_valid(branch.ref));
	CHECK_FALSE(nautilus_assumption_is_valid(nullptr));
}

TEST_CASE("specialization C API: errors of a profile and of the function that records it", "[specialization][c-api]") {
	CHECK(nautilus_profile_create(NAUTILUS_PROFILE_RANGE, NAUTILUS_TYPE_PTR) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_TYPE_MISMATCH);
	for (const auto kind : {NAUTILUS_PROFILE_CONDITION, NAUTILUS_PROFILE_BRANCH, NAUTILUS_PROFILE_ASSUMPTION}) {
		CHECK(nautilus_profile_create(kind, NAUTILUS_TYPE_I32) == nullptr);
		CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_TYPE_MISMATCH);
	}
	const Profile profile(NAUTILUS_PROFILE_VALUE, NAUTILUS_TYPE_I32);
	NautilusSpeculation decided {};
	for (const uint32_t values : {0, 5}) {
		CHECK(nautilus_profile_decide(profile.ref, values, str(""), 0, &decided) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	}

	const Module module(nautilus_module_create());
	const auto f = addFunction(module, "f", NAUTILUS_TYPE_VOID, {NAUTILUS_TYPE_I32});
	const auto x = nautilus_build_param(f, 0);
	CHECK(nautilus_build_profile_record(nullptr, profile.ref, x) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_build_profile_record(f, nullptr, x) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	// an earlier mistake in the function is reported, instead of a call that would go nowhere
	(void) nautilus_build_param(f, 7);
	const auto mistake = nautilus_last_error_code();
	REQUIRE(mistake != NAUTILUS_OK);
	CHECK(nautilus_build_profile_record(f, profile.ref, x) == mistake);
}

TEST_CASE("specialization C API: the listener hears of every version, also of one that fails",
          "[specialization][c-api]") {
	struct Event {
		NautilusSpecializationMode mode;
		std::string error;
		bool final;
	};
	struct State {
		Division division;
		std::vector<Event> events;
	} state;
	const Engine engine(nautilus_engine_create(nullptr));
	NautilusSpecializationSettings settings;
	nautilus_specialization_settings_init(&settings);
	settings.automatic = true;
	settings.background = false;
	settings.warmup_calls = 10;
	settings.max_failures = 1;
	settings.listener_user = &state;
	settings.listener = [](void* user, NautilusSpecializationMode mode, uint64_t, NautilusStringRef error, bool final) {
		static_cast<State*>(user)->events.push_back({mode, {error.data, error.length}, final});
	};
	const auto options = withOption("engine.backend", backends().front());
	const auto specialized =
	    nautilus_specialized_create(engine.get(), &Division::callback, &state.division, &settings, options.get());
	INFO(lastError());
	REQUIRE(specialized != nullptr);
	REQUIRE(state.events.size() == 1);
	CHECK(state.events[0].mode == NAUTILUS_SPECIALIZATION_PROFILE);
	CHECK(state.events[0].error.empty());

	// the calls go on in the first version when no other one can be built
	state.division.failure = "the table is gone";
	for (int64_t i = 0; i < 100; ++i) {
		CHECK(call(specialized, i, 5) == i / 5);
	}
	REQUIRE(state.events.size() == 3);
	CHECK(state.events[1].mode == NAUTILUS_SPECIALIZATION_SPECULATE);
	CHECK(state.events[1].error.find("the table is gone") != std::string::npos);
	CHECK_FALSE(state.events[1].final);
	CHECK(state.events[2].mode == NAUTILUS_SPECIALIZATION_GENERIC);
	CHECK(state.events[2].final);
	CHECK(nautilus_specialized_mode(specialized) == NAUTILUS_SPECIALIZATION_PROFILE);
	CHECK(nautilus_specialized_specialize(specialized) == NAUTILUS_ERROR_COMPILATION_FAILED);
	nautilus_specialized_dispose(specialized);
}

TEST_CASE("specialization C API: versions that cannot be used", "[specialization][c-api]") {
	const Engine engine(nautilus_engine_create(withOption("engine.backend", backends().front()).get()));
	struct State {
		const char* name = "f";
		bool finish = true;
	} state;
	const auto builder = [](void* user, NautilusStringRef*) -> NautilusModuleRef {
		const auto& self = *static_cast<State*>(user);
		if (self.name == nullptr) {
			// no text in `error`: the last error of the thread is the reason
			(void) nautilus_module_add_function(nullptr, str("f"), NAUTILUS_TYPE_VOID, nullptr, 0,
			                                    NAUTILUS_LINKAGE_EXPORTED);
			return nullptr;
		}
		const auto module = nautilus_module_create();
		const auto f = nautilus_module_add_function(module, str(self.name), NAUTILUS_TYPE_VOID, nullptr, 0,
		                                            NAUTILUS_LINKAGE_EXPORTED);
		if (self.finish) {
			nautilus_function_finish(f);
		}
		return module;
	};
	NautilusSpecializationSettings settings;
	nautilus_specialization_settings_init(&settings);
	settings.automatic = false;
	const auto specialized = nautilus_specialized_create(engine.get(), builder, &state, &settings, nullptr);
	INFO(lastError());
	REQUIRE(specialized != nullptr);

	state.name = "g";
	CHECK(nautilus_specialized_specialize(specialized) == NAUTILUS_ERROR_INVALID_STATE);
	CHECK(lastError().find("same exported functions") != std::string::npos);
	state.name = nullptr;
	CHECK(nautilus_specialized_specialize(specialized) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	state = {"f", /*finish=*/false};
	CHECK(nautilus_specialized_specialize(specialized) != NAUTILUS_OK);
	CHECK(lastError().find("f") != std::string::npos);

	state = {};
	CHECK(nautilus_specialized_specialize(specialized) == NAUTILUS_OK);
	CHECK(nautilus_specialized_specializations(specialized) == 1);
	nautilus_specialized_dispose(specialized);
}

} // namespace nautilus::capi::test
