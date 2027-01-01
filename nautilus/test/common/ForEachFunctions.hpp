#pragma once

// Ranges whose length is only known when the compiled code runs, for the tests of `ForEach`.

#include "nautilus/val.hpp"
#include "nautilus/val_ptr.hpp"
#include <cstdint>

namespace nautilus::testing {

/// @p size values in a row. The end is a type of its own, as for a range that only knows how much is left.
class Column {
public:
	struct Sentinel {
		val<int64_t> size;
	};

	class Iterator {
	public:
		Iterator(const val<int64_t*>& data, const val<int64_t>& position) : position(position), data(data) {
		}
		val<int64_t> operator*() const {
			return data[position];
		}
		Iterator& operator++() {
			position = position + 1;
			return *this;
		}
		val<bool> operator!=(const Sentinel& end) const {
			return position < end.size;
		}

		val<int64_t> position;

	private:
		val<int64_t*> data;
	};

	Column(const val<int64_t*>& data, const val<int64_t>& size) : data(data), size(size) {
	}
	[[nodiscard]] Iterator begin() const {
		return Iterator(data, 0);
	}
	[[nodiscard]] Sentinel end() const {
		return Sentinel {size};
	}

private:
	val<int64_t*> data;
	val<int64_t> size;
};

struct ListNode {
	int64_t value;
	ListNode* next;
};

/// A linked list, whose `begin` and `end` are found by their argument.
struct List {
	val<ListNode*> head;
};

class ListIterator {
public:
	explicit ListIterator(const val<ListNode*>& node) : node(node) {
	}
	val<ListNode*> operator*() const {
		return node;
	}
	ListIterator& operator++() {
		node = node.get(&ListNode::next);
		return *this;
	}
	val<bool> operator!=(const ListIterator& other) const {
		return node != other.node;
	}

private:
	val<ListNode*> node;
};

inline ListIterator begin(const List& list) {
	return ListIterator(list.head);
}
inline ListIterator end(const List&) {
	return ListIterator(val<ListNode*>(nullptr));
}

} // namespace nautilus::testing
