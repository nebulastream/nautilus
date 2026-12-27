#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Image.hpp"
#include <algorithm>
#include <array>
#include <cstring>
#include <numeric>
#include <tuple>

namespace nautilus::nir {

namespace {

constexpr char MAGIC[4] = {'N', 'A', 'R', 'T'};
constexpr uint32_t NO_STRING = 0xFFFFFFFFu;

enum ArtifactSection : uint32_t {
	SecDescriptor = 1,
	SecStrings = 2,
	SecStringBytes = 3,
	SecImage = 4,
	SecPayloads = 5,
	SecPayloadImports = 6,
	SecPayloadBytes = 7,
};
constexpr uint32_t SECTION_COUNT = 7;

struct DescriptorRecord {
	uint16_t key;
	uint16_t kind; // 0 u64, 1 string, 2 bytes
	uint32_t reserved;
	uint64_t value;
};
static_assert(sizeof(DescriptorRecord) == 16);

struct StringRecord {
	uint32_t offset, length;
};
static_assert(sizeof(StringRecord) == 8);

struct PayloadRecord {
	uint32_t backend, tier, llvmVersion, triple, dataLayout, cpu, features, inlinedBitcode;
	uint32_t firstImport, importCount;
	uint64_t offset, size;
};
static_assert(sizeof(PayloadRecord) == 56);

struct PayloadImportRecord {
	uint32_t symbol;
	uint8_t cls;
	uint8_t pad[3];
	uint32_t index;
	uint32_t reserved;
};
static_assert(sizeof(PayloadImportRecord) == 16);

constexpr std::array<uint32_t, SECTION_COUNT> STRIDES = {sizeof(DescriptorRecord), sizeof(StringRecord),        1, 1,
                                                         sizeof(PayloadRecord),    sizeof(PayloadImportRecord), 1};

uint64_t alignUp(uint64_t value, uint64_t alignment) {
	return (value + alignment - 1) / alignment * alignment;
}

/// The string table in first-use order; equal byte sequences share an entry.
class StringTable {
public:
	uint32_t add(std::span<const uint8_t> bytes) {
		std::string key(bytes.begin(), bytes.end());
		const auto [it, inserted] = known_.emplace(std::move(key), static_cast<uint32_t>(records.size()));
		if (inserted) {
			records.push_back({static_cast<uint32_t>(data.size()), static_cast<uint32_t>(bytes.size())});
			data.insert(data.end(), bytes.begin(), bytes.end());
		}
		return it->second;
	}
	uint32_t add(const std::string& text) {
		return add(std::span(reinterpret_cast<const uint8_t*>(text.data()), text.size()));
	}

