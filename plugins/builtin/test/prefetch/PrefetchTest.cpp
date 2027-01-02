// prefetch() is a performance hint: a program computes the same with and without it. The LLVM IR in
// data/prefetch/llvm-ir pins that the MLIR backend makes one llvm.prefetch of it with the right immediates, and no call
// of the fallback.
#include "ProgramTest.hpp"
#include "nautilus/builtin/plugin.hpp"
#include "nautilus/builtin/prefetch/prefetch.hpp"
#include "nautilus/control_flow.hpp"

namespace nautilus::testing {

using namespace nautilus::builtin;

namespace {

template <PrefetchRW RW, PrefetchLocality Locality>
void prefetchOnly(val<const void*> address) {
	prefetch(address, RW, Locality);
}

/// Sums an array while issuing a prefetch hint for each element just before
/// reading it.
template <PrefetchRW RW, PrefetchLocality Locality>
val<int64_t> sumWithPrefetch(val<int64_t*> data, val<int64_t> count) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), count, [&](val<int64_t> i) {
		prefetch(data + i, RW, Locality);
		sum = sum + data[i];
	});
	return sum;
}

/// Same access pattern, relying on prefetch()'s default arguments (Read, High).
val<int64_t> sumWithDefaultPrefetch(val<int64_t*> data, val<int64_t> count) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), count, [&](val<int64_t> i) {
		prefetch(data + i);
		sum = sum + data[i];
	});
	return sum;
}

/// Writes to an array while issuing a write-intent prefetch just before each
/// store; the stored values must be unaffected by the prefetch hint.
val<int64_t> fillWithWritePrefetch(val<int64_t*> data, val<int64_t> count) {
	For(val<int64_t>(0), count, [&](val<int64_t> i) {
		prefetch(data + i, PrefetchRW::Write, PrefetchLocality::Moderate);
		data[i] = i * 2;
	});
	return count;
}

/// Prefetches `distance` elements ahead of the read cursor, so the last
/// iterations hint at addresses past the end of the array. Software-prefetch
/// loops are written exactly like this, and it only works because prefetch
/// hints never fault.
val<int64_t> sumWithLookahead(val<int64_t*> data, val<int64_t> count) {
	val<int64_t> sum = 0;
	For(val<int64_t>(0), count, [&](val<int64_t> i) {
		prefetch(data + (i + 4096), PrefetchRW::Read, PrefetchLocality::Low);
		sum = sum + data[i];
	});
	return sum;
}

/// Prefetches an address that is not mapped at all.
val<int64_t> prefetchNull(val<int64_t> value) {
	prefetch(val<const void*>(nullptr), PrefetchRW::Read, PrefetchLocality::None);
	prefetch(val<const void*>(nullptr), PrefetchRW::Write, PrefetchLocality::High);
	return value + 1;
}

/// The hint does not touch the memory it names, mapped or not.
void checkHint(const auto& f) {
	const int64_t value = 42;
	f(&value);
	REQUIRE(value == 42);
	f(nullptr);
}

void checkSum(const auto& f) {
	int64_t data[] = {1, 2, 3, 40};
	REQUIRE(f(data, 4) == 46);
	REQUIRE(f(data, 0) == 0);
}

} // namespace

PROGRAM_TEST("prefetch/prefetchReadNone", prefetchOnly<PrefetchRW::Read, PrefetchLocality::None>) {
	checkHint(f);
}
PROGRAM_TEST("prefetch/sumReadNone", sumWithPrefetch<PrefetchRW::Read, PrefetchLocality::None>) {
	checkSum(f);
}
PROGRAM_TEST("prefetch/prefetchReadLow", prefetchOnly<PrefetchRW::Read, PrefetchLocality::Low>) {
	checkHint(f);
}
PROGRAM_TEST("prefetch/sumReadLow", sumWithPrefetch<PrefetchRW::Read, PrefetchLocality::Low>) {
	checkSum(f);
}
PROGRAM_TEST("prefetch/prefetchReadModerate", prefetchOnly<PrefetchRW::Read, PrefetchLocality::Moderate>) {
	checkHint(f);
}
PROGRAM_TEST("prefetch/sumReadModerate", sumWithPrefetch<PrefetchRW::Read, PrefetchLocality::Moderate>) {
	checkSum(f);
}
PROGRAM_TEST("prefetch/prefetchReadHigh", prefetchOnly<PrefetchRW::Read, PrefetchLocality::High>) {
	checkHint(f);
}
PROGRAM_TEST("prefetch/sumReadHigh", sumWithPrefetch<PrefetchRW::Read, PrefetchLocality::High>) {
	checkSum(f);
}
PROGRAM_TEST("prefetch/prefetchWriteNone", prefetchOnly<PrefetchRW::Write, PrefetchLocality::None>) {
	checkHint(f);
}
PROGRAM_TEST("prefetch/sumWriteNone", sumWithPrefetch<PrefetchRW::Write, PrefetchLocality::None>) {
	checkSum(f);
}
PROGRAM_TEST("prefetch/prefetchWriteLow", prefetchOnly<PrefetchRW::Write, PrefetchLocality::Low>) {
	checkHint(f);
}
PROGRAM_TEST("prefetch/sumWriteLow", sumWithPrefetch<PrefetchRW::Write, PrefetchLocality::Low>) {
	checkSum(f);
}
PROGRAM_TEST("prefetch/prefetchWriteModerate", prefetchOnly<PrefetchRW::Write, PrefetchLocality::Moderate>) {
	checkHint(f);
}
PROGRAM_TEST("prefetch/sumWriteModerate", sumWithPrefetch<PrefetchRW::Write, PrefetchLocality::Moderate>) {
	checkSum(f);
}
PROGRAM_TEST("prefetch/prefetchWriteHigh", prefetchOnly<PrefetchRW::Write, PrefetchLocality::High>) {
	checkHint(f);
}
PROGRAM_TEST("prefetch/sumWriteHigh", sumWithPrefetch<PrefetchRW::Write, PrefetchLocality::High>) {
	checkSum(f);
}
PROGRAM_TEST("prefetch/sumWithDefaultPrefetch", sumWithDefaultPrefetch) {
	checkSum(f);
}
PROGRAM_TEST("prefetch/sumWithLookahead", sumWithLookahead) {
	checkSum(f);
}
PROGRAM_TEST("prefetch/prefetchNull", prefetchNull) {
	REQUIRE(f(41) == 42);
}
PROGRAM_TEST("prefetch/fillWithWritePrefetch", fillWithWritePrefetch) {
	int64_t data[8] = {};
	REQUIRE(f(data, 8) == 8);
	for (int64_t i = 0; i < 8; i++) {
		REQUIRE(data[i] == i * 2);
	}
}

} // namespace nautilus::testing
