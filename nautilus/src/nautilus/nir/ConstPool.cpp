#include "nautilus/nir/ConstPool.hpp"
#include <cstring>
#include <stdexcept>
#include <utility>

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

/// The hash of a constant of at most 8 bytes, which the tracer looks up for every literal of the traced code. Two
/// multiplications spread sequential values as well as `mix` does.
uint64_t hashOfBits(uint8_t type, uint8_t provenance, uint64_t bits) {
	const uint64_t kind = static_cast<uint64_t>(type) << 8 | provenance;
	uint64_t h = (bits ^ kind * 0x9e3779b97f4a7c15ull) * 0xff51afd7ed558ccdull;
	h ^= h >> 32;
	return h * 0xc4ceb9fe1a85ec53ull;
}
} // namespace

uint64_t ConstPool::hashOf(uint32_t index) const {
	const auto& r = records_[index];
	const auto size = wideSizeOf(index);
	if (size == 0) {
		return hashOfBits(r.type, r.provenance, r.bits);
	}
	uint64_t h = mix(static_cast<uint64_t>(r.type), static_cast<uint64_t>(r.provenance));
	for (auto b : wideBytes(r, size)) {
		h = mix(h, static_cast<uint8_t>(b));
	}
	return h;
}

void ConstPool::insertIndex(uint64_t hash, uint32_t index) {
	if ((records_.size() + 1) * 2 > slots_.size()) {
		growIndex();
	}
	place({index, fold(hash)});
}

void ConstPool::place(Slot entry) {
	const size_t mask = slots_.size() - 1;
	size_t slot = entry.hash & mask;
	while (slots_[slot].index != EMPTY) {
		slot = (slot + 1) & mask;
	}
	slots_[slot] = entry;
}

void ConstPool::growIndex() {
	const std::vector<Slot> old = std::exchange(slots_, std::vector<Slot>(slots_.empty() ? 32 : slots_.size() * 2));
	for (const auto& entry : old) {
		if (entry.index != EMPTY) {
			place(entry);
		}
	}
}

Ref ConstPool::intern(TypeId type, Provenance provenance, uint64_t bits) {
	const ConstRecord record {static_cast<uint8_t>(type), static_cast<uint8_t>(provenance), 0, 0, bits};
	const uint64_t h = hashOfBits(record.type, record.provenance, bits);
	if (!slots_.empty()) {
		const size_t mask = slots_.size() - 1;
		for (size_t slot = fold(h) & mask; slots_[slot].index != EMPTY; slot = (slot + 1) & mask) {
			const auto candidate = slots_[slot].index;
			const auto& r = records_[candidate];
			if (r.bits == bits && r.type == record.type && r.provenance == record.provenance &&
			    wideSizeOf(candidate) == 0) {
				return makeConstRef(candidate);
			}
		}
	}
	return add(h, record);
}

Ref ConstPool::add(uint64_t hash, const ConstRecord& record) {
	if (records_.size() >= MAX_CONSTANTS) {
		throw std::length_error("constant pool is full");
	}
	const auto index = static_cast<uint32_t>(records_.size());
	insertIndex(hash, index);
	records_.push_back(record);
	return makeConstRef(index);
}

Ref ConstPool::internBytes(TypeId type, Provenance provenance, std::span<const std::byte> bytes, uint32_t align) {
	uint64_t h = mix(static_cast<uint64_t>(type), static_cast<uint64_t>(provenance));
	for (auto b : bytes) {
		h = mix(h, static_cast<uint8_t>(b));
	}
	if (!slots_.empty()) {
		const size_t mask = slots_.size() - 1;
		for (size_t slot = fold(h) & mask; slots_[slot].index != EMPTY; slot = (slot + 1) & mask) {
			const auto candidate = slots_[slot].index;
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
		slots_.assign(slots_.empty() ? 32 : slots_.size() * 2, Slot {});
	}
	for (uint32_t i = 0; i < records_.size(); ++i) {
		place({i, fold(hashOf(i))});
	}
}

} // namespace nautilus::nir
