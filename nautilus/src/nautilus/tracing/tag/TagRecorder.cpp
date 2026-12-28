#include "TagRecorder.hpp"
#include "nautilus/tracing/exceptions/TagCreationException.hpp"
#include <algorithm>
#include <execinfo.h>

namespace nautilus::tracing {

#pragma GCC diagnostic ignored "-Wframe-address"

TagRecorder::TagRecorder(TagAddress startAddress, common::Arena& arena) : startAddress(startAddress), arena(arena) {
	useBuiltinTagCreation = __builtin_return_address(1) != nullptr;
}

// Walks the frame-pointer chain, which -fno-omit-frame-pointer guarantees: frame[0] is the frame of the caller and
// frame[1] the return address, on x86-64 (SysV) as on AArch64 (AAPCS64).
const Tag* TagRecorder::createTag() {
	auto** const first = static_cast<void**>(__builtin_frame_address(0));
	Tag* tag = last != nullptr ? last->next : nullptr;
	if (tag != nullptr && useBuiltinTagCreation) {
		// the stack is that of `tag` if every return address up to the root is the same
		const auto* expected = tag->stack();
		for (auto** frame = first; frame != nullptr; frame = static_cast<void**>(frame[0]), ++expected) {
			if (reinterpret_cast<TagAddress>(frame[1]) != *expected) {
				break;
			}
			if (*expected == startAddress) {
				return last = tag;
			}
		}
	}
	tag = find(first);
	if (last != nullptr) {
		last->next = tag;
	}
	return last = tag;
}

namespace {
[[noreturn]] void stackTooDeep() {
	throw TagCreationException("Stack is too deep. This could indicate the use "
	                           "of recursive control-flow,"
	                           " which is not supported in Nautilus code.");
}
} // namespace

__attribute__((noinline)) Tag* TagRecorder::find(void** frame) {
	TagAddress stack[MAX_TAG_SIZE + 1];
	size_t depth = 0;
	if (useBuiltinTagCreation) {
		while ((stack[depth] = reinterpret_cast<TagAddress>(frame[1])) != startAddress) {
			frame = static_cast<void**>(frame[0]);
			if (++depth > MAX_TAG_SIZE || frame == nullptr) {
				stackTooDeep();
			}
		}
	} else {
		const auto count = static_cast<size_t>(backtrace(reinterpret_cast<void**>(stack), MAX_TAG_SIZE));
		while (depth < count && stack[depth] != startAddress) {
			++depth;
		}
		if (depth == count) {
			stackTooDeep();
		}
	}
	uint64_t hash = 0;
	for (size_t i = 0; i < depth; ++i) {
		hash = (hash ^ stack[i]) * 0x9E3779B97F4A7C15ull;
	}

	if (size * 2 >= capacity) {
		grow();
	}
	size_t slot = (hash >> 32) & (capacity - 1);
	for (; table[slot] != nullptr; slot = (slot + 1) & (capacity - 1)) {
		auto* tag = table[slot];
		if (tag->hash == hash && tag->depth == depth && std::equal(stack, stack + depth, tag->stack())) {
			return tag;
		}
	}
	// aligned to 16 bytes for the TagMap, which hashes the address without its last four bits
	auto* tag = static_cast<Tag*>(arena.allocate(sizeof(Tag) + (depth + 1) * sizeof(TagAddress), 16));
	*tag = Tag {hash, depth, nullptr};
	std::copy_n(stack, depth + 1, reinterpret_cast<TagAddress*>(tag + 1));
	table[slot] = tag;
	++size;
	return tag;
}

void TagRecorder::grow() {
	const std::span<Tag*> old(table, capacity);
	const auto grown = std::max<size_t>(16, capacity * 4);
	table = static_cast<Tag**>(arena.allocate(grown * sizeof(Tag*), alignof(Tag*)));
	capacity = grown; // only now, since the arena may throw
	std::fill_n(table, capacity, nullptr);
	for (auto* tag : old) {
		if (tag != nullptr) {
			size_t slot = (tag->hash >> 32) & (capacity - 1);
			while (table[slot] != nullptr) {
				slot = (slot + 1) & (capacity - 1);
			}
			table[slot] = tag;
		}
	}
}

} // namespace nautilus::tracing
