#include "nautilus/aot/Emit.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include <algorithm>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <unordered_map>
#if defined(__APPLE__)
#include <dlfcn.h>
#endif
#if defined(__GLIBC__)
#include <cstring>
#include <dlfcn.h>
#include <elf.h>
#include <link.h>
#endif

namespace nautilus::aot {

#if defined(__GLIBC__)

namespace {

using Names = std::unordered_map<const void*, std::string>;

/// The number of entries of the dynamic symbol table, which only the hash table tells.
size_t symbolCount(const ElfW(Word) * gnuHash, const ElfW(Word) * sysvHash) {
	if (sysvHash != nullptr) {
		return sysvHash[1];
	}
	if (gnuHash == nullptr) {
		return 0;
	}
	const auto bucketCount = gnuHash[0], firstHashed = gnuHash[1], filterWords = gnuHash[2];
	const auto* buckets = gnuHash + 4 + filterWords * (sizeof(ElfW(Addr)) / sizeof(ElfW(Word)));
	const auto* chains = buckets + bucketCount;
	size_t last = 0;
	for (size_t b = 0; b < bucketCount; ++b) {
		last = std::max<size_t>(last, buckets[b]);
	}
	if (last < firstHashed) {
		return firstHashed;
	}
	while ((chains[last - firstHashed] & 1) == 0) {
		++last;
	}
	return last + 1;
}

/// Shorter names for functions that have a standard one, which other C libraries may lack. LLVM also gives calls of
/// `bcmp` another meaning than those of `memcmp`.
bool obsolete(std::string_view name) {
	constexpr std::string_view names[] = {"bcmp", "cfree", "drem", "dremf", "gamma", "gammaf", "index", "rindex"};
	return std::ranges::find(names, name) != std::end(names);
}

/// The functions of the object at `map` that `dladdr` does not know by the name a linker uses. For a GNU indirect
/// function, which glibc makes of much of libm and of the string functions, the address in the process is that of the
/// implementation for this CPU, which has no name. And one address can have several names, not all of them for linking.
Names namesOf(const link_map& map) {
	const char* strings = nullptr;
	const ElfW(Sym)* symbols = nullptr;
	const ElfW(Word)* gnuHash = nullptr;
	const ElfW(Word)* sysvHash = nullptr;
	for (const auto* entry = map.l_ld; entry->d_tag != DT_NULL; ++entry) {
		const auto address = entry->d_un.d_ptr;
		switch (entry->d_tag) {
		case DT_STRTAB:
			strings = reinterpret_cast<const char*>(address);
			break;
		case DT_SYMTAB:
			symbols = reinterpret_cast<const ElfW(Sym)*>(address);
			break;
		case DT_GNU_HASH:
			gnuHash = reinterpret_cast<const ElfW(Word)*>(address);
			break;
		case DT_HASH:
			sysvHash = reinterpret_cast<const ElfW(Word)*>(address);
			break;
		default:
			break;
		}
	}
	Names names;
	// (the dynamic section of the vDSO is not relocated)
	if (strings == nullptr || symbols == nullptr || reinterpret_cast<ElfW(Addr)>(symbols) < map.l_addr) {
		return names;
	}
	const auto count = symbolCount(gnuHash, sysvHash);
	for (size_t i = 0; i < count; ++i) {
		const auto& symbol = symbols[i];
		const auto type = ELF64_ST_TYPE(symbol.st_info);
		const auto binding = ELF64_ST_BIND(symbol.st_info);
		if (symbol.st_shndx == SHN_UNDEF || (type != STT_FUNC && type != STT_GNU_IFUNC) ||
		    (binding != STB_GLOBAL && binding != STB_WEAK)) {
			continue;
		}
		const std::string name = strings + symbol.st_name;
		if (name.starts_with("__") || obsolete(name)) {
			continue; // an internal name of the library, or one that is only there for old programs
		}
		// what the linker binds the name to
		const void* address = dlsym(RTLD_DEFAULT, name.c_str());
		if (address == nullptr) {
			continue;
		}
		auto [it, added] = names.try_emplace(address, name);
		if (!added && std::make_pair(name.size(), name) < std::make_pair(it->second.size(), it->second)) {
			it->second = name; // `expm1` and not `expm1f64`
		}
	}
	return names;
}

/// The name for `address` in the dynamic symbols of the object that has it.
std::optional<std::string> nameInObject(const void* address) {
	Dl_info info;
	link_map* map = nullptr;
	if (dladdr1(address, &info, reinterpret_cast<void**>(&map), RTLD_DL_LINKMAP) == 0 || map == nullptr) {
		return std::nullopt;
	}
	static std::mutex mutex;
	static std::map<std::pair<std::string, ElfW(Addr)>, Names> known;
	const std::lock_guard lock(mutex);
	const auto [it, added] = known.try_emplace({map->l_name, map->l_addr});
	if (added) {
		it->second = namesOf(*map);
	}
	const auto name = it->second.find(address);
	return name == it->second.end() ? std::nullopt : std::optional(name->second);
}

} // namespace

#else

namespace {

std::optional<std::string> nameInObject(const void*) {
	return std::nullopt;
}

} // namespace

#endif

namespace {

/// The link name that a plugin registered for its function at `address`, such as `sinf` for the overload
/// `std::sin(float)`: that one is inline, so that no library defines it.
std::optional<std::string> registeredName(const void* address) {
	const auto& registry = ext::ExtensionRegistry::instance();
	const auto id = registry.findIntrinsicByFallback(address);
	if (!id || registry.intrinsic(*id)->linkName.empty()) {
		return std::nullopt;
	}
	return registry.intrinsic(*id)->linkName;
}

} // namespace

SymbolNamer linkSymbolNamer() {
	return [direct = dlSymbolNamer()](const void* address) -> std::optional<std::string> {
		if (auto name = registeredName(address)) {
			return name;
		}
		// before `dladdr`, which takes any of the names of an address: `__libc_free` for `free`
		if (auto name = nameInObject(address)) {
			return name;
		}
		auto name = direct(address);
#if defined(__APPLE__)
		// the implementation of a function of the C library in another library of the system: `_platform_strlen`
		constexpr std::string_view internal = "_platform_";
		if (name && name->starts_with(internal)) {
			auto standard = name->substr(internal.size());
			if (::dlsym(RTLD_DEFAULT, standard.c_str()) == address) {
				return standard;
			}
		}
#endif
		return name;
	};
}

} // namespace nautilus::aot
