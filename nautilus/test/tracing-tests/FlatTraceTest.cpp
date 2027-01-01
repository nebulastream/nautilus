// The tag map of the NIR tracer's flat trace and the list its blocks are made of.
#include "nautilus/tracing/nir/FlatTrace.hpp"
#include <catch2/catch_all.hpp>
#include <numeric>
#include <vector>

using namespace nautilus;
using namespace nautilus::tracing;
using namespace nautilus::tracing::nirtrace;

namespace {

std::vector<uint32_t> contents(const RecordList& list) {
	return {list.begin(), list.end()};
}

std::vector<uint32_t> upTo(uint32_t n) {
	std::vector<uint32_t> ids(n);
	std::iota(ids.begin(), ids.end(), 0);
	return ids;
}

} // namespace

TEST_CASE("RecordList keeps its entries when it leaves its place in the block", "[flat-trace]") {
	for (uint32_t n : {0u, 1u, 4u, 5u, 16u, 17u, 100u}) {
		INFO(n << " entries");
		RecordList list;
		for (auto id : upTo(n)) {
			list.push_back(id);
		}
		CHECK(contents(list) == upTo(n));
		CHECK(list.isInline() == (n <= RecordList::INLINE_CAPACITY));

		RecordList moved = std::move(list);
		CHECK(contents(moved) == upTo(n));
		CHECK(list.empty()); // NOLINT(bugprone-use-after-move): a moved-from list is empty and usable
		list.push_back(7);
		CHECK(contents(list) == std::vector<uint32_t> {7});

		list = std::move(moved);
		CHECK(contents(list) == upTo(n));
		const auto more = upTo(6);
		list.append(more.data(), more.data() + more.size());
		CHECK(list.size() == n + 6);
		CHECK(list.back() == 5);
		list.truncate(n);
		CHECK(contents(list) == upTo(n));
	}
}

TEST_CASE("the tag map finds the operation of every snapshot as it grows", "[flat-trace]") {
	nir::Module module;
	FlatTrace trace(module);
	std::vector<Tag> tags(400);
	for (size_t i = 0; i < tags.size(); ++i) {
		tags[i].hash = i; // each of a stack of its own
	}
	std::vector<uint32_t> ids;
	for (const auto& tag : tags) {
		const auto id = trace.append(nir::Inst {static_cast<uint16_t>(nir::Op::Var), 0, 0, 0, 0, 0});
		const Snapshot snapshot {&tag, 0};
		CHECK(trace.tags.find(snapshot) == nir::NONE);
		trace.markOperation(id, &snapshot, TypedValueRef(id, Type::i64));
		ids.push_back(id);
	}
	CHECK(trace.tags.size() == tags.size());
	for (size_t i = 0; i < tags.size(); ++i) {
		INFO("tag " << i);
		CHECK(trace.tags.find(Snapshot {&tags[i], 0}) == ids[i]);
	}
}
