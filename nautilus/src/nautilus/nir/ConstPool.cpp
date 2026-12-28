#include "nautilus/nir/ConstPool.hpp"
#include <cstring>
#include <stdexcept>

namespace nautilus::nir {

namespace {
uint64_t mix(uint64_t h, uint64_t v) {
	h ^= v + 0x9e3779b97f4a7c15ull + (h << 6) + (h >> 2);
	// The index is open addressing with linear probing, so the low bits must be well mixed: for the sequential values
	// of an unrolled loop (`r * 3 + i`) the combination above gives sequential hashes, which fill one cluster of slots
	// that every lookup of a new constant then walks (80% of the time of a 10000-iteration trace). MurmurHash3's
	// finalizer spreads them.
	h ^= h >> 33;
	h *= 0xff51afd7ed558ccdull;
	h ^= h >> 33;
	h *= 0xc4ceb9fe1a85ec53ull;
	h ^= h >> 33;
	return h;
}
} // namespace

uint64_t ConstPool::hashOf(uint32_t index) const {
	const auto& r = records_[index];
	uint64_t h = mix(static_cast<uint64_t>(r.type), static_cast<uint64_t>(r.provenance));
	const auto size = wideSizeOf(index);
	if (size == 0) {
		return mix(h, r.bits);
	}
	for (auto b : wideBytes(r, size)) {
		h = mix(h, static_cast<uint8_t>(b));
	}
	return h;
}

void ConstPool::insertIndex(uint64_t hash, uint32_t index) {
	if ((records_.size() + 1) * 2 > slots_.size()) {
		growIndex();
	}
	const size_t mask = slots_.size() - 1;
	size_t slot = (hash ^ (hash >> 32)) & mask;
	while (slots_[slot] != EMPTY) {
		slot = (slot + 1) & mask;
	}
	slots_[slot] = index;
}

void ConstPool::growIndex() {
	const size_t capacity = slots_.empty() ? 32 : slots_.size() * 2;
	slots_.assign(capacity, EMPTY);
	const size_t mask = capacity - 1;
	for (uint32_t i = 0; i < records_.size(); ++i) {
		const uint64_t h = hashOf(i);
		size_t slot = (h ^ (h >> 32)) & mask;
		while (slots_[slot] != EMPTY) {
			slot = (slot + 1) & mask;
		}
		slots_[slot] = i;
	}
}

Ref ConstPool::intern(TypeId type, Provenance provenance, uint64_t bits) {
	uint64_t h = mix(mix(static_cast<uint64_t>(type), static_cast<uint64_t>(provenance)), bits);
	if (!slots_.empty()) {
		const size_t mask = slots_.size() - 1;
		for (size_t slot = (h ^ (h >> 32)) & mask; slots_[slot] != EMPTY; slot = (slot + 1) & mask) {
			const auto candidate = slots_[slot];
			auto& r = records_[candidate];
			if (r.bits == bits && r.type == static_cast<uint8_t>(type) &&
			    r.provenance == static_cast<uint8_t>(provenance) && wideSizeOf(candidate) == 0) {
				return makeConstRef(candidate);
			}
		}
	}
	if (records_.size() >= MAX_CONSTANTS) {
		throw std::length_error("constant pool is full");
	}
	auto index = static_cast<uint32_t>(records_.size());
	insertIndex(h, index);
	records_.push_back(ConstRecord {static_cast<uint8_t>(type), static_cast<uint8_t>(provenance), 0, 0, bits});
	return makeConstRef(index);
}

Ref ConstPool::internBytes(TypeId type, Provenance provenance, std::span<const std::byte> bytes, uint32_t align) {
	uint64_t h = mix(static_cast<uint64_t>(type), static_cast<uint64_t>(provenance));
	for (auto b : bytes) {
		h = mix(h, static_cast<uint8_t>(b));
	}
	if (!slots_.empty()) {
		const size_t mask = slots_.size() - 1;
		for (size_t slot = (h ^ (h >> 32)) & mask; slots_[slot] != EMPTY; slot = (slot + 1) & mask) {
			const auto candidate = slots_[slot];
			auto& r = records_[candidate];
			if (wideSizeOf(candidate) == bytes.size() && r.type == static_cast<uint8_t>(type) &&
			    r.provenance == static_cast<uint8_t>(provenance) &&
			    std::memcmp(bytes_.data() + r.byteOffset, bytes.data(), bytes.size()) == 0) {
				return makeConstRef(candidate);
			}
		}
	}
	if (records_.size() >= MAX_CONSTANTS) {
		throw std::length_error("constant pool is full");
	}
	auto index = static_cast<uint32_t>(records_.size());
	if (align > 1) {
		bytes_.resize((bytes_.size() + align - 1) / align * align, std::byte {0});
	}
	auto offset = static_cast<uint32_t>(bytes_.size());
	bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
	insertIndex(h, index);
	records_.push_back(ConstRecord {static_cast<uint8_t>(type), static_cast<uint8_t>(provenance), 0, offset, 0});
	wideSizes_.resize(index, 0);
	wideSizes_.push_back(static_cast<uint32_t>(bytes.size()));
	return makeConstRef(index);
}

void ConstPool::reset(std::vector<ConstRecord> records, std::vector<std::byte> bytes) {
	records_ = std::move(records);
	bytes_ = std::move(bytes);
	wideSizes_.clear();
	slots_.clear();
	while (slots_.size() < records_.size() * 2) {
		slots_.assign(slots_.empty() ? 32 : slots_.size() * 2, EMPTY);
	}
	const size_t mask = slots_.empty() ? 0 : slots_.size() - 1;
	for (uint32_t i = 0; i < records_.size(); ++i) {
		const uint64_t h = hashOf(i);
		size_t slot = (h ^ (h >> 32)) & mask;
		while (slots_[slot] != EMPTY) {
			slot = (slot + 1) & mask;
		}
		slots_[slot] = i;
	}
}

} // namespace nautilus::nir
