// The undo log of the NIR tracer's flat trace.
#include "nautilus/tracing/nir/FlatTrace.hpp"
#include <catch2/catch_all.hpp>
#include <vector>

using namespace nautilus;
using namespace nautilus::tracing;
using namespace nautilus::tracing::nirtrace;

TEST_CASE("a rollback removes exactly the tag-map entries of the rolled-back span", "[flat-trace]") {
	nir::Module module;
	FlatTrace trace(module);
	std::vector<Tag> tags(400);
	auto record = [&](size_t tag) {
		const auto first = trace.append(nir::Inst {static_cast<uint16_t>(nir::Op::Var), 0, 0, 0, 0, 0});
		const Snapshot snapshot {&tags[tag], 0};
		trace.markOperation(first, &snapshot, TypedValueRef(first, Type::i64));
	};
	auto known = [&](size_t tag) {
		return trace.tags.find(Snapshot {&tags[tag], 0}) != nir::NONE;
	};
	for (size_t i = 0; i < 100; ++i) {
		record(i);
	}
	const auto outer = trace.checkpoint(trace.currentBlock());
	for (size_t i = 100; i < 200; ++i) {
		record(i);
	}
	// a nested scope that is rolled back, and one that keeps what it recorded until the outer one is rolled back
	const auto dropped = trace.checkpoint(trace.currentBlock());
	for (size_t i = 200; i < 300; ++i) {
		record(i);
	}
	trace.rollback(dropped);
	const auto kept = trace.checkpoint(trace.currentBlock());
	for (size_t i = 300; i < 400; ++i) {
		record(i);
	}
	trace.release(kept);
	for (size_t i = 0; i < 400; ++i) {
		INFO("tag " << i);
		CHECK(known(i) == (i < 200 || i >= 300));
	}
	CHECK(trace.tags.size() == 300);

	trace.rollback(outer);
	for (size_t i = 0; i < 400; ++i) {
		INFO("tag " << i);
		CHECK(known(i) == (i < 100));
	}
	CHECK(trace.tags.size() == 100);
	// the rolled-back operations can be recorded again
	record(150);
	CHECK(known(150));
}
