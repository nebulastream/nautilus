#pragma once

#include "nautilus/std/heap_object.h"
#include "nautilus/std/string_view.h"
#include "nautilus/val_ptr.hpp"
#include <string>

namespace nautilus {
template <class CharT, class Traits>
class val<std::basic_string<CharT, Traits>> : detail::HeapObject<std::basic_string<CharT, Traits>> {
	using owner = detail::HeapObject<std::basic_string<CharT, Traits>>;
	using owner::data_ptr;
	using base_type = std::basic_string<CharT, Traits>;
	using value_type = typename base_type::value_type;
	using size_type = typename base_type::size_type;
	using const_reference = typename base_type::const_reference;
	using iterator = typename base_type::iterator;
	using const_iterator = typename base_type::const_iterator;
	using reference = typename base_type::reference;
	using pointer = typename base_type::pointer;
	using const_pointer = typename base_type::const_pointer;

public:
	val() : owner(invoke(+[]() -> base_type* { return new base_type(); })) {
	}
	/// Takes ownership of the string: it is deleted with this object, unless release() gives it back.
	val(const val<std::basic_string<CharT, Traits>*>& str) : owner(str) {
	}
	val(const val<const CharT*>& s) : owner(invoke(+[](const CharT* s) -> base_type* { return new base_type(s); }, s)) {
	}

	val(const CharT* s) : val(val<const CharT*>(s)) {
	}

	val<CharT> at(const val<size_type>& pos) {
		return invoke(+[](base_type* ptr, size_type p) -> CharT { return ptr->at(p); }, data_ptr, pos);
	}

	/**
	 * Returns a reference to the character at specified location pos if pos < size(),
	 * or a reference to CharT() if pos == size().
	 * No bounds checking is performed.
	 * If pos > size(), the behavior is undefined.
	 */
	val<CharT> operator[](const val<size_type>& pos) {
		return invoke(+[](base_type* ptr, size_type p) noexcept -> CharT { return ptr->operator[](p); }, data_ptr, pos);
	}

	val<CharT> front() {
		return invoke(+[](base_type* ptr) noexcept -> CharT { return ptr->front(); }, data_ptr);
	}

	val<CharT> back() {
		return invoke(+[](base_type* ptr) noexcept -> CharT { return ptr->back(); }, data_ptr);
	}

	val<CharT*> data() {
		return invoke(+[](base_type* ptr) noexcept -> CharT* { return ptr->data(); }, data_ptr);
	}

	/**
	 * Returns a pointer to a null-terminated character array with data equivalent to those stored in the string.
	 * The pointer is such that the range [c_str(), c_str() + size()]
	 * is valid and the values in it correspond to the values stored in the string with an additional null
	 * character after the last position.
	 */
	val<const CharT*> c_str() const {
		return invoke(+[](base_type* ptr) noexcept -> const CharT* { return ptr->c_str(); }, data_ptr);
	}

	operator val<std::basic_string_view<CharT, Traits>>() const {
		// with the size, as the string may contain null characters
		return val<std::basic_string_view<CharT, Traits>>(c_str(), size());
	}

	val<bool> empty() const {
		return invoke(+[](base_type* ptr) noexcept -> bool { return ptr->empty(); }, data_ptr);
	}

	/**
	 * Returns the number of CharT elements in the string, i.e. std::distance(begin(), end()).
	 * @return
	 */
	val<size_type> size() const {
		return invoke(+[](base_type* ptr) noexcept -> size_type { return ptr->size(); }, data_ptr);
	}

	/**
	 * Returns the number of CharT elements in the string, i.e. std::distance(begin(), end()).
	 * @return
	 */
	val<size_type> length() const {
		return invoke(+[](base_type* ptr) noexcept -> size_type { return ptr->length(); }, data_ptr);
	}

	/**
	 * Returns the maximum number of characters
	 * @return
	 */
	val<size_type> max_size() const {
		return invoke(+[](base_type* ptr) noexcept -> size_type { return ptr->max_size(); }, data_ptr);
	}

	/**
	 * Informs a std::basic_string object of a planned change in size, so that it can manage the storage allocation
	 * appropriately.
	 * @param new_cap
	 */
	void reserve(const val<size_type>& new_cap) const {
		return invoke(+[](base_type* ptr, size_type s) -> void { return ptr->reserve(s); }, data_ptr, new_cap);
	}

	/**
	 * Returns the number of characters that can be held in currently allocated storage.
	 * @return
	 */
	val<size_type> capacity() const {
		return invoke(+[](base_type* ptr) noexcept -> size_type { return ptr->capacity(); }, data_ptr);
	}

