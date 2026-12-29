#include "CApiTestUtil.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/ModuleImage.hpp"
#include "nautilus/c/image.h"
#include <algorithm>
#include <cstring>

/// Saving, inspecting and loading modules through the C API.
namespace nautilus::capi::test {

namespace {

constexpr auto I64 = NAUTILUS_TYPE_I64;

int64_t twice(int64_t x) {
	return 2 * x;
}
const auto TWICE = reinterpret_cast<NautilusFunctionPointer>(&twice);

NautilusStringRef nameTwice(void*, const void* address) {
	return str(address == nautilus_function_address(TWICE) ? "twice" : "");
}
void* findTwice(void*, NautilusStringRef name) {
	return std::string(name.data, name.length) == "twice" ? nautilus_function_address(TWICE) : nullptr;
}

/// `scale`: u64 (u64 x, u8 y) { return twice(x) / factor + y; }, where `factor` is a runtime binding, and `add$call`,
/// whose name an adapter would like to have, next to `add`.
Module buildModule() {
	Module module(nautilus_module_create());
	const auto f = addFunction(module, "scale", NAUTILUS_TYPE_U64, {NAUTILUS_TYPE_U64, NAUTILUS_TYPE_U8});
	const auto x = nautilus_build_param(f, 0);
	const auto doubled = nautilus_build_call_native(f, TWICE, NAUTILUS_TYPE_U64, &x, 1);
	const auto factor = nautilus_build_load(f, NAUTILUS_TYPE_U64, nautilus_build_binding(f, str("factor"), 8, 8));
	const auto quotient = nautilus_build_binary(f, NAUTILUS_OP_DIV, doubled, factor);
	const auto y = nautilus_build_cast(f, nautilus_build_param(f, 1), NAUTILUS_TYPE_U64);
	nautilus_build_return(f, nautilus_build_binary(f, NAUTILUS_OP_ADD, quotient, y));
	REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
	const auto add = addFunction(module, "add", I64, {I64});
	nautilus_build_return(add, nautilus_build_binary(add, NAUTILUS_OP_ADD, nautilus_build_param(add, 0),
	                                                 nautilus_build_int(add, I64, 1)));
	REQUIRE(nautilus_function_finish(add) == NAUTILUS_OK);
	const auto taken = addFunction(module, "add$call", I64, {});
	nautilus_build_return(taken, nautilus_build_int(taken, I64, 42));
	REQUIRE(nautilus_function_finish(taken) == NAUTILUS_OK);
	return module;
}

std::vector<uint8_t> save(const Executable& executable, NautilusSymbolNamer namer = nullptr) {
	NautilusBytes bytes {};
	const auto status = nautilus_executable_save(executable.get(), namer, nullptr, &bytes);
	INFO(lastError());
	REQUIRE(status == NAUTILUS_OK);
	const std::vector<uint8_t> image(bytes.data, bytes.data + bytes.length);
	nautilus_bytes_dispose(bytes);
	return image;
}

NautilusStatus call(const Executable& executable, const char* name, std::vector<NautilusScalar> args,
                    NautilusScalar& result) {
	return nautilus_executable_call(executable.get(), str(name), args.data(), args.size(), &result);
}

void checkFunctions(const Executable& executable, uint64_t& factor) {
	INFO(lastError());
	REQUIRE(executable != nullptr);
	NautilusScalar result;
	factor = 3;
	CHECK(call(executable, "scale", {u64(30), u8(255)}, result) == NAUTILUS_OK);
	CHECK(result.as.u64 == 275);
	factor = 0;
	CHECK(call(executable, "scale", {u64(30), u8(0)}, result) == NAUTILUS_ERROR_EXCEPTION);
	CHECK(call(executable, "add", {nautilus_scalar_i64(-3)}, result) == NAUTILUS_OK);
	CHECK(result.as.i64 == -2);
	CHECK(call(executable, "add$call", {}, result) == NAUTILUS_OK);
	CHECK(result.as.i64 == 42);
}

} // namespace

TEST_CASE("C API: a saved module loads on every backend", "[c-api]") {
	const auto module = buildModule();
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			uint64_t factor = 1;
			const Options options(nautilus_options_create());
			REQUIRE(nautilus_options_set_binding(options.get(), str("factor"), &factor, 8, 8) == NAUTILUS_OK);
			const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
			REQUIRE(nautilus_engine_set_namer(engine.get(), nameTwice, nullptr) == NAUTILUS_OK);
			const Executable original(nautilus_engine_compile(engine.get(), module.get(), options.get()));
			// the engine named the function without having a resolver for the name
			CHECK(original == nullptr);
			CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_LINK_FAILED);
			REQUIRE(nautilus_options_set_resolver(options.get(), findTwice, nullptr) == NAUTILUS_OK);
			const Executable resolved(nautilus_engine_compile(engine.get(), module.get(), options.get()));
			checkFunctions(resolved, factor);