	std::vector<StringRecord> records;
	std::vector<uint8_t> data;

private:
	std::map<std::string, uint32_t> known_;
};

template <class T>
std::span<const uint8_t> bytesOf(const std::vector<T>& records) {
	return {reinterpret_cast<const uint8_t*>(records.data()), records.size() * sizeof(T)};
}

struct Bad {
	std::string message;
};

[[noreturn]] void bad(std::string message) {
	throw Bad {std::move(message)};
}

template <class T>
std::vector<T> readRecords(std::span<const uint8_t> bytes, const SectionEntry& entry) {
	std::vector<T> records(entry.count);
	for (uint64_t i = 0; i < entry.count; ++i) {
		// a later minor version may append fields to a record
		std::memcpy(&records[i], bytes.data() + entry.offset + i * entry.stride, sizeof(T));
	}
	return records;
}

} // namespace

bool isArtifact(std::span<const uint8_t> bytes) {
	return bytes.size() >= sizeof(MAGIC) && std::memcmp(bytes.data(), MAGIC, sizeof(MAGIC)) == 0;
}

std::vector<uint8_t> writeArtifact(const Artifact& artifact) {
	StringTable strings;
	std::vector<DescriptorRecord> descriptor;
	for (const auto& [key, value] : artifact.descriptor) { // a map: sorted by key
		DescriptorRecord record {key, 0, 0, 0};
		if (const auto* number = std::get_if<uint64_t>(&value)) {
			record.value = *number;
		} else if (const auto* text = std::get_if<std::string>(&value)) {
			record.kind = 1;
			record.value = strings.add(*text);
		} else {
			record.kind = 2;
			record.value = strings.add(std::get<std::vector<uint8_t>>(value));
		}
		descriptor.push_back(record);
	}

	std::vector<size_t> order(artifact.payloads.size());
	std::iota(order.begin(), order.end(), size_t {0});
	std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
		const auto &x = artifact.payloads[a], &y = artifact.payloads[b];
		return std::tie(x.backend, x.triple, x.cpu, x.features) < std::tie(y.backend, y.triple, y.cpu, y.features);
	});
	std::vector<PayloadRecord> payloads;
	std::vector<PayloadImportRecord> imports;
	std::vector<uint8_t> objects;
	for (const auto index : order) {
		const auto& p = artifact.payloads[index];
		PayloadRecord r {};
		r.backend = strings.add(p.backend);
		r.tier = p.tier;
		r.llvmVersion = strings.add(p.llvmVersion);
		r.triple = strings.add(p.triple);
		r.dataLayout = strings.add(p.dataLayout);
		r.cpu = strings.add(p.cpu);
		r.features = strings.add(p.features);
		r.inlinedBitcode = p.inlinedBitcode ? strings.add(*p.inlinedBitcode) : NO_STRING;
		objects.resize(alignUp(objects.size(), 16));
		r.offset = objects.size();
		r.size = p.object.size();
		objects.insert(objects.end(), p.object.begin(), p.object.end());
		payloads.push_back(r);
	}
	// the strings of the imports come after those of every payload record (first-use order of 07 §2.2)
	for (size_t i = 0; i < order.size(); ++i) {
		const auto& p = artifact.payloads[order[i]];
		payloads[i].firstImport = static_cast<uint32_t>(imports.size());
		payloads[i].importCount = static_cast<uint32_t>(p.imports.size());
		for (const auto& import : p.imports) {
			imports.push_back(
			    {strings.add(import.symbol), static_cast<uint8_t>(import.cls), {0, 0, 0}, import.index, 0});
		}
	}

	const std::array<std::span<const uint8_t>, SECTION_COUNT> data = {
	    bytesOf(descriptor), bytesOf(strings.records), strings.data, artifact.image,
	    bytesOf(payloads),   bytesOf(imports),         objects};
	std::vector<SectionEntry> entries;
	uint64_t offset = sizeof(ImageHeader) + SECTION_COUNT * sizeof(SectionEntry);
	for (uint32_t i = 0; i < SECTION_COUNT; ++i) {
		offset = alignUp(offset, i + 1 == SecPayloadBytes ? 16 : 8);
		entries.push_back({i + 1, STRIDES[i], offset, data[i].size() / STRIDES[i]});
		offset += data[i].size();
	}
	std::vector<uint8_t> out(alignUp(offset, 8), 0);
	std::memcpy(out.data() + sizeof(ImageHeader), entries.data(), entries.size() * sizeof(SectionEntry));
	for (uint32_t i = 0; i < SECTION_COUNT; ++i) {
		if (!data[i].empty()) {
			std::memcpy(out.data() + entries[i].offset, data[i].data(), data[i].size());
		}
	}
	ImageHeader header {};
	std::memcpy(header.magic, MAGIC, sizeof(MAGIC));
	header.major = ARTIFACT_MAJOR;
	header.minor = ARTIFACT_MINOR;
	header.totalSize = out.size();
	header.sectionCount = SECTION_COUNT;
	header.crc32c = crc32c(std::span<const uint8_t>(out).subspan(sizeof(ImageHeader)));
	std::memcpy(out.data(), &header, sizeof(header));
	return out;
}

