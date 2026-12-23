#include "CApiPrograms.h"
#include "CApiTestUtil.hpp"
#include <atomic>
#include <catch2/generators/catch_generators_range.hpp>
#include <cstring>
#include <thread>

/// Compiling and running modules of the C API.
namespace nautilus::capi::test {

namespace {

/// `name`: i64 (i64 a, i64 b) { return a / b; }
NautilusFunctionRef addDivision(const Module& module, const char* name) {
	const auto f = addFunction(module, name, NAUTILUS_TYPE_I64, {NAUTILUS_TYPE_I64, NAUTILUS_TYPE_I64});
	nautilus_build_return(
	    f, nautilus_build_binary(f, NAUTILUS_OP_DIV, nautilus_build_param(f, 0), nautilus_build_param(f, 1)));
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	return f;
}

/// `name`: i64 (i64 a) { return a + delta; }
void addAddition(const Module& module, const char* name, int64_t delta) {
	const auto f = addFunction(module, name, NAUTILUS_TYPE_I64, {NAUTILUS_TYPE_I64});
	nautilus_build_return(f, nautilus_build_binary(f, NAUTILUS_OP_ADD, nautilus_build_param(f, 0),
	                                               nautilus_build_int(f, NAUTILUS_TYPE_I64, delta)));
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
}

int64_t callI64(const Executable& executable, const char* name, std::vector<int64_t> values) {
	std::vector<NautilusScalar> args;
	for (auto value : values) {
		args.push_back(nautilus_scalar_i64(value));
	}
	NautilusScalar result;
	const auto status = nautilus_executable_call(executable.get(), str(name), args.data(), args.size(), &result);
	INFO(lastError());
	REQUIRE(status == NAUTILUS_OK);
	REQUIRE(result.type == NAUTILUS_TYPE_I64);
	return result.as.i64;
}

} // namespace

TEST_CASE("C API: programs behave like their C references", "[c-api]") {
	SECTION("on the default engine") {
		CHECK(c_api_check_programs(nullptr) == 0);
	}
	for (const auto* backend : backends()) {
		SECTION(backend) {
			const auto options = withOption("engine.backend", backend);
			REQUIRE(nautilus_options_set_bool(options.get(), str("ir.verifyAfterEachPass"), true) == NAUTILUS_OK);
			CHECK(c_api_check_programs(options.get()) == 0);
		}
	}
#if defined(ENABLE_TBC_BACKEND) && defined(ENABLE_C_BACKEND)
	SECTION("while a second tier replaces the first") {
		const auto options = withOption("engine.tier0.backend", "tbc");
		REQUIRE(nautilus_options_set_string(options.get(), str("engine.tier1.backend"), str("cpp")) == NAUTILUS_OK);
		CHECK(c_api_check_programs(options.get()) == 0);
	}
	SECTION("on an interpreter tier, which waits for the compiled one") {
		const auto options = withOption("engine.tier0.backend", "interpreter");
		REQUIRE(nautilus_options_set_string(options.get(), str("engine.tier1.backend"), str("tbc")) == NAUTILUS_OK);
		CHECK(c_api_check_programs(options.get()) == 0);
	}
#endif
}

TEST_CASE("C API: every type crosses a dynamic call and a raw one", "[c-api]") {
	const auto* backend = GENERATE(from_range(backends()));
	CAPTURE(backend);
	const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
	REQUIRE(engine != nullptr);
	CHECK(std::string(nautilus_engine_backend_name(engine.get()).data) == backend);

	const Module module(nautilus_module_create());
	for (NautilusType type = NAUTILUS_TYPE_BOOL; type <= NAUTILUS_TYPE_PTR; ++type) {
		const auto f = addFunction(module, ("id" + std::to_string(type)).c_str(), type, {NAUTILUS_TYPE_F32, type});
		nautilus_build_return(f, nautilus_build_param(f, 1));
		REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	}
	const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
	INFO(lastError());
	REQUIRE(executable != nullptr);
	for (NautilusType type = NAUTILUS_TYPE_BOOL; type <= NAUTILUS_TYPE_PTR; ++type) {
		CAPTURE(type);
		NautilusScalar args[2] = {};
		args[0].type = NAUTILUS_TYPE_F32;
		args[1].type = type;
		if (type == NAUTILUS_TYPE_BOOL) {
			args[1].as.b = true;
		} else if (type == NAUTILUS_TYPE_F32) {
			args[1].as.f32 = -1.5f;
		} else if (type == NAUTILUS_TYPE_F64) {
			args[1].as.f64 = 1e300;
		} else {
			static const size_t sizes[] = {0, 1, 1, 2, 4, 8, 1, 2, 4, 8, 4, 8, 8};
			const uint64_t bits = 0xF1E2D3C4B5A69788ull; // the sign bit of every width is set
			std::memcpy(&args[1].as, &bits, sizes[type]);
		}
		NautilusScalar result;
		std::memset(&result, 0xFF, sizeof(result));
		REQUIRE(nautilus_executable_call(executable.get(), str(("id" + std::to_string(type)).c_str()), args, 2,
		                                 &result) == NAUTILUS_OK);
		CHECK(result.type == type);
		CHECK(std::memcmp(&result.as, &args[1].as, sizeof(result.as)) == 0);
	}
	NautilusFunctionPointer raw = nullptr;
	REQUIRE(nautilus_executable_function_pointer(executable.get(), str("id2"), &raw) == NAUTILUS_OK);
	CHECK(reinterpret_cast<int8_t (*)(float, int8_t)>(raw)(0, -7) == -7);
	REQUIRE(nautilus_executable_function_pointer(executable.get(), str("id11"), &raw) == NAUTILUS_OK);
	CHECK(reinterpret_cast<double (*)(float, double)>(raw)(0, 2.25) == 2.25);
}

TEST_CASE("C API: a call that throws reports the exception", "[c-api]") {
	const auto* backend = GENERATE(from_range(backends()));
	CAPTURE(backend);
	const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
	const Module module(nautilus_module_create());
	const auto divide = addDivision(module, "divide");
	// it throws through a caller
	const auto f = addFunction(module, "caller", NAUTILUS_TYPE_I64, {NAUTILUS_TYPE_I64});
	const NautilusValue args[] = {nautilus_build_int(f, NAUTILUS_TYPE_I64, 100), nautilus_build_param(f, 0)};
	nautilus_build_return(f, nautilus_build_call(f, divide, args, 2));
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	addAddition(module, "add", 1);

	const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
	INFO(lastError());
	REQUIRE(executable != nullptr);
	CHECK(callI64(executable, "divide", {42, -5}) == -8);
	CHECK(callI64(executable, "caller", {7}) == 14);

	NautilusScalar result = nautilus_scalar_i64(77);
	const auto zero = nautilus_scalar_i64(0);
	CHECK(nautilus_executable_call(executable.get(), str("caller"), &zero, 1, &result) == NAUTILUS_ERROR_EXCEPTION);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_EXCEPTION);
	CHECK_FALSE(lastError().empty());
	CHECK(result.as.i64 == 77); // left alone
	const NautilusScalar overflow[] = {nautilus_scalar_i64(INT64_MIN), nautilus_scalar_i64(-1)};
	CHECK(nautilus_executable_call(executable.get(), str("divide"), overflow, 2, nullptr) == NAUTILUS_ERROR_EXCEPTION);
	// the executable is usable after an exception
	CHECK(callI64(executable, "caller", {5}) == 20);

