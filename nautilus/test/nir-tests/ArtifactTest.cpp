// The artifact container (docs/plans/nautilus-0.4/07-serialization.md §2.2, plan M5.6): encoding only.
#include "nautilus/nir/Artifact.hpp"
#include "nautilus/nir/Image.hpp"
#include <catch2/catch_all.hpp>
#include <cstring>

using namespace nautilus::nir;

namespace {

NativePayload payload(std::string cpu, uint8_t fill) {
	NativePayload p;
	p.backend = "mlir";
	p.llvmVersion = "22.1.8";
	p.triple = "x86_64-unknown-linux-gnu";
	p.dataLayout = "e-m:e";
	p.cpu = std::move(cpu);
	p.features = "+avx2,+fma";
	p.imports = {{"__nautilus_ptr_0", ImportClass::Pointer, 0}, {"memcpy", ImportClass::SystemSymbol, 0}};
	p.object.assign(37, fill);
	return p;
}

Artifact sample() {
	Artifact a;
	a.set(DescriptorKey::CoreVersion, std::string("0.4.0"));
	a.set(DescriptorKey::CoreBuildId, std::vector<uint8_t> {1, 2, 3});
	a.set(DescriptorKey::NirVersion, uint64_t {1} << 16);
	a.image = {9, 8, 7, 6, 5};
	a.payloads = {payload("skylake", 0xAA), payload("generic", 0xBB)};
	return a;
}

ImageHeader headerOf(const std::vector<uint8_t>& bytes) {
	ImageHeader h {};
	std::memcpy(&h, bytes.data(), sizeof(h));
	return h;
}

/// Makes the checksum of changed bytes match again.
std::vector<uint8_t> resealed(std::vector<uint8_t> bytes) {
	auto h = headerOf(bytes);
	h.crc32c = crc32c(std::span<const uint8_t>(bytes).subspan(sizeof(h)));
	std::memcpy(bytes.data(), &h, sizeof(h));
	return bytes;
}

} // namespace

TEST_CASE("Artifact: what is written is read back", "[artifact]") {
	const auto a = sample();
	const auto bytes = writeArtifact(a);
	REQUIRE(isArtifact(bytes));
	const auto r = readArtifact(bytes);
	INFO(r.error);
	REQUIRE(r.ok());
	CHECK(r.artifact->descriptor == a.descriptor);
	CHECK(r.artifact->image == a.image);
	REQUIRE(r.artifact->payloads.size() == 2);
	// sorted by backend, triple, cpu, features
	CHECK(r.artifact->payloads[0] == a.payloads[1]);
	CHECK(r.artifact->payloads[1] == a.payloads[0]);
}

TEST_CASE("Artifact: the bytes are canonical and follow the layout of 07 §2.2", "[artifact]") {
	auto a = sample();
	const auto bytes = writeArtifact(a);
	std::swap(a.payloads[0], a.payloads[1]);
	CHECK(writeArtifact(a) == bytes);
	CHECK(writeArtifact(*readArtifact(bytes).artifact) == bytes);

	const auto h = headerOf(bytes);
	CHECK(h.major == 1);
	CHECK(h.minor == 0);
	CHECK(h.totalSize == bytes.size());
	CHECK(bytes.size() % 8 == 0);
	REQUIRE(h.sectionCount == 7);
	for (uint32_t i = 0; i < 7; ++i) {
		SectionEntry e {};
		std::memcpy(&e, bytes.data() + sizeof(h) + i * sizeof(e), sizeof(e));
		CHECK(e.kind == i + 1);
		CHECK(e.offset % (i == 6 ? 16 : 8) == 0);
	}
}

TEST_CASE("Artifact: without payloads", "[artifact]") {
	Artifact a;
	a.image = {1};
	const auto r = readArtifact(writeArtifact(a));
	REQUIRE(r.ok());
	CHECK(r.artifact->payloads.empty());
	CHECK(r.artifact->descriptor.empty());
}

TEST_CASE("Artifact: a wrong checksum rejects the payloads and keeps the image", "[artifact]") {
	auto bytes = writeArtifact(sample());
	bytes.back() ^= 1;
	const auto r = readArtifact(bytes);
	CHECK(r.error == "checksum mismatch");
	REQUIRE(r.artifact);
	CHECK(r.artifact->image == sample().image);
	CHECK(r.artifact->payloads.empty());
	CHECK(r.artifact->descriptor.empty());
}

TEST_CASE("Artifact: unknown versions and features", "[artifact]") {
	auto bytes = writeArtifact(sample());
	auto h = headerOf(bytes);
	SECTION("a new major version is not read at all") {
		h.major = 2;
		std::memcpy(bytes.data(), &h, sizeof(h));
		CHECK_FALSE(readArtifact(bytes).artifact);
	}
	SECTION("a new minor version is read") {
		h.minor = 9;
		std::memcpy(bytes.data(), &h, sizeof(h));
		CHECK(readArtifact(bytes).ok());
	}
	SECTION("an incompatible feature rejects the payloads") {
		h.incompatFeatures = 1u << 20;
		std::memcpy(bytes.data(), &h, sizeof(h));
		const auto r = readArtifact(bytes);
		CHECK_FALSE(r.ok());
		CHECK(r.artifact);
	}
}

TEST_CASE("Artifact: every truncation is an error, never a wild read", "[artifact]") {
	const auto bytes = writeArtifact(sample());
	for (size_t size = 0; size < bytes.size(); ++size) {
		const std::vector<uint8_t> cut(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(size));
		CHECK_FALSE(readArtifact(cut).ok());
	}
}

TEST_CASE("Artifact: any changed byte is read safely, also with a matching checksum", "[artifact]") {
	const auto bytes = writeArtifact(sample());
	size_t accepted = 0;
	for (size_t i = 0; i < bytes.size(); ++i) {
		for (const uint8_t value : {uint8_t {0x00}, uint8_t {0xFF}, uint8_t(bytes[i] ^ 0x10)}) {
			if (value == bytes[i]) {
				continue;
			}
			auto changed = bytes;
			changed[i] = value;
			if (i >= sizeof(ImageHeader)) {
				CHECK_FALSE(readArtifact(changed).ok());
			}
			accepted += readArtifact(resealed(std::move(changed))).ok() ? 1 : 0;
		}
	}
	CHECK(accepted > 0); // e.g. another byte of an object
}