ReadArtifact readArtifact(std::span<const uint8_t> bytes) {
	ReadArtifact result;
	Artifact artifact;
	bool hasImage = false;
	try {
		if (!isArtifact(bytes) || bytes.size() < sizeof(ImageHeader)) {
			bad("not an artifact");
		}
		ImageHeader header {};
		std::memcpy(&header, bytes.data(), sizeof(header));
		if (header.major != ARTIFACT_MAJOR) {
			bad("artifact format version " + std::to_string(header.major) + "." + std::to_string(header.minor) +
			    " is not supported");
		}
		if (header.sectionCount > (bytes.size() - sizeof(ImageHeader)) / sizeof(SectionEntry)) {
			bad("the section table is out of bounds");
		}
		std::vector<SectionEntry> entries(header.sectionCount);
		if (!entries.empty()) {
			std::memcpy(entries.data(), bytes.data() + sizeof(ImageHeader), entries.size() * sizeof(SectionEntry));
		}
		const auto dataStart = sizeof(ImageHeader) + entries.size() * sizeof(SectionEntry);
		std::array<const SectionEntry*, SECTION_COUNT> sections {};
		uint32_t previous = 0;
		std::string structure;
		for (const auto& e : entries) {
			if (e.kind <= previous) {
				structure = "the section entries are not in increasing kind order";
				break;
			}
			previous = e.kind;
			if (e.kind > SECTION_COUNT) {
				continue; // of a later minor version
			}
			const auto stride = STRIDES[e.kind - 1];
			if (e.stride < stride || (stride == 1 && e.stride != 1)) {
				structure = "section " + std::to_string(e.kind) + " has an invalid stride";
				break;
			}
			if (e.offset < dataStart || e.offset > bytes.size() || e.count > (bytes.size() - e.offset) / e.stride) {
				structure = "section " + std::to_string(e.kind) + " is out of bounds";
				break;
			}
			sections[e.kind - 1] = &e;
		}
		if (const auto* image = sections[SecImage - 1]; image != nullptr && image->count != 0) {
			const auto view = bytes.subspan(image->offset, image->count);
			artifact.image.assign(view.begin(), view.end());
			hasImage = true;
		}
		if (!structure.empty()) {
			bad(structure);
		}
		// only now what makes the rest unusable: the image has its own checksum and stays usable
		if (header.totalSize != bytes.size()) {
			bad("totalSize " + std::to_string(header.totalSize) + " differs from the buffer length " +
			    std::to_string(bytes.size()));
		}
		if (crc32c(bytes.subspan(sizeof(ImageHeader))) != header.crc32c) {
			bad("checksum mismatch");
		}
		if (header.incompatFeatures != 0) {
			bad("unknown incompatible feature bits " + std::to_string(header.incompatFeatures));
		}
		for (uint32_t i = 0; i < SECTION_COUNT; ++i) {
			if (sections[i] == nullptr) {
				bad("section " + std::to_string(i + 1) + " is missing");
			}
		}

		const auto strings = readRecords<StringRecord>(bytes, *sections[SecStrings - 1]);
		const auto stringBytes =
		    bytes.subspan(sections[SecStringBytes - 1]->offset, sections[SecStringBytes - 1]->count);
		const auto stringAt = [&](uint64_t index) {
			if (index >= strings.size() ||
			    uint64_t {strings[index].offset} + strings[index].length > stringBytes.size()) {
				bad("a string is out of bounds");
			}
			return stringBytes.subspan(strings[index].offset, strings[index].length);
		};
		const auto textAt = [&](uint64_t index) {
			const auto view = stringAt(index);
			return std::string(view.begin(), view.end());
		};
		const auto blobAt = [&](uint64_t index) {
			const auto view = stringAt(index);
			return std::vector<uint8_t>(view.begin(), view.end());
		};

		uint32_t previousKey = 0;
		for (const auto& r : readRecords<DescriptorRecord>(bytes, *sections[SecDescriptor - 1])) {
			if (r.key <= previousKey) {
				bad("the descriptor is not sorted by key");
			}
			previousKey = r.key;
			switch (r.kind) {
			case 0:
				artifact.descriptor[r.key] = r.value;
				break;
			case 1:
				artifact.descriptor[r.key] = textAt(r.value);
				break;
			case 2:
				artifact.descriptor[r.key] = blobAt(r.value);
				break;
			default:
				bad("descriptor key " + std::to_string(r.key) + " has an unknown kind");
			}
		}

		const auto imports = readRecords<PayloadImportRecord>(bytes, *sections[SecPayloadImports - 1]);
		const auto objects = bytes.subspan(sections[SecPayloadBytes - 1]->offset, sections[SecPayloadBytes - 1]->count);
		for (const auto& r : readRecords<PayloadRecord>(bytes, *sections[SecPayloads - 1])) {
			NativePayload p;
			p.backend = textAt(r.backend);
			p.tier = r.tier;
			p.llvmVersion = textAt(r.llvmVersion);
			p.triple = textAt(r.triple);
			p.dataLayout = textAt(r.dataLayout);
			p.cpu = textAt(r.cpu);
			p.features = textAt(r.features);
			if (r.inlinedBitcode != NO_STRING) {
				p.inlinedBitcode = blobAt(r.inlinedBitcode);
			}
			if (r.firstImport > imports.size() || r.importCount > imports.size() - r.firstImport) {
				bad("the imports of a payload are out of bounds");
			}
			for (uint32_t i = 0; i < r.importCount; ++i) {
				const auto& import = imports[r.firstImport + i];
				if (import.cls > static_cast<uint8_t>(ImportClass::RegisteredSymbol)) {
					bad("a payload import has the unknown class " + std::to_string(import.cls));
				}
				p.imports.push_back({textAt(import.symbol), static_cast<ImportClass>(import.cls), import.index});
			}
			if (r.offset > objects.size() || r.size > objects.size() - r.offset) {
				bad("the object of a payload is out of bounds");
			}
			const auto object = objects.subspan(r.offset, r.size);
			p.object.assign(object.begin(), object.end());
			artifact.payloads.push_back(std::move(p));
		}
	} catch (const Bad& e) {
		result.error = e.message;
		artifact.descriptor.clear();
		artifact.payloads.clear();
	}
	if (hasImage) {
		result.artifact = std::move(artifact);
	} else if (result.error.empty()) {
		result.error = "the artifact has no image";
	}
	return result;
}

} // namespace nautilus::nir
