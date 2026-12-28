#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <memory>
#include <type_traits>
#include <utility>

namespace nautilus::tracing::nirtrace {

/// A growing list of record or block ids that holds the first few in place. A trace has two per block, and most blocks
/// (the arms and the exit of a branch) hold a handful of records and one or two predecessors, so with `std::vector` the
/// allocations of these lists were a quarter of what tracing an explicit `If` costs. As large as a `std::vector`.
class RecordList {
public:
	static constexpr uint32_t INLINE_CAPACITY = 4;

	RecordList() = default;
	RecordList(RecordList&& other) noexcept {
		take(other);
	}
	RecordList& operator=(RecordList&& other) noexcept {
		if (this != &other) {
			release();
			take(other);
		}
		return *this;
	}
	RecordList(const RecordList&) = delete;
	RecordList& operator=(const RecordList&) = delete;
	~RecordList() {
		release();
	}

	[[nodiscard]] uint32_t* begin() {
		return isInline() ? inline_ : heap_;
	}
	[[nodiscard]] uint32_t* end() {
		return begin() + size_;
	}
	[[nodiscard]] const uint32_t* begin() const {
		return isInline() ? inline_ : heap_;
	}
	[[nodiscard]] const uint32_t* end() const {
		return begin() + size_;
	}
	[[nodiscard]] size_t size() const {
		return size_;
	}
	[[nodiscard]] size_t capacity() const {
		return capacity_;
	}
	[[nodiscard]] bool empty() const {
		return size_ == 0;
	}
	[[nodiscard]] bool isInline() const {
		return capacity_ == INLINE_CAPACITY;
	}
	uint32_t operator[](size_t index) const {
		return begin()[index];
	}
	[[nodiscard]] uint32_t front() const {
		return begin()[0];
	}
	[[nodiscard]] uint32_t back() const {
		return begin()[size_ - 1];
	}

	/// Makes room for another entry.
	void makeRoom() {
		if (size_ == capacity_) {
			grow(size_ + 1);
		}
	}
	void push_back(uint32_t id) {
		if (size_ == capacity_) [[unlikely]] {
			grow(size_ + 1);
		}
		push_back_unchecked(id);
	}
	/// The list must have room for it.
	void push_back_unchecked(uint32_t id) {
		begin()[size_++] = id;
	}
	void pop_back() {
		--size_;
	}
	/// Keeps the capacity, as the other ways to shrink do.
	void clear() {
		size_ = 0;
	}
	/// Drops the entries from @p size on.
	void truncate(size_t size) {
		size_ = static_cast<uint32_t>(size);
	}
	/// Appends the entries of @p first to @p last, which are not of this list.
	void append(const uint32_t* first, const uint32_t* last) {
		const auto count = static_cast<uint32_t>(last - first);
		if (size_ + count > capacity_) {
			grow(size_ + count);
		}
		std::copy(first, last, end());
		size_ += count;
	}

private:
	void take(RecordList& other) noexcept {
		size_ = other.size_;
		capacity_ = other.capacity_;
		if (other.isInline()) {
			std::copy_n(other.inline_, INLINE_CAPACITY, inline_);
		} else {
			heap_ = other.heap_;
		}
		other.size_ = 0;
		other.capacity_ = INLINE_CAPACITY;
	}
	void release() noexcept {
		if (!isInline()) {
			delete[] heap_;
		}
	}
	__attribute__((noinline)) void grow(uint32_t needed) {
		const uint32_t capacity = std::max({needed, capacity_ * 2, 16u});
		auto* memory = new uint32_t[capacity];
		std::copy(begin(), end(), memory);
		release();
		heap_ = memory;
		capacity_ = capacity;
	}

	uint32_t size_ = 0;
	uint32_t capacity_ = INLINE_CAPACITY; // the entries are in place exactly while it has this value
	union {
		uint32_t inline_[INLINE_CAPACITY] = {};
		uint32_t* heap_;
	};
};

/// The part of `std::vector` that the tables of the records need. Its growth is not a part of `push_back`: the tracer
/// checks once per record that all tables have room, so that recording one saves no registers for a reallocation.
template <class T>
class RecordTable {
	static_assert(std::is_trivially_copyable_v<T>);

public:
	[[nodiscard]] const T* begin() const {
		return data_.get();
	}
	[[nodiscard]] const T* end() const {
		return data_.get() + size_;
	}
	[[nodiscard]] size_t size() const {
		return size_;
	}
	[[nodiscard]] size_t capacity() const {
		return capacity_;
	}
	T& operator[](size_t index) {
		return data_[index];
	}
	const T& operator[](size_t index) const {
		return data_[index];
	}
	/// The table must have room for it.
	void push_back(const T& value) {
		data_[size_++] = value;
	}
	/// This table with room for @p capacity entries, which are at least those it has.
	[[nodiscard]] RecordTable copyWithCapacity(size_t capacity) const {
		RecordTable copy;
		copy.data_ = std::make_unique_for_overwrite<T[]>(capacity);
		copy.size_ = size_;
		copy.capacity_ = capacity;
		std::copy(begin(), end(), copy.data_.get());
		return copy;
	}
	/// Drops the entries from @p size on, and keeps the capacity.
	void truncate(size_t size) {
		size_ = size;
	}

private:
	std::unique_ptr<T[]> data_;
	size_t size_ = 0;
	size_t capacity_ = 0;
};

} // namespace nautilus::tracing::nirtrace
