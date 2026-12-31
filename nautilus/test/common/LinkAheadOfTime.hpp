#pragma once

#include "nautilus/Engine.hpp"
#include "nautilus/aot/Emit.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/rt/runtime.h"
#include <atomic>
#include <charconv>
#include <cstdint>
#include <cstdlib>
#include <dlfcn.h>
#include <filesystem>
#include <memory>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <unistd.h>

/// Runs a module that was compiled ahead of time in the process that compiled it: for the program tests and the fuzzer,
/// which does not have Catch2. Needs the definition NAUTILUS_TEST_C_COMPILER, and a linker that knows `--defsym`.
namespace nautilus::testing {

/// The names of `nameEveryAddress`: this and the address in hexadecimal.
inline constexpr std::string_view ADDRESS_NAME = "nautilus_test_at_";

inline void* addressOfName(std::string_view name) {
	if (!name.starts_with(ADDRESS_NAME)) {
		return nullptr;
	}
	name.remove_prefix(ADDRESS_NAME.size());
	uintptr_t address = 0;
	std::from_chars(name.data(), name.data() + name.size(), address, 16);
	return reinterpret_cast<void*>(address);
}

/// Gives every native address that a module of @p engine uses a name, so that all can be compiled ahead of time.
inline void nameEveryAddress(engine::NautilusEngine& engine) {
	engine.setSymbolNamer([](const void* address) -> std::optional<std::string> {
		std::ostringstream name;
		name << ADDRESS_NAME << std::hex << reinterpret_cast<uintptr_t>(address);
		return name.str();
	});
	engine.setSymbolResolver(&addressOfName);
}

/// Where a symbol of an emitted module is in this process; null for those that the linker finds.
inline void* definitionOf(const aot::RequiredSymbol& symbol) {
	if (symbol.provider == aot::RequiredSymbol::Provider::Application) {
		return addressOfName(symbol.name);
	}
	if (symbol.name == "nautilus_rt_throw_arith") {
		return reinterpret_cast<void*>(&nautilus_rt_throw_arith);
	}
	if (symbol.name == "nautilus_rt_abi_1") {
		return const_cast<unsigned char*>(&nautilus_rt_abi_1);
	}
	const auto& registry = ext::ExtensionRegistry::instance();
	for (uint32_t id = 0; id < registry.intrinsicCount(); ++id) {
		if (const auto* intrinsic = registry.intrinsic(id);
		    intrinsic != nullptr && intrinsic->linkName == symbol.name) {
			return intrinsic->fallback;
		}
	}
	return nullptr;
}

/// A module linked into a library of its own, loaded as long as this exists.
class LinkedModule {
public:
	/// Links @p emitted, an object or C++ source, whose addresses `nameEveryAddress` named. Throws if the compiler or
	/// the loader refuses it.
	explicit LinkedModule(const aot::Emitted& emitted) {
		static std::atomic<int> number {0};
		const auto stem = std::filesystem::temp_directory_path() /
		                  ("nautilus-aot-" + std::to_string(::getpid()) + "-" + std::to_string(++number));
		emitted.writeTo(stem);
		const auto file = stem.string() + ".so";
		std::ostringstream command;
		command << NAUTILUS_TEST_C_COMPILER << " -shared -o '" << file << "' ";
		if (emitted.source.empty()) {
			command << "'" << stem.string() << ".o'";
		} else {
			command << "-x c++ -std=c++17 -O1 -fPIC -Wall -Werror";
#ifdef __clang__
			command << " -fno-finite-loops";
#endif
			command << " '" << stem.string() << ".cpp' -lstdc++";
		}
		for (const auto& symbol : emitted.requiredSymbols) {
			if (void* address = definitionOf(symbol)) {
				command << " -Wl,--defsym=" << symbol.name << "=" << address;
			}
		}
		command << " -lm";
		if (std::system(command.str().c_str()) != 0) {
			throw std::runtime_error("failed: " + command.str()); // the files stay, to look at them
		}
		library_ = std::shared_ptr<void>(dlopen(file.c_str(), RTLD_NOW | RTLD_LOCAL), [](void* handle) {
			if (handle != nullptr) {
				dlclose(handle);
			}
		});
		if (library_ == nullptr) {
			throw std::runtime_error(dlerror());
		}
		for (const char* extension : {".so", ".o", ".cpp", ".h"}) {
			std::error_code ignored;
			std::filesystem::remove(stem.string() + extension, ignored);
		}
	}

	/// The function that the header declares as @p symbol.
	[[nodiscard]] void* function(const char* symbol) const {
		void* address = dlsym(library_.get(), symbol);
		if (address == nullptr) {
			throw std::runtime_error(std::string("the library has no function ") + symbol);
		}
		return address;
	}

	[[nodiscard]] const std::shared_ptr<void>& library() const {
		return library_;
	}

private:
	std::shared_ptr<void> library_;
};

} // namespace nautilus::testing
