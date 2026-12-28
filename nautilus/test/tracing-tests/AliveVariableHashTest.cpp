#include "nautilus/tracing/AliveVariableHash.hpp"
#include "nautilus/tracing/TracingUtil.hpp"
#include "nautilus/val.hpp"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <optional>
#include <utility>
#include <vector>

namespace nautilus::tracing {

TEST_CASE("AliveVariableHash tracks the number of alive variables", "[AliveVariableHash]") {
	AliveVariableHash avh;
	REQUIRE(avh.size() == 0);
	REQUIRE(avh.hash() == 0);

	avh.increment(1);
	avh.increment(2);
	avh.increment(3);
	REQUIRE(avh.size() == 3);

	avh.decrement(2);
	REQUIRE(avh.size() == 2);

	avh.decrement(1);
	avh.decrement(3);
	REQUIRE(avh.size() == 0);
	REQUIRE(avh.hash() == 0);
}

TEST_CASE("AliveVariableHash erasure is hash-neutral", "[AliveVariableHash]") {
	// A variable that was seen and fully released must leave the hash identical
	// to one that was never seen. Snapshots key on this hash, so any difference
	// would change trace deduplication and the generated IR.
	AliveVariableHash seenAndReleased;
	seenAndReleased.increment(7);
	seenAndReleased.increment(42);
	seenAndReleased.decrement(42);

	AliveVariableHash neverSeen;
	neverSeen.increment(7);

	REQUIRE(seenAndReleased.hash() == neverSeen.hash());
	REQUIRE(seenAndReleased.size() == neverSeen.size());
}

TEST_CASE("AliveVariableHash re-incrementing a released id reproduces the original hash", "[AliveVariableHash]") {
	AliveVariableHash avh;
	avh.increment(5);
	const uint64_t hashWithFive = avh.hash();

	avh.decrement(5);
	avh.increment(5);
	REQUIRE(avh.hash() == hashWithFive);
	REQUIRE(avh.size() == 1);
}

TEST_CASE("AliveVariableHash hash reflects reference counts", "[AliveVariableHash]") {
	AliveVariableHash once;
	once.increment(9);

	AliveVariableHash twice;
	twice.increment(9);
	twice.increment(9);

	REQUIRE(once.hash() != twice.hash());
	REQUIRE(twice.size() == 1);

	twice.decrement(9);
	REQUIRE(twice.hash() == once.hash());
}

TEST_CASE("AliveVariableHash tells apart all small sets of references", "[AliveVariableHash]") {
	// The refs of a trace are small consecutive numbers, and the tracer merges two paths if this hash is the same.
	std::vector<uint64_t> hashes;
	AliveVariableHash avh;
	constexpr uint32_t IDS = 120;
	for (uint32_t a = 1; a <= IDS; ++a) {
		avh.increment(a);
		hashes.push_back(avh.hash());
		for (uint32_t b = a; b <= IDS; ++b) {
			avh.increment(b);
			hashes.push_back(avh.hash());
			for (uint32_t c = b; c <= IDS; ++c) {
				avh.increment(c);
				hashes.push_back(avh.hash());
				avh.decrement(c);
			}
			avh.decrement(b);
		}
		avh.decrement(a);
	}
	std::sort(hashes.begin(), hashes.end());
	REQUIRE(std::adjacent_find(hashes.begin(), hashes.end()) == hashes.end());
	REQUIRE(avh.hash() == 0);
}

TEST_CASE("AliveVariableHash id churn neither perturbs the hash nor grows the map", "[AliveVariableHash]") {
	// Monotonically increasing ids that immediately die mimic the tracing access
	// pattern: value refs are assigned monotonically and never reused. The churn must
	// not affect the hash or the size while a long-lived entry survives it.
	AliveVariableHash avh;
	avh.increment(1000000);
	const uint64_t hashWithSurvivor = avh.hash();

	for (uint32_t id = 0; id < 10000; ++id) {
		avh.increment(id);
		avh.decrement(id);
		REQUIRE(avh.hash() == hashWithSurvivor);
	}
	REQUIRE(avh.size() == 1);

	avh.decrement(1000000);
	REQUIRE(avh.size() == 0);
	REQUIRE(avh.hash() == 0);
}

TEST_CASE("AliveVariableHash reset clears live entries", "[AliveVariableHash]") {
	AliveVariableHash avh;
	avh.increment(1);
	avh.increment(1);
	avh.increment(2);

	avh.reset();
	REQUIRE(avh.size() == 0);
	REQUIRE(avh.hash() == 0);
}

TEST_CASE("AliveVariableHash reset clears every live entry wherever it is", "[AliveVariableHash]") {
	AliveVariableHash avh;
	// the table keeps the size of the largest trace, the later rounds use a part of it
	for (const auto& ids : std::vector<std::vector<uint32_t>> {
	         {100000}, {0, 100000}, {3}, {0, 1, 700, 799}, {99999, 5}, {64, 63, 128}, {}}) {
		for (auto id : ids) {
			avh.increment(id);
			avh.increment(id);
		}
		REQUIRE(avh.size() == ids.size());
		avh.reset();
		REQUIRE(avh.size() == 0);
		REQUIRE(avh.hash() == 0);
		for (auto id : {0u, 1u, 3u, 5u, 63u, 64u, 128u, 700u, 799u, 99999u, 100000u}) {
			REQUIRE_FALSE(avh.isAlive(id));
			REQUIRE_FALSE(avh.tryDecrement(id));
		}
	}
}

namespace {
/// Makes @p alive the reference counts that the holders of `val<T>` update, as a tracer does for its scope.
struct PublishedCounts {
	explicit PublishedCounts(AliveVariableHash& alive) {
		publishAliveVariables(&alive);
	}
	~PublishedCounts() {
		publishAliveVariables(nullptr);
	}
	PublishedCounts(const PublishedCounts&) = delete;
	PublishedCounts& operator=(const PublishedCounts&) = delete;
};
} // namespace

TEST_CASE("TypedValueRefHolder owns one reference", "[AliveVariableHash]") {
	AliveVariableHash alive;
	const PublishedCounts published(alive);
	AliveVariableHash expected;
	{
		TypedValueRefHolder a = TypedValueRef(1, Type::i32);
		expected.increment(1);
		REQUIRE(alive.hash() == expected.hash());
		{
			const TypedValueRefHolder copy = a;
			const TypedValueRefHolder moved = std::move(a); // the source keeps its own
			expected.increment(1);
			expected.increment(1);
			REQUIRE(alive.hash() == expected.hash());
			REQUIRE(moved.valueRef == a.valueRef);
		}
		expected.decrement(1);
		expected.decrement(1);
		REQUIRE(alive.hash() == expected.hash());

		TypedValueRefHolder b = TypedValueRef(2, Type::i64);
		a = b; // gives back 1, takes 2
		expected.increment(2);
		expected.increment(2);
		expected.decrement(1);
		REQUIRE(alive.hash() == expected.hash());
		REQUIRE_FALSE(alive.isAlive(1));
		REQUIRE(static_cast<const TypedValueRef&>(a).type == Type::i64);

		auto& same = a;
		a = same;
		REQUIRE(alive.hash() == expected.hash());
		a = TypedValueRefHolder(TypedValueRef(3, Type::b));
		REQUIRE(alive.isAlive(3));
	}
	REQUIRE(alive.size() == 0);
	REQUIRE(alive.hash() == 0);
}

TEST_CASE("A val without a trace is not counted", "[AliveVariableHash]") {
	AliveVariableHash alive;
	std::optional<val<int>> before = val<int>(1); // released where counts are published
	const PublishedCounts published(alive);
	before.reset();
	{
		val<int> x = 2;
		val<int> y = std::move(x);
		x = y + 1;
		const val<bool> c = x > y;
		REQUIRE(c.state.valueRef.ref == 0);
		REQUIRE(alive.size() == 0);
	}
	REQUIRE(alive.size() == 0);
}

} // namespace nautilus::tracing
