#include "TagRecorder.hpp"
#include "nautilus/tracing/exceptions/TagCreationException.hpp"
#include <algorithm>
#ifndef __EMSCRIPTEN__
#include <execinfo.h>
#endif

namespace nautilus::tracing {

#pragma GCC diagnostic ignored "-Wframe-address"

TagRecorder::TagRecorder(common::Arena& arena, uint32_t id) : arena(arena), id(id) {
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
	tag = makeTag(first);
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
	                           "call stack. Build the function with the C API (docs/wasm-engine.md).");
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

__attribute__((noinline)) Tag* TagRecorder::makeTag(void** frame) {
	// written in place: the depth is known only at the end of the walk
	constexpr size_t MAX_SIZE = sizeof(Tag) + (MAX_TAG_SIZE + 1) * sizeof(TagAddress);
	auto* tag = static_cast<Tag*>(arena.allocate(MAX_SIZE, alignof(Tag)));
	auto* const stack = reinterpret_cast<TagAddress*>(tag + 1);
	auto* end = stack;
	uint64_t hash = id;
	const auto mix = [&](TagAddress address) {
		hash = (hash ^ address) * 0x9E3779B97F4A7C15ull;
	};
	if (useBuiltinTagCreation) [[likely]] {
		const auto* const root = rootFrame;
		do {
			if (end == stack + MAX_TAG_SIZE || frame == nullptr) {
				arena.endAt(tag);
				stackTooDeep();
			}
			const auto address = reinterpret_cast<TagAddress>(frame[1]);
			mix(address);
			*end++ = address;
			frame = static_cast<void**>(frame[0]);
		} while (static_cast<const void*>(frame) != root);
	} else {
		end = stack + backtraceStack(stack);
		std::for_each(stack, end, mix);
	}
	*end = 0;
	arena.endAt(end + 1);
	*tag = Tag {hash, static_cast<uint32_t>(end - stack), id, nullptr};
	return tag;
}

} // namespace nautilus::tracing
