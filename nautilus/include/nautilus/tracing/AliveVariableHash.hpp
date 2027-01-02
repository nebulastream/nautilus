#pragma once

#include "nautilus/config.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <vector>

namespace nautilus::tracing {

// The bookkeeping that every tracer keeps per scope: the static variables that go into a snapshot and the alive
// variables (with their reference counts) that go into it too.

struct StaticVarHolder {
	explicit StaticVarHolder(const void* ptr, size_t size) : ptr(ptr), size(size) {
	}

private:
	const void* ptr;
	size_t size;
	friend uint64_t hashStaticVector(const std::vector<StaticVarHolder>& data);
	friend size_t getStaticVarValue(const StaticVarHolder& holder);
};

/// The bytes of a static variable of a size that no integer has. Out of line: its loop would keep the caller from
/// holding the value of the common sizes in a register.
__attribute__((noinline)) inline uint64_t bytesOfStaticVar(const void* ptr, size_t size) {
	uint64_t value = 0;
	std::memcpy(&value, ptr, size);
	return value;
}

/// The hash of the values of the static variables that are alive. Inline: it runs for every traced operation, and the
/// common sizes of a static variable are read without a call to memcpy.
inline uint64_t hashStaticVector(const std::vector<StaticVarHolder>& data) {
	constexpr uint64_t fnvPrime = 0x100000001b3;
	const auto load = []<typename T>(T value, const void* ptr) -> uint64_t {
		std::memcpy(&value, ptr, sizeof(T));
		return value;
	};
	uint64_t hash = 0xcbf29ce484222325;
	for (const auto& entry : data) {
		uint64_t value;
		if (entry.size == 4) {
			value = load(uint32_t {}, entry.ptr);
		} else if (entry.size == 8) {
			value = load(uint64_t {}, entry.ptr);
		} else if (entry.size == 1) {
			value = load(uint8_t {}, entry.ptr);
		} else {
			value = bytesOfStaticVar(entry.ptr, entry.size);
		}
		hash ^= value;
		hash *= fnvPrime;
	}
	return hash;
}

inline size_t getStaticVarValue(const StaticVarHolder& holder) {
	size_t result = 0;
	std::memcpy(&result, holder.ptr, holder.size);
	return result;
}

/**
 * @brief Efficiently tracks reference counts and computes an incremental hash of alive variables.
 *
 * ValueRefs are dense small integers (the tracer's value counter is a plain incrementing
 * counter), so reference counts are stored in a vector indexed by id rather than a hash map.
 * The hash reflects both which variables are alive and their reference counts, updated
 * incrementally in O(1) time.
 *
 * Implementation details:
 * - The hash is the sum of a mixed value for every reference, so that it covers both the ID and the number of
 *   references and is updated in O(1) time, in any order
 * - Uses a growable vector indexed by id - no allocation on increment/decrement beyond
 *   the amortized growth needed to cover the highest id seen so far
 * - A separate alive-count is maintained so size() stays O(1) even though zero-count
 *   entries are not removed from the vector
 *
 * Performance characteristics:
 * - increment(): O(1) amortized - vector index, mix() and an addition
 * - decrement(): O(1) - vector index, mix() and a subtraction
 * - hash(): O(1) - returns cached value
 * - size(): O(1) - returns cached alive count
 *
 * @note Changed from a hash map (which erased entries to bound its size) to a vector indexed
 * by ValueRef. This trades peak-alive-sized memory for maxRef-sized memory in exchange for
 * removing the malloc/free pair that the map's insert/erase pair cost per traced value.
 */
class AliveVariableHash {
#ifdef ENABLE_IMPLICIT_TRACING
	static constexpr bool INCREMENTAL = true;
#else
	// Only a function with native branches has a snapshot per operation. Without them the hash is hardly ever asked
	// for, and keeping it up to date would be most of what an update costs in the code of the user.
	static constexpr bool INCREMENTAL = false;
#endif
	static constexpr uint64_t HASH_MULTIPLIER = 0x9e3779b97f4a7c15; // Golden ratio constant for good mixing

	/// What one reference to @p id adds to the hash. Two sets of references with the same hash are one state for the
	/// tracer, which then merges paths that differ. So no step may be left out that keeps this from being linear: with
	/// `id * constant` two references to 5 are one to 10.
	static constexpr uint64_t mix(uint32_t id) {
		uint64_t h = id * HASH_MULTIPLIER + 0xC2B2AE3D27D4EB4Full;
		h ^= h >> 32;
		h *= 0xC2B2AE3D27D4EB4Full;
		return h ^ (h >> 29);
	}

	std::vector<uint32_t> counts;
	// The entries from here on are zero: nothing incremented them since the last reset. The table itself keeps the size
	// the largest trace of the thread needed, which says nothing about the current one.
	size_t top = 0;
	size_t aliveCount = 0;
	uint64_t alive_hash = 0;

	// Out of line so that the inline increment stays small. In steps, so that it is not called for every new ref.
	__attribute__((noinline)) void raiseTop(uint32_t id) {
		constexpr size_t STEP = 64;
		top = static_cast<size_t>(id) + STEP;
		if (top > counts.size()) {
			counts.resize(top, 0);
		}
	}

	void add(uint32_t id) noexcept {
		if constexpr (INCREMENTAL) {
			alive_hash += mix(id);
		}
		aliveCount += counts[id]++ == 0;
	}

public:
	/**
	 * @brief Default constructor. No initialization needed as counts are zero-initialized.
	 */
	AliveVariableHash() = default;

