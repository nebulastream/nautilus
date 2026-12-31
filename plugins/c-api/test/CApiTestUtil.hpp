#pragma once

#include "ExecutionTest.hpp"
#include "nautilus/c/engine.h"
#include "nautilus/config.hpp"
#include <catch2/catch_test_macros.hpp>
#include <memory>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace nautilus::capi::test {

template <auto Dispose>
struct Disposer {
	template <typename T>
	void operator()(T* handle) const {
		Dispose(handle);
	}
};
using Options = std::unique_ptr<std::remove_pointer_t<NautilusOptionsRef>, Disposer<nautilus_options_dispose>>;
using Module = std::unique_ptr<std::remove_pointer_t<NautilusModuleRef>, Disposer<nautilus_module_dispose>>;
using Engine = std::unique_ptr<std::remove_pointer_t<NautilusEngineRef>, Disposer<nautilus_engine_dispose>>;
using Executable = std::unique_ptr<std::remove_pointer_t<NautilusExecutableRef>, Disposer<nautilus_executable_dispose>>;

inline NautilusStringRef str(const char* text) {
	return nautilus_string_ref(text);
}

inline std::string lastError() {
	const auto message = nautilus_last_error_message();
	return {message.data, message.length};
}

/// Options that set the string option @p name.
inline Options withOption(const char* name, const char* value) {
	Options options(nautilus_options_create());
	if (std::string_view(value) == "wasm") {
		return options; // the only backend of the build for WebAssembly: not a value of engine.backend
	}
	REQUIRE(nautilus_options_set_string(options.get(), str(name), str(value)) == NAUTILUS_OK);
	return options;
}

/// The scalars that nautilus/c/engine.h has no function for.
inline NautilusScalar u64(uint64_t value) {
	NautilusScalar scalar {};
	scalar.type = NAUTILUS_TYPE_U64;
	scalar.as.u64 = value;
	return scalar;
}
inline NautilusScalar u8(uint8_t value) {
	NautilusScalar scalar {};
	scalar.type = NAUTILUS_TYPE_U8;
	scalar.as.u8 = value;
	return scalar;
}
inline NautilusScalar f32(float value) {
	NautilusScalar scalar {};
	scalar.type = NAUTILUS_TYPE_F32;
	scalar.as.f32 = value;
	return scalar;
}
inline NautilusScalar boolean(bool value) {
	NautilusScalar scalar {};
	scalar.type = NAUTILUS_TYPE_BOOL;
	scalar.as.b = value;
	return scalar;
}

/// The backends of this build that compile modules of the C API.
inline std::vector<const char*> backends() {
	static const auto names = nautilus::testing::availableBackends({"asmjit", "tbc", "cpp", "mlir", "wasm"});
	std::vector<const char*> result;
	for (const auto& name : names) {
		result.push_back(name.c_str());
	}
	return result;
}

inline NautilusFunctionRef addFunction(const Module& module, const char* name, NautilusType result,
                                       const std::vector<NautilusType>& parameters,
                                       NautilusLinkage linkage = NAUTILUS_LINKAGE_EXPORTED) {
	return nautilus_module_add_function(module.get(), str(name), result, parameters.data(), parameters.size(), linkage);
}

} // namespace nautilus::capi::test
