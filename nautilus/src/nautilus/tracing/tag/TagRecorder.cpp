#include "TagRecorder.hpp"
#include "nautilus/tracing/exceptions/TagCreationException.hpp"
#include <algorithm>
#ifndef __EMSCRIPTEN__
#include <execinfo.h>
#endif

namespace nautilus::tracing {

#pragma GCC diagnostic ignored "-Wframe-address"

TagRecorder::TagRecorder(common::Arena& arena) : arena(arena) {
#ifdef __EMSCRIPTEN__
	useBuiltinTagCreation = false;
#else
	useBuiltinTagCreation = __builtin_return_address(1) != nullptr;
#endif
}

void TagRecorder::setRoot(const void* frame, const void* returnAddress) {
	rootFrame = frame;
	rootAddress = reinterpret_cast<TagAddress>(returnAddress);
}

// Walks the frame-pointer chain, which -fno-omit-frame-pointer guarantees: frame[0] is the frame of the caller and
// frame[1] the return address, on x86-64 (SysV) as on AArch64 (AAPCS64).
const Tag* TagRecorder::createTag() {
	auto** const first = static_cast<void**>(__builtin_frame_address(0));
	Tag* tag = last != nullptr ? last->next : nullptr;
	if (tag != nullptr && useBuiltinTagCreation) {
		// The stack is that of `tag` if it has the same return addresses up to the root. While they are the same, each
		// frame has a caller, as it had when the tag was made.
		const auto* expected = tag->stack();
		for (auto** frame = first; reinterpret_cast<TagAddress>(frame[1]) == *expected;) {
			frame = static_cast<void**>(frame[0]);
			++expected;
			if (frame == rootFrame) {
				if (*expected != 0) {
					break;
				}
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

#ifdef __EMSCRIPTEN__
// WebAssembly keeps the return addresses outside of the memory of the program, so an operation has no tag.
size_t TagRecorder::backtraceStack(TagAddress* /*stack*/) const {
	throw TagCreationException("C++ functions cannot be traced in WebAssembly, which gives a program no access to its "
	                           "call stack. Build the function with the C API (docs/c-api.md).");
}
#else
size_t TagRecorder::backtraceStack(TagAddress* stack) const {
	const auto count = static_cast<size_t>(backtrace(reinterpret_cast<void**>(stack), MAX_TAG_SIZE));
	const auto depth = static_cast<size_t>(std::find(stack, stack + count, rootAddress) - stack);
	if (depth == count) {
		stackTooDeep();
	}
	return depth;
}
#endif

__attribute__((noinline)) Tag* TagRecorder::find(void** frame) {
	TagAddress stack[MAX_TAG_SIZE + 1];
	size_t depth = 0;
	uint64_t hash = 0;
	const auto mix = [&](TagAddress address) {
		hash = (hash ^ address) * 0x9E3779B97F4A7C15ull;
	};
	if (useBuiltinTagCreation) [[likely]] {
		do {
			if (depth == MAX_TAG_SIZE || frame == nullptr) {
				stackTooDeep();
			}
			const auto address = reinterpret_cast<TagAddress>(frame[1]);
			mix(address);
			stack[depth++] = address;
			frame = static_cast<void**>(frame[0]);
		} while (frame != rootFrame);
	} else {
		depth = backtraceStack(stack);
		std::for_each(stack, stack + depth, mix);
	}
	stack[depth] = 0;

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
	auto* copy = reinterpret_cast<TagAddress*>(tag + 1);
	for (size_t i = 0; i <= depth; ++i) {
		copy[i] = stack[i];
	}
	table[slot] = tag;
	++size;
	return tag;
}

void TagRecorder::grow() {
	const std::span<Tag*> old(table, capacity);
	const auto grown = std::max<size_t>(64, capacity * 4);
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