	/**
	 * @brief Increments the reference count for a variable and updates the hash.
	 *
	 * @param id Variable identifier (32-bit value)
	 */
	inline void increment(uint32_t id) noexcept {
		if (__builtin_expect(id >= top, 0)) {
			raiseTop(id);
		}
		add(id);
	}

	/**
	 * @brief `increment` if the table has an entry for @p id; false (and nothing changed) if it does not.
	 * The inline fast path of taking a value, which saves no registers for growing the table.
	 */
	inline bool tryIncrement(uint32_t id) noexcept {
		if (id >= top) [[unlikely]] {
			return false;
		}
		add(id);
		return true;
	}

	/**
	 * @brief Decrements the reference count of @p id if it is alive; false (and nothing changed) if it is not.
	 * The inline fast path of a value's release: the caller falls back to the tracer's own logic on false.
	 */
	inline bool tryDecrement(uint32_t id) noexcept {
		if (id >= top || counts[id] == 0) {
			return false;
		}
		if constexpr (INCREMENTAL) {
			alive_hash -= mix(id);
		}
		aliveCount -= --counts[id] == 0;
		return true;
	}

	/**
	 * @brief Decrements the reference count for a variable and updates the hash.
	 *
	 * @param id Variable identifier (32-bit value), previously passed to increment()
	 */
	inline void decrement(uint32_t id) noexcept {
		// Releasing a ref this scope never took is legitimate and must not underflow.
		// A scope's environment is reset between exploration passes (resume()), but a
		// C++ val<T> can outlive the pass that created it -- a std::optional or vector
		// declared outside a region() and written inside it holds its ref into the next
		// pass, and releases it there. The count for that ref is already zero, and there
		// is nothing to give back. Underflowing here used to be masked by reset()
		// unconditionally refilling the vector; it no longer is, and the invariant that
		// aliveCount equals the number of non-zero entries is what reset() and
		// forEachAlive now rely on to stay O(1).
		tryDecrement(id);
	}

	/**
	 * @brief Returns the current hash value representing the state of alive variables.
	 *
	 * The hash reflects both which variables have non-zero reference counts and the
	 * magnitude of those counts. This value is maintained incrementally and can be
	 * retrieved in O(1) time, except in a build without ENABLE_IMPLICIT_TRACING, which computes the same value here.
	 *
	 * @return 64-bit hash value representing current variable state
	 */
	inline uint64_t hash() const noexcept {
		if constexpr (!INCREMENTAL) {
			uint64_t sum = 0;
			forEachAlive([&sum](uint32_t id, uint32_t count) { sum += mix(id) * count; });
			return sum;
		}
		return alive_hash;
	}

	/**
	 * @brief Returns the number of currently-alive variables (non-zero reference count).
	 * @return Number of currently-alive variables
	 */
	inline size_t size() const noexcept {
		return aliveCount;
	}

	/**
	 * @brief Returns whether @p id currently has a non-zero reference count.
	 */
	inline bool isAlive(uint32_t id) const noexcept {
		return id < top && counts[id] != 0;
	}

	/**
	 * @brief Invokes @p fn(id, count) for every currently-alive variable.
	 *
	 * Used at a region boundary, to hand the region's still-alive refs over to the
	 * enclosing scope (see docs/region.md). Nothing being alive is the overwhelmingly
	 * common case there, and ids are global and dense, so the scan would otherwise be
	 * linear in the highest ref the *whole* trace has reached -- paid once per region,
	 * which is quadratic over a function built out of many regions. Both the empty
	 * early-out and the alive-count countdown below exist to keep that off the profile.
	 */
	template <typename F>
	inline void forEachAlive(F&& fn) const {
		if (aliveCount == 0) {
			return;
		}
		size_t remaining = aliveCount;
		for (size_t id = 0; id < counts.size() && remaining > 0; id++) {
			if (counts[id] != 0) {
				--remaining;
				fn(static_cast<uint32_t>(id), counts[id]);
			}
		}
	}

	/**
	 * @brief Resets all reference counts and hash to initial state.
	 *
	 * Zeroes every slot in the backing vector rather than shrinking it, so the vector's
	 * capacity - and thus the highest id it can hold without reallocating - is retained
	 * across trace iterations.
	 */
	inline void reset() noexcept {
		// aliveCount is by construction the number of non-zero entries, so when it is
		// zero every slot is already zero and the fill is pure cost. That is the normal
		// state at the end of a pass -- the traced body returned, so its val<T>s were
		// destructed -- and the fill is linear in the highest ref seen, paid once per
		// pass of every scope.
		if (aliveCount != 0) {
			// What is left is mostly the value a scope wrote to a variable declared outside it, one of the last refs:
			// look for the live entries from the end. The fill takes over after an eighth of the table, so that an
			// old ref costs little more than the fill alone.
			size_t i = top;
			for (const size_t stop = i - i / 8; i > stop && aliveCount != 0; --i) {
				aliveCount -= counts[i - 1] != 0 ? 1 : 0;
				counts[i - 1] = 0;
			}
			if (aliveCount != 0) {
				std::fill(counts.begin(), counts.begin() + static_cast<std::ptrdiff_t>(i), 0);
				aliveCount = 0;
			}
		}
		top = 0;
		alive_hash = 0;
	}
};

} // namespace nautilus::tracing
