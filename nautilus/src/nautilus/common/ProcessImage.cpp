#include "nautilus/common/ProcessImage.hpp"
#include <cstring>

#if defined(__linux__)
#include <elf.h>
#include <link.h>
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