	/**
	 * Removes all characters from the string as if by executing erase(begin(), end()).
	 * All pointers, references, and iterators are invalidated.
	 * @return
	 */
	void clear() const {
		invoke(+[](base_type* ptr) noexcept -> void { ptr->clear(); }, data_ptr);
	}

	/**
	 * Inserts characters into the string.
	 */
	auto& insert(const val<size_type>& index, const val<size_type>& count, const val<CharT>& ch) const {
		invoke(
		    +[](base_type* ptr, size_type index, size_type count, CharT ch) -> void { ptr->insert(index, count, ch); },
		    data_ptr, index, count, ch);
		return *this;
	}

	/**
	 * Inserts characters into the string.
	 */
	auto& insert(const val<size_type>& index, const val<const CharT*>& s) const {
		invoke(
		    +[](base_type* ptr, size_type index, const CharT* s) -> void { ptr->insert(index, s); }, data_ptr, index,
		    s);
		return *this;
	}

	/**
	 * Appends additional characters to the string.
	 */
	auto& append(const val<size_type>& count, const val<CharT>& ch) {
		invoke(+[](base_type* ptr, size_type count, CharT ch) -> void { ptr->append(count, ch); }, data_ptr, count, ch);
		return *this;
	}

	/**
	 * Appends additional characters to the string.
	 */
	auto& append(val<std::basic_string<CharT, Traits>>& str) {
		invoke(+[](base_type* ptr, base_type* other) -> void { ptr->append(*other); }, data_ptr, str.data_ptr);
		return *this;
	}

	/**
	 * Appends additional characters to the string.
	 */
	auto& append(const val<std::basic_string<CharT, Traits>>& str, const val<size_type>& pos,
	             const val<size_type>& count) {
		invoke(
		    +[](base_type* ptr, base_type* other, size_type pos, size_type count) -> void {
			    ptr->append(*other, pos, count);
		    },
		    data_ptr, str.data_ptr, pos, count);
		return *this;
	}

	/**
	 * Appends the characters of str from the position pos to its end. (With a pointer instead of a string, the second
	 * argument is the number of characters.)
	 */
	auto& append(const val<std::basic_string<CharT, Traits>>& str, const val<size_type>& pos) {
		invoke(
		    +[](base_type* ptr, base_type* other, size_type pos) -> void { ptr->append(*other, pos); }, data_ptr,
		    str.data_ptr, pos);
		return *this;
	}

	/**
	 * Appends additional characters to the string.
	 */
	auto& append(const val<CharT*>& s, const val<size_type>& count) {
		invoke(+[](base_type* ptr, CharT* s, size_type count) -> void { ptr->append(s, count); }, data_ptr, s, count);
		return *this;
	}

	/**
	 * Appends additional characters to the string.
	 */
	auto& append(const val<const CharT*>& s) {
		invoke(+[](base_type* ptr, const CharT* s) -> void { ptr->append(s); }, data_ptr, s);
		return *this;
	}

	/**
	 * Appends additional characters to the string.
	 */
	auto& operator+=(const val<std::basic_string<CharT, Traits>>& str) {
		invoke(+[](base_type* ptr, base_type* s) -> void { ptr->operator+=(*s); }, data_ptr, str.data_ptr);
		return *this;
	}

	/**
	 * Appends additional characters to the string.
	 */
	auto& operator+=(const val<const CharT*>& s) {
		invoke(+[](base_type* ptr, const CharT* s) -> void { ptr->operator+=(s); }, data_ptr, s);
		return *this;
	}

	auto& operator+=(const val<CharT*>& s) {
		invoke(+[](base_type* ptr, const CharT* s) -> void { ptr->operator+=(s); }, data_ptr, s);
		return *this;
	}

	auto& operator+=(const CharT* s) {
		return this->operator+=(val<const CharT*>(s));
	}

	/**
	 * Copies a substring [pos, pos + count) to character string pointed to by dest. If the requested substring lasts
	 * past the end of the string, or if count == npos, the copied substring is [pos, size()).
	 */
	val<size_type> copy(const val<CharT*>& dest, const val<size_type>& count, const val<size_type>& pos = 0) {
		return invoke(
		    +[](base_type* ptr, CharT* dest, size_type count, size_type pos) -> size_type {
			    return ptr->copy(dest, count, pos);
		    },
		    data_ptr, dest, count, pos);
	}

	val<base_type*> release() {
		auto ptr = std::move(data_ptr);
		data_ptr = nullptr;
		return ptr;
	}
};

} // namespace nautilus
