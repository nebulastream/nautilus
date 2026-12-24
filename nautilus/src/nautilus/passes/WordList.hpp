#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <iterator>
#include <vector>

namespace nautilus::passes {

/// The `extra` list of an instruction that a pass edits: a vector of words that keeps up to six of them in the object,
/// which is enough for a call with three arguments, a `br` with five and a `condbr` with two. A pass copies and moves
/// every instruction of a function, so that most of them come without an allocation matters.
class WordList {
public:
	using value_type = uint32_t;
	using iterator = uint32_t*;
	using const_iterator = const uint32_t*;

	WordList() = default;
	WordList(std::initializer_list<uint32_t> words) {
		assign(words.begin(), words.end());
	}
	WordList(const std::vector<uint32_t>& words) { // NOLINT(google-explicit-constructor)
		assign(words.begin(), words.end());
	}
	WordList(const WordList& other) {
		assign(other.begin(), other.end());
	}
	WordList(WordList&& other) noexcept {
		take(other);
	}
	WordList& operator=(const WordList& other) {
		if (this != &other) {
			assign(other.begin(), other.end());
		}
		return *this;
	}
	WordList& operator=(WordList&& other) noexcept {
		if (this != &other) {
			release();
			take(other);
		}
		return *this;
	}
	~WordList() {
		release();
	}

	[[nodiscard]] size_t size() const {
		return size_;
	}
	[[nodiscard]] bool empty() const {
		return size_ == 0;
	}
	[[nodiscard]] uint32_t* data() {
		return capacity_ == InlineWords ? words_.here : words_.heap;
	}
	[[nodiscard]] const uint32_t* data() const {
		return capacity_ == InlineWords ? words_.here : words_.heap;
	}
	uint32_t& operator[](size_t i) {
		return data()[i];
	}
	const uint32_t& operator[](size_t i) const {
		return data()[i];
	}
	iterator begin() {
		return data();
	}
	iterator end() {
		return data() + size_;
	}
	[[nodiscard]] const_iterator begin() const {
		return data();
	}
	[[nodiscard]] const_iterator end() const {
		return data() + size_;
	}

	void clear() {
		size_ = 0;
	}
	void reserve(size_t count) {
		if (count > capacity_) {
			const auto capacity = static_cast<uint32_t>(std::max<size_t>(count, size_t(capacity_) * 2));
			auto* heap = new uint32_t[capacity];
			std::copy(begin(), end(), heap);
			release();
			words_.heap = heap;
			capacity_ = capacity;
		}
	}
	template <class It>
	void assign(It first, It last) {
		clear();
		insert(end(), first, last);
	}
	void push_back(uint32_t word) {
		reserve(size_t(size_) + 1);
		data()[size_++] = word;
	}
	iterator insert(const_iterator at, uint32_t word) {
		return insert(at, &word, &word + 1);
	}
	/// The words must not be those of this list.
	template <class It>
	iterator insert(const_iterator at, It first, It last) {
		const auto offset = at - data();
		const auto count = static_cast<uint32_t>(std::distance(first, last));
		reserve(size_t(size_) + count);
		std::copy_backward(data() + offset, data() + size_, data() + size_ + count);
		std::copy(first, last, data() + offset);
		size_ += count;
		return data() + offset;
	}
	iterator erase(const_iterator at) {
		const auto offset = at - data();
		std::copy(data() + offset + 1, data() + size_, data() + offset);
		--size_;
		return data() + offset;
	}

private:
	static constexpr uint32_t InlineWords = 6;

	void release() {
		if (capacity_ != InlineWords) {
			delete[] words_.heap;
			capacity_ = InlineWords;
		}
	}
	/// Takes the words of `other`, which is left empty; this list holds no memory.
	void take(WordList& other) {
		words_ = other.words_;
		size_ = other.size_;
		capacity_ = other.capacity_;
		other.size_ = 0;
		other.capacity_ = InlineWords;
	}

	union Words {
		uint32_t here[InlineWords];
		uint32_t* heap;
	} words_ {};
	uint32_t size_ = 0;
	uint32_t capacity_ = InlineWords; ///< `InlineWords`: the words are in the object
};

} // namespace nautilus::passes