	// no raw pointer to a function that may throw, directly or through a call
	NautilusFunctionPointer raw = nullptr;
	CHECK(nautilus_executable_function_pointer(executable.get(), str("divide"), &raw) == NAUTILUS_ERROR_MAY_THROW);
	CHECK(nautilus_executable_function_pointer(executable.get(), str("caller"), &raw) == NAUTILUS_ERROR_MAY_THROW);
	CHECK(raw == nullptr);
	CHECK(nautilus_executable_function_pointer(executable.get(), str("add"), &raw) == NAUTILUS_OK);
}

TEST_CASE("C API: calls are checked against the signature", "[c-api]") {
	const Engine engine(nautilus_engine_create(nullptr));
	const Module module(nautilus_module_create());
	addAddition(module, "add", 1);
	const auto hidden = addFunction(module, "hidden", NAUTILUS_TYPE_VOID, {}, NAUTILUS_LINKAGE_INTERNAL);
	REQUIRE(nautilus_function_finish(hidden) == NAUTILUS_OK);
	// the name of the adapter of `add` is taken
	const auto taken = addFunction(module, "add$call", NAUTILUS_TYPE_VOID, {});
	REQUIRE(nautilus_function_finish(taken) == NAUTILUS_OK);
	const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
	REQUIRE(executable != nullptr);

	const auto arg = nautilus_scalar_i64(41);
	const auto wrong = nautilus_scalar_i32(41);
	NautilusScalar result;
	const auto call = [&](const char* name, const NautilusScalar* args, size_t count) {
		return nautilus_executable_call(executable.get(), str(name), args, count, &result);
	};
	CHECK(call("add", &arg, 1) == NAUTILUS_OK);
	CHECK(result.as.i64 == 42);
	CHECK(call("add$call", nullptr, 0) == NAUTILUS_OK);
	CHECK(result.type == NAUTILUS_TYPE_VOID);
	CHECK(call("add", &wrong, 1) == NAUTILUS_ERROR_TYPE_MISMATCH);
	CHECK(call("add", &arg, 0) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(call("add", nullptr, 1) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(call("hidden", nullptr, 0) == NAUTILUS_ERROR_NOT_FOUND);
	CHECK(call("nothing", nullptr, 0) == NAUTILUS_ERROR_NOT_FOUND);
	NautilusFunctionPointer raw = nullptr;
	CHECK(nautilus_executable_function_pointer(executable.get(), str("hidden"), &raw) == NAUTILUS_ERROR_NOT_FOUND);
	CHECK(nautilus_executable_function_pointer(executable.get(), str("add"), nullptr) ==
	      NAUTILUS_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("C API: engines reject what they cannot do", "[c-api]") {
	CHECK(nautilus_engine_create(withOption("engine.backend", "nothing").get()) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_UNAVAILABLE);
	CHECK(nautilus_engine_create(withOption("engine.tier1.backend", "nothing").get()) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
	const Options interpreted(nautilus_options_create());
	REQUIRE(nautilus_options_set_bool(interpreted.get(), str("engine.Compilation"), false) == NAUTILUS_OK);
	CHECK(nautilus_engine_create(interpreted.get()) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);

	const Engine engine(nautilus_engine_create(nullptr));
	const Module module(nautilus_module_create());
	CHECK(nautilus_engine_compile(nullptr, module.get(), nullptr) == nullptr);
	CHECK(nautilus_engine_compile(engine.get(), nullptr, nullptr) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_engine_compile(engine.get(), module.get(), nullptr) == nullptr); // empty
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_STATE);
	const auto f = addFunction(module, "f", NAUTILUS_TYPE_VOID, {});
	CHECK(nautilus_engine_compile(engine.get(), module.get(), nullptr) == nullptr); // not finished
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_STATE);
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	const Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
	CHECK(executable != nullptr);
}

TEST_CASE("C API: a module compiles again, on other engines and on several threads", "[c-api]") {
	const Module module(nautilus_module_create());
	addAddition(module, "add", 3);
	std::vector<Executable> executables;
	for (const auto* backend : backends()) {
		const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
		executables.emplace_back(nautilus_engine_compile(engine.get(), module.get(), nullptr));
		executables.emplace_back(
		    nautilus_engine_compile(engine.get(), module.get(), withOption("tbc.dispatch", "switch").get()));
	}
	for (const auto& executable : executables) {
		REQUIRE(executable != nullptr);
		CHECK(callI64(executable, "add", {4}) == 7);
	}

	// one engine, a module per thread; the executables are called from all of them
	const Engine engine(nautilus_engine_create(nullptr));
	std::atomic<int> failures {0};
	std::vector<std::thread> threads;
	for (int t = 0; t < 4; ++t) {
		threads.emplace_back([&, t] {
			for (int i = 0; i < 10; ++i) {
				const Module own(nautilus_module_create());
				const auto f = addFunction(own, "f", NAUTILUS_TYPE_I64, {NAUTILUS_TYPE_I64});
				nautilus_build_return(f, nautilus_build_binary(f, NAUTILUS_OP_MUL, nautilus_build_param(f, 0),
				                                               nautilus_build_int(f, NAUTILUS_TYPE_I64, t)));
				const auto finished = nautilus_function_finish(f);
				const Executable executable(nautilus_engine_compile(engine.get(), own.get(), nullptr));
				const auto arg = nautilus_scalar_i64(i);
				NautilusScalar result = nautilus_scalar_i64(-1), shared = nautilus_scalar_i64(-1);
				if (finished != NAUTILUS_OK || executable == nullptr ||
				    nautilus_executable_call(executable.get(), str("f"), &arg, 1, &result) != NAUTILUS_OK ||
				    result.as.i64 != t * i ||
				    nautilus_executable_call(executables.front().get(), str("add"), &arg, 1, &shared) != NAUTILUS_OK ||
				    shared.as.i64 != i + 3) {
					++failures;
				}
			}
		});
	}
	for (auto& thread : threads) {
		thread.join();
	}
	CHECK(failures == 0);
}

} // namespace nautilus::capi::test
