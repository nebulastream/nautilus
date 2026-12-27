#include "nautilus/common/ProcessImage.hpp"
#include <cstring>
#include <utility>

#if defined(__linux__)
#include <algorithm>
#include <elf.h>
#include <link.h>
#include <mutex>
#include <vector>
#elif defined(__APPLE__)
#include <algorithm>
#include <mach-o/dyld.h>
#include <mach-o/loader.h>
#include <vector>
#endif
#if defined(__unix__) || defined(__APPLE__)
#include <sys/mman.h>
#include <unistd.h>
#endif

namespace nautilus::process {

#if defined(__linux__)

namespace {

constexpr char HEX[] = "0123456789abcdef";

/// The GNU build id note of the object, as hex; empty if it has none.
std::string buildIdOf(const dl_phdr_info& info) {
	for (int i = 0; i < info.dlpi_phnum; ++i) {
		const auto& header = info.dlpi_phdr[i];
		if (header.p_type != PT_NOTE) {
			continue;
		}
		const auto* cursor = reinterpret_cast<const uint8_t*>(info.dlpi_addr + header.p_vaddr);
		const auto* end = cursor + header.p_memsz;
		while (static_cast<size_t>(end - cursor) >= sizeof(ElfW(Nhdr))) {
			ElfW(Nhdr) note;
			std::memcpy(&note, cursor, sizeof note);
			const auto* name = cursor + sizeof note;
			const size_t nameSize = (note.n_namesz + 3u) & ~3u;
			const size_t descSize = (note.n_descsz + 3u) & ~3u;
			if (static_cast<size_t>(end - name) < nameSize + descSize) {
				break;
			}
			const auto* desc = name + nameSize;
			if (note.n_type == NT_GNU_BUILD_ID && note.n_namesz == 4 && std::memcmp(name, "GNU", 4) == 0) {
				std::string hex;
				hex.reserve(note.n_descsz * 2);
				for (uint32_t b = 0; b < note.n_descsz; ++b) {
					hex.push_back(HEX[desc[b] >> 4]);
					hex.push_back(HEX[desc[b] & 15]);
				}
				return hex;
			}
			cursor = desc + descSize;
		}
	}
	return {};
}

bool inLoadSegment(const dl_phdr_info& info, uint64_t address) {
	for (int i = 0; i < info.dlpi_phnum; ++i) {
		const auto& header = info.dlpi_phdr[i];
		if (header.p_type != PT_LOAD) {
			continue;
		}
		const uint64_t begin = info.dlpi_addr + header.p_vaddr;
		if (address >= begin && address - begin < header.p_memsz) {
			return true;
		}
	}
	return false;
}

} // namespace

std::optional<ElfLocation> locateInElf(const void* address) {
	struct Query {
		uint64_t address;
		std::optional<ElfLocation> result;
	} query {reinterpret_cast<uint64_t>(address), std::nullopt};
	dl_iterate_phdr(
	    [](dl_phdr_info* info, size_t, void* data) {
		    auto& q = *static_cast<Query*>(data);
		    if (!inLoadSegment(*info, q.address)) {
			    return 0;
		    }
		    auto id = buildIdOf(*info);
		    if (!id.empty()) {
			    q.result = ElfLocation {std::move(id), q.address - info->dlpi_addr};
		    }
		    return 1; // the address lies in this object, with or without an id
	    },
	    &query);
	return query.result;
}

namespace {

/// Folds @p size bytes into @p hash. The segments of a sanitized object hold red zones, hence the attributes.
__attribute__((no_sanitize("address", "thread"))) void hashSegment(uint64_t (&hash)[2], const uint8_t* bytes,
                                                                   size_t size) {
	const auto fold = [&hash](uint64_t word) __attribute__((no_sanitize("address", "thread"))) {
		hash[0] = (hash[0] ^ word) * 0x9E3779B97F4A7C15ull;
		hash[0] ^= hash[0] >> 32;
		hash[1] = (hash[1] + word) * 0xC2B2AE3D27D4EB4Full;
		hash[1] ^= hash[1] >> 29;
	};
	size_t at = 0;
	for (; at + sizeof(uint64_t) <= size; at += sizeof(uint64_t)) {
		fold(*reinterpret_cast<const uint64_t*>(bytes + at)); // segments start at a multiple of 8
	}
	uint64_t rest = size;
	for (; at < size; ++at) {
		rest = rest << 8 | bytes[at];
	}
	fold(rest);
}

std::string contentOf(const dl_phdr_info& info) {
	uint64_t hash[2] = {1, 2};
	for (int i = 0; i < info.dlpi_phnum; ++i) {
		const auto& header = info.dlpi_phdr[i];
		if (header.p_type == PT_LOAD && (header.p_flags & PF_R) != 0 && (header.p_flags & PF_W) == 0) {
			// aligned: the start of a segment need not be, the page it is in is mapped with it
			const uint64_t begin = (info.dlpi_addr + header.p_vaddr) & ~uint64_t {7};
			const uint64_t end = info.dlpi_addr + header.p_vaddr + header.p_filesz;
			hashSegment(hash, reinterpret_cast<const uint8_t*>(begin), end - begin);
		}
	}
	return "content:" + std::to_string(hash[0]) + ":" + std::to_string(hash[1]);
}

/// Whether a dynamic symbol of the object, defined or undefined, has `nautilus` in its (mangled) name.
bool namesNautilus(const dl_phdr_info& info) {
	for (int i = 0; i < info.dlpi_phnum; ++i) {
		const auto& header = info.dlpi_phdr[i];
		if (header.p_type != PT_DYNAMIC) {
			continue;
		}
		uint64_t names = 0, size = 0;
		for (const auto* entry = reinterpret_cast<const ElfW(Dyn)*>(info.dlpi_addr + header.p_vaddr);
		     entry->d_tag != DT_NULL; ++entry) {
			if (entry->d_tag == DT_STRTAB) {
				names = entry->d_un.d_ptr;
			} else if (entry->d_tag == DT_STRSZ) {
				size = entry->d_un.d_val;
			}
		}
		if (names == 0) {
			return false;
		}
		if (names < info.dlpi_addr) {
			names += info.dlpi_addr; // some loaders leave the addresses of the section as they are in the file
		}
		constexpr std::string_view NAME = "8nautilus";
		return ::memmem(reinterpret_cast<const void*>(names), size, NAME.data(), NAME.size()) != nullptr;
	}
	return false;
}

/// How many objects were loaded and unloaded so far: while it stays, so does the set of objects.
struct LoadCount {
	unsigned long long loaded = 0, unloaded = 0;
	bool operator==(const LoadCount&) const = default;
};

} // namespace

std::optional<std::string> tracedCodeIdentity() {
	static std::mutex
	    mutex; // never held while the loader is asked: a constructor that compiles holds the loader's lock
	static LoadCount knownCount;
	static std::string known;

	LoadCount count;
	dl_iterate_phdr(
	    [](dl_phdr_info* info, size_t, void* data) {
		    *static_cast<LoadCount*>(data) = {info->dlpi_adds, info->dlpi_subs};
		    return 1;
	    },
	    &count);
	{
		const std::lock_guard<std::mutex> lock(mutex);
		if (!known.empty() && count == knownCount) {
			return known;
		}
	}
	struct Query {
		std::vector<std::string> objects;
		bool first = true;
		LoadCount count;
	} query;
	dl_iterate_phdr(
	    [](dl_phdr_info* info, size_t, void* data) {
		    auto& q = *static_cast<Query*>(data);
		    const bool executable = std::exchange(q.first, false); // it comes first
		    q.count = {info->dlpi_adds, info->dlpi_subs};
		    if (executable || inLoadSegment(*info, reinterpret_cast<uint64_t>(&tracedCodeIdentity)) ||
		        namesNautilus(*info)) {
			    auto id = buildIdOf(*info);
			    q.objects.push_back(id.empty() ? contentOf(*info) : std::move(id));
		    }
		    return 0;
	    },
	    &query);
	// the order of loading does not matter
	std::sort(query.objects.begin(), query.objects.end());
	std::string identity;
	for (const auto& object : query.objects) {
		identity += object + "\n";
	}
	const std::lock_guard<std::mutex> lock(mutex);
	known = identity;
	knownCount = query.count;
	return identity;
}

void* resolveInElf(std::string_view buildId, uint64_t offset) {
	struct Query {
		std::string_view id;
		uint64_t offset;
		void* result;
	} query {buildId, offset, nullptr};
	dl_iterate_phdr(
	    [](dl_phdr_info* info, size_t, void* data) {
		    auto& q = *static_cast<Query*>(data);
		    if (buildIdOf(*info) != q.id) {
			    return 0;
		    }
		    const uint64_t address = info->dlpi_addr + q.offset;
		    if (inLoadSegment(*info, address)) {
			    q.result = reinterpret_cast<void*>(address);
		    }
		    return 1;
	    },
	    &query);
	return query.result;
}

#else

std::optional<ElfLocation> locateInElf(const void*) {
	return std::nullopt;
}

void* resolveInElf(std::string_view, uint64_t) {
	return nullptr;
}

#if defined(__APPLE__)

std::optional<std::string> tracedCodeIdentity() {
	// every image but those of the system, which are in the shared cache: they cannot contain traced functions
	std::vector<std::string> objects;
	for (uint32_t i = 0; i < _dyld_image_count(); ++i) {
		const auto* header = reinterpret_cast<const mach_header_64*>(_dyld_get_image_header(i));
		if (header == nullptr || header->magic != MH_MAGIC_64 || (header->flags & MH_DYLIB_IN_CACHE) != 0) {
			continue;
		}
		const auto* command = reinterpret_cast<const load_command*>(header + 1);
		std::string id;
		for (uint32_t c = 0; c < header->ncmds; ++c) {
			if (command->cmd == LC_UUID) {
				const auto& uuid = reinterpret_cast<const uuid_command*>(command)->uuid;
				id.assign(reinterpret_cast<const char*>(uuid), sizeof(uuid));
			}
			command =
			    reinterpret_cast<const load_command*>(reinterpret_cast<const uint8_t*>(command) + command->cmdsize);
		}
		if (id.empty()) {
			return std::nullopt;
		}
		objects.push_back(std::move(id));
	}
	std::sort(objects.begin(), objects.end());
	std::string identity;
	for (const auto& object : objects) {
		identity += object;
	}
	return identity;
}

#else

std::optional<std::string> tracedCodeIdentity() {
	return std::nullopt;
}

#endif

#endif

#if defined(__unix__) || defined(__APPLE__)

bool isMapped(uint64_t address) {
	static const auto pageSize = static_cast<uint64_t>(sysconf(_SC_PAGESIZE));
	const uint64_t page = address & ~(pageSize - 1);
#if defined(__APPLE__)
	char vector;
#else
	unsigned char vector;
#endif
	// mincore fails with ENOMEM for a range that is not mapped
	return mincore(reinterpret_cast<void*>(page), 1, &vector) == 0;
}

bool canTestMappedAddresses() {
	return true;
}

#else

bool isMapped(uint64_t) {
	return false;
}

bool canTestMappedAddresses() {
	return false;
}

#endif

} // namespace nautilus::process
