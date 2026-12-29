#pragma once

#include "nautilus/nir/Records.hpp"
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace nautilus::nir {

/// The module's constants (13-nir-spec.md §4.2), interned by (type, provenance, value bytes).
/// Interning happens once per created constant; operands refer to constants by index and never hash.
class ConstPool {
public:
	/// A constant of at most 8 bytes; `bits` is the zero-extended bit pattern.
	Ref intern(TypeId type, Provenance provenance, uint64_t bits);
	/// A constant of an extension type, however small, whose `size` bytes live in constBytes.
	/// The bytes are placed at the next offset aligned to `align` (at most 16), zero-padded.
	Ref internBytes(TypeId type, Provenance provenance, std::span<const std::byte> bytes, uint32_t align = 1);

	uint32_t size() const {
		return static_cast<uint32_t>(records_.size());
	}
	const ConstRecord& at(uint32_t index) const {
		return records_[index];
	}
	const ConstRecord& record(Ref ref) const {
		return records_[constIndexOf(ref)];
	}
	std::span<const ConstRecord> records() const {
		return records_;
	}
	std::span<const std::byte> bytes() const {
		return bytes_;
	}
	/// The `size` bytes of a wide constant.
	std::span<const std::byte> wideBytes(const ConstRecord& r, size_t size) const {
		return std::span<const std::byte>(bytes_).subspan(r.byteOffset, size);
	}

	/// Replaces the contents (the image loader). Wide constants of a loaded pool are not found by `intern`.
	void reset(std::vector<ConstRecord> records, std::vector<std::byte> bytes);

private:
	std::vector<ConstRecord> records_;
	std::vector<std::byte> bytes_;
	// An open-addressing table of the constants (a power-of-two number of slots, `EMPTY` for a free one, at most half
	// full), probed by the hash of (type, provenance, value). A slot keeps the bits of the hash that place it, so that
	// a growing table does not compute the hashes again.
	static constexpr uint32_t EMPTY = 0xFFFFFFFFu;
	struct Slot {
		uint32_t index = EMPTY;
		uint32_t hash = 0;
	};
	std::vector<Slot> slots_;
	static uint32_t fold(uint64_t hash) {
		return static_cast<uint32_t>(hash ^ (hash >> 32));
	}
	/// Adds a constant of at most 8 bytes that the pool does not have. Out of line, so that a lookup that finds its
	/// constant saves no registers for it.
	__attribute__((noinline)) Ref add(uint64_t hash, const ConstRecord& record);
	void place(Slot entry);
	void insertIndex(uint64_t hash, uint32_t index);
	void growIndex();
	uint64_t hashOf(uint32_t index) const;
	// Per constant: its byte size, 0 for a narrow one. Ends with the last wide constant, so a pool without any, which
	// is nearly every pool, has no such table to fill and to copy.
	std::vector<uint32_t> wideSizes_;
	uint32_t wideSizeOf(uint32_t index) const {
		return index < wideSizes_.size() ? wideSizes_[index] : 0;
	}
};

} // namespace nautilus::nir
