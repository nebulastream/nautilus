#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <string>
#include <vector>

// Functions that keep thousands of values live at the same time, so a register allocator has to spill almost all of
// them. Every spill slot is as wide as its value, and thousands of slots put the stack offsets far beyond 4 KiB. On
// AArch64, a load or store encodes its offset in 12 unsigned bits scaled by the access size (at most 4095 bytes for a
// one-byte value, 16380 for four bytes, 32760 for eight) or in 9 signed bits; a slot further away needs its address
// computed first.

namespace nautilus::engine {
#ifdef ENABLE_TRACING

namespace {

constexpr int kLiveValues = 6000;

// Integers: a chain of distinct values (none of them folds into another), combined in reverse order, so that all of
// them are live when the combination starts. The loops unroll while tracing (static_val counters). Unsigned, so
// that the C++ reference wraps around like the compiled code.
template <typename T>
val<T> manyLiveIntegers(val<T> a, val<T> b) {
	std::vector<val<T>> values;
	values.reserve(kLiveValues);
	values.emplace_back(a);
	for (static_val<int> i = 1; i < kLiveValues; i++) {
		values.emplace_back(static_cast<val<T>>(values.back() * b + val<T>(static_cast<T>(static_cast<int>(i)))));
	}
	val<T> result = static_cast<T>(0);
	for (static_val<int> i = kLiveValues - 1; i >= 0; i--) {
		result = static_cast<val<T>>(result * val<T>(static_cast<T>(3)) + values[static_cast<int>(i)]);
	}
	return result;
}

template <typename T>
T manyLiveIntegersReference(T a, T b) {
	std::vector<T> values;
	values.reserve(kLiveValues);
	values.push_back(a);
	for (int i = 1; i < kLiveValues; i++) {
		values.push_back(static_cast<T>(values.back() * b + static_cast<T>(i)));
	}
	T result = 0;
	for (int i = kLiveValues - 1; i >= 0; i--) {
		result = static_cast<T>(result * static_cast<T>(3) + values[i]);
	}
	return result;
}

// Floating point: additions only, so that no backend can contract a multiply-add and round differently from the
// C++ reference.
template <typename T>
val<T> manyLiveFloats(val<T> a, val<T> b) {
	std::vector<val<T>> values;
	values.reserve(kLiveValues);
	values.emplace_back(a);
	for (static_val<int> i = 1; i < kLiveValues; i++) {
		values.emplace_back(values.back() + b);
	}
	val<T> result = static_cast<T>(0);
	for (static_val<int> i = kLiveValues - 1; i >= 0; i--) {
		result = result + values[static_cast<int>(i)];
	}
	return result;
}

template <typename T>
T manyLiveFloatsReference(T a, T b) {
	std::vector<T> values;
	values.reserve(kLiveValues);
	values.push_back(a);
	for (int i = 1; i < kLiveValues; i++) {
		values.push_back(values.back() + b);
	}
	T result = 0;
	for (int i = kLiveValues - 1; i >= 0; i--) {
		result = result + values[i];
	}
	return result;
}

void manyLiveValuesTest(engine::NautilusEngine& engine) {
	SECTION("uint8") {
		auto f = engine.registerFunction(manyLiveIntegers<uint8_t>);
		REQUIRE(f(7, 3) == manyLiveIntegersReference<uint8_t>(7, 3));
	}
	SECTION("uint32") {
		auto f = engine.registerFunction(manyLiveIntegers<uint32_t>);
		REQUIRE(f(7, 3) == manyLiveIntegersReference<uint32_t>(7, 3));
	}
	SECTION("uint64") {
		auto f = engine.registerFunction(manyLiveIntegers<uint64_t>);
		REQUIRE(f(7, 3) == manyLiveIntegersReference<uint64_t>(7, 3));
	}
	SECTION("float") {
		auto f = engine.registerFunction(manyLiveFloats<float>);
		REQUIRE(f(0.5f, 0.25f) == Catch::Approx(manyLiveFloatsReference<float>(0.5f, 0.25f)));
	}
	SECTION("double") {
		auto f = engine.registerFunction(manyLiveFloats<double>);
		REQUIRE(f(0.5, 0.25) == Catch::Approx(manyLiveFloatsReference<double>(0.5, 0.25)));
	}
}

} // namespace

TEST_CASE("Many simultaneously live values") {
	// The backends that allocate registers and lay out the frame themselves. The cpp and mlir backends hand the
	// function to a C++ / LLVM compiler, which takes far longer for functions of this size (half a minute for cpp).
	for (const auto& backend : nautilus::testing::availableBackends()) {
		if (backend == "cpp" || backend == "mlir") {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			auto engine = nautilus::testing::makeEngine(backend);
			manyLiveValuesTest(engine);
		}
	}
}

#endif
} // namespace nautilus::engine