			const auto image = save(resolved);
			for (const auto* other : backends()) {
				const Engine target(nautilus_engine_create(withOption("engine.backend", other).get()));
				const Executable loaded(nautilus_engine_load(target.get(), image.data(), image.size(), options.get()));
				checkFunctions(loaded, factor);
				CHECK(save(loaded) == image);
			}
		}
	}
}

TEST_CASE("C API: what an image needs is checked when it is loaded", "[c-api]") {
	uint64_t factor = 1;
	const Options bound(nautilus_options_create());
	REQUIRE(nautilus_options_set_binding(bound.get(), str("factor"), &factor, 8, 8) == NAUTILUS_OK);
	const auto module = buildModule();
	const Engine engine(nautilus_engine_create(nullptr));
	const Executable original(nautilus_engine_compile(engine.get(), module.get(), bound.get()));
	REQUIRE(original != nullptr);

	const auto inspect = [](const std::vector<uint8_t>& image) {
		return std::unique_ptr<NautilusOpaqueImageInfo, void (*)(NautilusImageInfoRef)>(
		    nautilus_image_inspect(image.data(), image.size()), nautilus_image_info_dispose);
	};
	// an address without a name: this process only
	const auto local = save(original);
	REQUIRE(inspect(local) != nullptr);
	CHECK_FALSE(nautilus_image_info_is_portable(inspect(local).get()));
	checkFunctions(Executable(nautilus_engine_load(engine.get(), local.data(), local.size(), bound.get())), factor);

	const auto image = save(original, nameTwice);
	const auto info = inspect(image);
	REQUIRE(info != nullptr);
	CHECK(nautilus_image_info_is_portable(info.get()));
	CHECK(nautilus_image_info_module_name(info.get()).length == 0);
	REQUIRE(nautilus_image_info_function_count(info.get()) == 3); // no adapters
	std::vector<std::string> names;
	for (size_t i = 0; i < 3; ++i) {
		const auto name = nautilus_image_info_function_name(info.get(), i);
		names.emplace_back(name.data, name.length);
		if (names.back() == "scale") {
			CHECK(nautilus_image_info_function_result(info.get(), i) == I64); // not known to be unsigned
			REQUIRE(nautilus_image_info_function_param_count(info.get(), i) == 2);
			CHECK(nautilus_image_info_function_param(info.get(), i, 0) == I64);
			CHECK(nautilus_image_info_function_param(info.get(), i, 1) == NAUTILUS_TYPE_U8);
			CHECK(nautilus_image_info_function_param(info.get(), i, 2) == NAUTILUS_TYPE_VOID);
		}
	}
	std::sort(names.begin(), names.end());
	CHECK(names == std::vector<std::string> {"add", "add$call", "scale"});
	CHECK(nautilus_image_info_function_name(info.get(), 3).length == 0);
	REQUIRE(nautilus_image_info_binding_count(info.get()) == 1);
	uint32_t size = 0, align = 0;
	const auto binding = nautilus_image_info_binding(info.get(), 0, &size, &align);
	CHECK(std::string(binding.data, binding.length) == "factor");
	CHECK(size == 8);
	CHECK(align == 8);
	NautilusString text {};
	REQUIRE(nautilus_image_info_print(info.get(), &text) == NAUTILUS_OK);
	CHECK(std::strstr(text.data, "factor") != nullptr);
	nautilus_string_dispose(text);

	const auto loadError = [&](const void* data, size_t length, NautilusOptionsRef options) {
		CHECK(nautilus_engine_load(engine.get(), data, length, options) == nullptr);
		return nautilus_last_error_code();
	};
	CHECK(loadError(image.data(), image.size(), bound.get()) == NAUTILUS_ERROR_LINK_FAILED); // no resolver
	CHECK(lastError().find("twice") != std::string::npos);
	const Options resolving(nautilus_options_create());
	REQUIRE(nautilus_options_set_resolver(resolving.get(), findTwice, nullptr) == NAUTILUS_OK);
	CHECK(loadError(image.data(), image.size(), resolving.get()) == NAUTILUS_ERROR_LINK_FAILED); // no binding
	CHECK(lastError().find("factor") != std::string::npos);
	CHECK(loadError(image.data(), image.size() / 2, bound.get()) == NAUTILUS_ERROR_INVALID_IMAGE);
	CHECK(loadError("text", 4, bound.get()) == NAUTILUS_ERROR_INVALID_IMAGE);
	CHECK(loadError(nullptr, 0, bound.get()) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_image_inspect("text", 4) == nullptr);
	CHECK(nautilus_last_error_code() == NAUTILUS_ERROR_INVALID_IMAGE);
	NautilusBytes bytes {};
	CHECK(nautilus_executable_save(nullptr, nullptr, nullptr, &bytes) == NAUTILUS_ERROR_INVALID_ARGUMENT);
	CHECK(nautilus_executable_save(original.get(), nullptr, nullptr, nullptr) == NAUTILUS_ERROR_INVALID_ARGUMENT);
}

