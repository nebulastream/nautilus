#pragma once

#include <bit>
#include <cstdint>
#include <utility>
#include <vector>

namespace nautilus::simd {

inline uint64_t tableHash(uint32_t key) {
	return key * uint64_t(0x9E3779B97F4A7C15);
}
inline uint64_t tableHash(const std::pair<uint32_t, uint32_t>& key) {
	return (uint64_t(key.first) << 32 | key.second) * uint64_t(0x9E3779B97F4A7C15);
}

/// A map from small keys that is emptied and filled again for every loop: open addressing in one array, which stays when
/// it is cleared. A pointer to a value holds until the next one is added.
template <class K, class V>
class Table {
public:
	/// The value of `key`, or null.
	V* find(const K& key) {
		return const_cast<V*>(std::as_const(*this).find(key));
	}
	const V* find(const K& key) const {
		if (count_ == 0) {
			return nullptr;
		}
		const auto& slot = slots_[at(key)];
		return slot.round == round_ ? &slot.value : nullptr;
	}
	/// The value of `key`, which is `value` if there was none (then the second is true).
	std::pair<V*, bool> add(const K& key, V value) {
		if (2 * (count_ + 1) > slots_.size()) {
			grow();
		}
		auto& slot = slots_[at(key)];
		if (slot.round == round_) {
			return {&slot.value, false};
		}
		slot = {round_, key, std::move(value)};
		++count_;
		return {&slot.value, true};
	}
	void set(const K& key, V value) {
		const auto [known, fresh] = add(key, V {});
		*known = std::move(value);
		(void) fresh;
	}
	void clear() {
		++round_;
		count_ = 0;
	}

private:
	struct Slot {
		uint32_t round = 0; ///< taken if it is the one of the table
		K key {};
		V value {};
	};
	std::vector<Slot> slots_; ///< a power of two of them
	uint32_t round_ = 1, count_ = 0;

	/// The slot of `key`, or the free one where it goes.
	[[nodiscard]] size_t at(const K& key) const {
		const size_t mask = slots_.size() - 1;
		size_t i = tableHash(key) >> (64 - std::countr_zero(slots_.size()));
		while (slots_[i].round == round_ && !(slots_[i].key == key)) {
			i = (i + 1) & mask;
		}
		return i;
	}
	void grow() {
		std::vector<Slot> old(slots_.empty() ? 64 : 2 * slots_.size());
		old.swap(slots_);
		for (auto& slot : old) {
			if (slot.round == round_) {
				slots_[at(slot.key)] = std::move(slot);
			}
		}
	}
};

} // namespace nautilus::simd
