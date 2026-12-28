#include "nautilus/common/Arena.hpp"
#include "nautilus/tracing/exceptions/TagCreationException.hpp"
#include "nautilus/tracing/tag/TagRecorder.hpp"
#include <catch2/catch_all.hpp>
#include <set>
#include <utility>
#include <vector>

namespace nautilus::tracing {
namespace {

/// Keeps a call before it from becoming a tail call, which would leave no return address.
void noTailCall() {
	asm volatile("");
}

/// Runs @p body with a recorder whose root is this function, as the tracer does with the function that it traces.
template <typename Body>
__attribute__((noinline)) void withRecorder(common::Arena& arena, Body&& body) {
	TagRecorder recorder(arena);
	recorder.setRoot(__builtin_frame_address(0), __builtin_return_address(0));
	body(recorder);
	noTailCall();
}

/// A call site of its own for each N.
template <size_t N>
__attribute__((noinline)) const Tag* site(TagRecorder& recorder) {
	const Tag* tag = recorder.createTag();
	asm volatile("" ::"r"(N));
	return tag;
}

using Site = const Tag* (*) (TagRecorder&);

template <size_t... N>
std::vector<Site> sites(std::index_sequence<N...>) {
	return {&site<N>...};
}

__attribute__((noinline)) const Tag* nested(TagRecorder& recorder, size_t depth) {
	const Tag* tag = depth == 0 ? recorder.createTag() : nested(recorder, depth - 1);
	noTailCall();
	return tag;
}

} // namespace

TEST_CASE("A stack has one tag, whatever order the operations come in", "[TagRecorder]") {
	common::Arena arena;
	withRecorder(arena, [](TagRecorder& recorder) {
		// more than the first tables of the recorder have room for
		const auto all = sites(std::make_index_sequence<200> {});
		std::vector<const Tag*> first(all.size());
		// one call in the source for every pass, since its address is part of the stack
		for (size_t pass = 0; pass < 6; ++pass) {
			for (size_t i = 0; i < all.size(); ++i) {
				// the same order twice, backwards twice, and then with other strides
				const size_t k = pass < 2 ? i : pass < 4 ? all.size() - 1 - i : (i * (pass == 4 ? 7 : 13)) % all.size();
				const Tag* tag = all[k](recorder);
				if (pass == 0) {
					first[k] = tag;
				}
				REQUIRE(tag == first[k]);
			}
		}
		REQUIRE(std::set<const Tag*>(first.begin(), first.end()).size() == all.size());
	});
}

TEST_CASE("Stacks that differ only in their depth or in an outer frame have different tags", "[TagRecorder]") {
	common::Arena arena;
	withRecorder(arena, [](TagRecorder& recorder) {
		std::vector<const Tag*> tags;
		for (size_t pass = 0; pass < 3; ++pass) {
			for (size_t depth = 0; depth < 40; ++depth) {
				const Tag* tag = nested(recorder, depth);
				if (pass == 0) {
					tags.push_back(tag);
				}
				REQUIRE(tag == tags[depth]);
				REQUIRE(tag->addresses().size() == tags[0]->addresses().size() + depth);
			}
		}
		REQUIRE(std::set<const Tag*>(tags.begin(), tags.end()).size() == tags.size());

		const Tag* one = site<0>(recorder);
		noTailCall();
		const Tag* other = site<0>(recorder);
		REQUIRE(one != other);
		REQUIRE(one->addresses().front() == other->addresses().front());
	});
}

TEST_CASE("The addresses of a tag stay when the recorder is gone", "[TagRecorder]") {
	common::Arena arena;
	const Tag* tag = nullptr;
	std::vector<TagAddress> addresses;
	withRecorder(arena, [&](TagRecorder& recorder) {
		tag = nested(recorder, 3);
		addresses.assign(tag->addresses().begin(), tag->addresses().end());
		for (const auto s : sites(std::make_index_sequence<50> {})) {
			REQUIRE(s(recorder) != tag);
		}
	});
	REQUIRE(addresses.size() > 3);
	REQUIRE(std::vector<TagAddress>(tag->addresses().begin(), tag->addresses().end()) == addresses);
}

TEST_CASE("Recorders that share an arena do not share tags", "[TagRecorder]") {
	common::Arena arena;
	withRecorder(arena, [&](TagRecorder& outer) __attribute__((noinline)) {
		TagRecorder inner(arena);
		inner.setRoot(__builtin_frame_address(0), __builtin_return_address(0));
		std::vector<const Tag*> tags;
		for (size_t pass = 0; pass < 2; ++pass) {
			size_t next = 0;
			for (const auto s : sites(std::make_index_sequence<40> {})) {
				for (TagRecorder* recorder : {&outer, &inner}) {
					const Tag* tag = s(*recorder);
					if (pass == 0) {
						tags.push_back(tag);
					}
					REQUIRE(tag == tags[next++]);
				}
			}
		}
		REQUIRE(std::set<const Tag*>(tags.begin(), tags.end()).size() == tags.size());
		// the root of the inner recorder is one frame further in
		REQUIRE(tags[0]->addresses().size() == tags[1]->addresses().size() + 1);
	});
}

TEST_CASE("A stack that is too deep is an error, and the recorder goes on after it", "[TagRecorder]") {
	common::Arena arena;
	withRecorder(arena, [](TagRecorder& recorder) {
		const Tag* before = nullptr;
		for (size_t pass = 0; pass < 2; ++pass) {
			const Tag* tag = nested(recorder, 5);
			REQUIRE_THROWS_AS(nested(recorder, TagRecorder::MAX_TAG_SIZE + 1), TagCreationException);
			REQUIRE((before == nullptr || tag == before));
			before = tag;
		}
	});
}

} // namespace nautilus::tracing