TEST_CASE("C API: an image contains the functions of other modules", "[c-api]") {
	const Engine engine(nautilus_engine_create(nullptr));
	std::vector<uint8_t> image;
	{
		const Module library(nautilus_module_create());
		REQUIRE(nautilus_module_set_name(library.get(), str("library")) == NAUTILUS_OK);
		const auto divide = addFunction(library, "divide", I64, {I64});
		nautilus_build_return(divide,
		                      nautilus_build_binary(divide, NAUTILUS_OP_DIV, nautilus_build_int(divide, I64, 60),
		                                            nautilus_build_param(divide, 0)));
		REQUIRE(nautilus_function_finish(divide) == NAUTILUS_OK);
		const Executable exporter(nautilus_engine_compile(engine.get(), library.get(), nullptr));
		REQUIRE(exporter != nullptr);
		const Module user(nautilus_module_create());
		const auto f = addFunction(user, "f", I64, {I64});
		const auto x = nautilus_build_param(f, 0);
		nautilus_build_return(
		    f, nautilus_build_call_imported(f, str("library"), str("divide"), NAUTILUS_IMPORT_MAY_THROW, I64, &x, 1));
		REQUIRE(nautilus_function_finish(f) == NAUTILUS_OK);
		const Executable importer(nautilus_engine_compile(engine.get(), user.get(), nullptr));
		INFO(lastError());
		REQUIRE(importer != nullptr);
		image = save(importer);
	}
	const Engine other(nautilus_engine_create(nullptr));
	const Executable loaded(nautilus_engine_load(other.get(), image.data(), image.size(), nullptr));
	INFO(lastError());
	REQUIRE(loaded != nullptr);
	NautilusScalar result;
	CHECK(call(loaded, "f", {nautilus_scalar_i64(5)}, result) == NAUTILUS_OK);
	CHECK(result.as.i64 == 12);
	CHECK(call(loaded, "f", {nautilus_scalar_i64(0)}, result) == NAUTILUS_ERROR_EXCEPTION);
}

#ifdef ENABLE_TRACING
#ifndef __EMSCRIPTEN__ // which cannot trace the C++ function
TEST_CASE("C API: an image that the C++ API saved can be called", "[c-api]") {
	engine::NautilusEngine cpp;
	auto module = cpp.createModule();
	module.registerFunction<val<int64_t>(val<int64_t>, val<float>, val<bool>)>(
	    "mix", [](val<int64_t> a, val<float> b, val<bool> c) -> val<int64_t> {
		    if (c) {
			    return a + static_cast<val<int64_t>>(b);
		    }
		    return a;
	    });
	module.registerFunction<void(val<int32_t*>)>("clear", [](val<int32_t*> p) { *p = 0; });
	const auto image = saveModule(module.compile());
	for (const auto* backend : backends()) {
		DYNAMIC_SECTION(backend) {
			const Engine engine(nautilus_engine_create(withOption("engine.backend", backend).get()));
			const Executable loaded(nautilus_engine_load(engine.get(), image.data(), image.size(), nullptr));
			INFO(lastError());
			REQUIRE(loaded != nullptr);
			NautilusScalar result;
			CHECK(call(loaded, "mix", {nautilus_scalar_i64(4), f32(2.5f), boolean(true)}, result) == NAUTILUS_OK);
			CHECK(result.as.i64 == 6);
			int32_t value = 5;
			CHECK(call(loaded, "clear", {nautilus_scalar_ptr(&value)}, result) == NAUTILUS_OK);
			CHECK(value == 0);
			CHECK(save(loaded) == image); // without the adapters that calling it needs
		}
	}
}
#endif
#endif

} // namespace nautilus::capi::test
