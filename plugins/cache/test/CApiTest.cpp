#include "CApiTestUtil.hpp"
#include "TemporaryDirectory.hpp"
#include "nautilus/c/builder.h"
#include "nautilus/c/cache.h"
#include <catch2/catch_test_macros.hpp>

namespace nautilus::capi::test {

using testing::TemporaryDirectory;

namespace {

/// int64_t scale(int64_t x) { return x * factor; }
Executable compileScale(const Engine& engine, int64_t factor) {
	const Module module(nautilus_module_create());
	const auto f = addFunction(module, "scale", NAUTILUS_TYPE_I64, {NAUTILUS_TYPE_I64});
	const auto constant = nautilus_build_int(f, NAUTILUS_TYPE_I64, factor);
	nautilus_build_return(f, nautilus_build_binary(f, NAUTILUS_OP_MUL, nautilus_build_param(f, 0), constant));
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
	INFO(lastError());
	REQUIRE(executable != nullptr);
	return executable;
}

int64_t scale(const Executable& executable, int64_t x) {
	const auto argument = nautilus_scalar_i64(x);
	NautilusScalar result {};
	REQUIRE(nautilus_executable_call(executable.get(), str("scale"), &argument, 1, &result) == NAUTILUS_OK);
	return result.as.i64;
}

NautilusCacheCounters countersOf(const Engine& engine) {
	NautilusCacheCounters counters {};
	REQUIRE(nautilus_engine_cache_counters(engine.get(), &counters) == NAUTILUS_OK);
	return counters;
}

} // namespace

TEST_CASE("cache C API: equal modules share their code", "[cache][c-api]") {
	for (const auto* backend : backends()) {
		INFO(backend);
		const Engine engine(nautilus_engine_create_cached(withOption("engine.backend", backend).get()));
		REQUIRE(engine != nullptr);
		auto first = compileScale(engine, 3);
		const auto second = compileScale(engine, 3), other = compileScale(engine, 4);
		CHECK(countersOf(engine).requests == 3);
		CHECK(countersOf(engine).memory_hits == 1);
		first.reset();
		CHECK(nautilus_engine_clear_cache(engine.get()) == NAUTILUS_OK);
		CHECK(scale(second, 5) == 15);
		CHECK(scale(other, 5) == 20);
		CHECK(scale(compileScale(engine, 3), 7) == 21);
		CHECK(countersOf(engine).memory_hits == 1);
	}
}

#ifdef ENABLE_MLIR_BACKEND
TEST_CASE("cache C API: another engine finds the native code in the directory", "[cache][c-api]") {
	const TemporaryDirectory directory;
	for (const uint64_t stored : {1, 0}) {
		const auto options = withOption("engine.backend", "mlir");
		REQUIRE(nautilus_options_set_string(options.get(), str("engine.cache.directory"),
		                                    str(directory.path().c_str())) == NAUTILUS_OK);
		const Engine engine(nautilus_engine_create_cached(options.get()));
		REQUIRE(engine != nullptr);
		CHECK(scale(compileScale(engine, 3), 5) == 15);
		const auto counters = countersOf(engine);
		CHECK(counters.store_failures == 0);
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
		CHECK(counters.payloads_stored == stored);
		CHECK(counters.directory_hits == 1 - stored);
#else
		(void) stored;
#endif
	}
}

#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
TEST_CASE("cache C API: with relink modules that differ in an address share native code", "[cache][c-api]") {
	const auto options = withOption("engine.backend", "mlir");
	REQUIRE(nautilus_options_set_bool(options.get(), str("engine.cache.relink"), true) == NAUTILUS_OK);
	const Engine engine(nautilus_engine_create_cached(options.get()));
	REQUIRE(engine != nullptr);
	// int64_t scale(int64_t x) { return x * *factor; }
	const auto compile = [&](const int64_t* factor) {
		const Module module(nautilus_module_create());
		const auto f = addFunction(module, "scale", NAUTILUS_TYPE_I64, {NAUTILUS_TYPE_I64});
		const auto loaded = nautilus_build_load(f, NAUTILUS_TYPE_I64, nautilus_build_pointer(f, factor));
		nautilus_build_return(f, nautilus_build_binary(f, NAUTILUS_OP_MUL, nautilus_build_param(f, 0), loaded));
		REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
		Executable executable(nautilus_engine_compile(engine.get(), module.get(), nullptr));
		INFO(lastError());
		REQUIRE(executable != nullptr);
		return executable;
	};
	const int64_t three = 3, four = 4;
	const auto first = compile(&three), second = compile(&four);
	CHECK(scale(first, 5) == 15);
	CHECK(scale(second, 5) == 20);
	const auto counters = countersOf(engine);
	CHECK(counters.memory_hits == 0);
	CHECK(counters.payloads_stored == 1);
	CHECK(counters.directory_hits == 1);
	CHECK(counters.payloads_used == 1);
}
#endif
#endif

TEST_CASE("cache C API: mistakes", "[cache][c-api]") {
	const Engine plain(nautilus_engine_create(nullptr));
	NautilusCacheCounters counters {};
	CHECK(nautilus_engine_cache_counters(plain.get(), &counters) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(lastError().find("cache") != std::string::npos);
	CHECK(nautilus_engine_clear_cache(plain.get()) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_engine_clear_cache(nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_engine_create_cached(withOption("engine.backend", "nothing").get()) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
#ifndef ENABLE_MLIR_BACKEND
	CHECK(nautilus_engine_create_cached(withOption("engine.backend", "mlir").get()) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_UNAVAILABLE);
#endif
	// a value of the wrong type
	CHECK(nautilus_engine_create_cached(withOption("engine.cache.memoryEntries", "many").get()) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_ARGUMENT);
}

} // namespace nautilus::capi::test
