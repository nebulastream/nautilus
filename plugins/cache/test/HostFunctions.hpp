// Names for the functions of the test executable where `engine.pointers.buildId` finds none: it needs an ELF object.
#pragma once

#include "nautilus/Engine.hpp"
#include <charconv>
#include <cstdint>
#include <dlfcn.h>
#include <optional>
#include <string>
#include <string_view>

namespace nautilus::testing {

/// Lets the modules of @p engine that call functions of this executable be stored, on every platform. A name is the
/// distance to the start of the executable, so it holds in every process that runs it.
inline void nameHostFunctions(engine::NautilusEngine& engine) {
#if !defined(__linux__)
	constexpr static std::string_view PREFIX = "test+";
	const auto startOf = [](const void* address) -> const char* {
		Dl_info info {};
		return ::dladdr(address, &info) != 0 ? static_cast<const char*>(info.dli_fbase) : nullptr;
	};
	static const char* const start = startOf(reinterpret_cast<const void*>(&nameHostFunctions));
	engine.setSymbolNamer([startOf](const void* address) -> std::optional<std::string> {
		if (startOf(address) != start) {
			return std::nullopt;
		}
		return std::string(PREFIX) + std::to_string(static_cast<const char*>(address) - start);
	});
	engine.setSymbolResolver([](std::string_view name) -> void* {
		uintptr_t offset = 0;
		if (!name.starts_with(PREFIX) ||
		    std::from_chars(name.data() + PREFIX.size(), name.data() + name.size(), offset).ec != std::errc {}) {
			return nullptr;
		}
		return const_cast<char*>(start) + offset;
	});
#else
	(void) engine;
#endif
}

} // namespace nautilus::testing
