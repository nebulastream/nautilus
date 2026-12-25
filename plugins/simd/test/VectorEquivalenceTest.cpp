#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/simd/plugin.hpp"
#include "nautilus/static.hpp"
#include "nautilus/vector.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <cmath>
#include <cstring>
#include <limits>
#include <random>
#include <vector>

// The fallbacks (VectorFallbacks.hpp) define what the methods compute, and a backend may run them, its own vector
// instructions or their expansion: all of them have to agree with the interpreter, which calls the fallbacks.

namespace nautilus::engine {
namespace {

/// How the operations are run: with the vector instructions of the backend, expanded to scalar code (the 0.3 pipeline
/// calls the fallbacks in both), and with every instruction kept as it was recorded (`ir.extensionTraits`).
struct Mode {
	const char* name;
	bool instructions, traits;
};
constexpr Mode modes[] = {{"instructions", true, true}, {"expanded", false, true}, {"traits ignored", true, false}};

template <class Body>
void forEachConfiguration(Body&& body) {
	struct RestoreWidth {
		~RestoreWidth() {
			ResetSimdWidth();
		}
	} restore; // also after a failed check, which leaves by an exception
	for (const auto& backend : nautilus::testing::availableBackends()) {
		for (const auto& mode : modes) {
			for (const size_t width : {16, 32, 64}) {
				SetSimdWidth(width);
				INFO(backend << ", " << mode.name << ", " << width << " bytes");
				auto engine = nautilus::testing::makeEngine(backend, [&](Options& options) {
					options.setOption("mlir.enableIntrinsics", mode.instructions);
					options.setOption("asmjit.enableIntrinsics", mode.instructions);
					options.setOption("ir.expandExtensions", mode.instructions);
					options.setOption("ir.extensionTraits", mode.traits);
				});
				body(engine);
			}
		}
	}
}

constexpr size_t resultCount = 40;

template <class T>
void storeAt(val<T*> out, size_t index, const val<vec<T>>& value) {
	value.Store(out + val<int64_t>(static_cast<int64_t>(index * vec<T>::Lanes())));
}

/// The lanes of the shuffle, for the current width. It outlives the engines: the 0.3 pipeline reads the table in the
/// compiled code, and the NIR tracer when the function is traced.
template <class T>
std::array<int32_t, vec<T>::max_lanes>& shuffleTable() {
	static std::array<int32_t, vec<T>::max_lanes> table;
	for (size_t i = 0; i < table.size(); ++i) {
		table[i] = static_cast<int32_t>((i * 7 + 3) % (2 * vec<T>::Lanes()));
	}
	return table;
}

/// Every operation on the vectors at `in`: `Lanes()` elements each of a, b, c, a vector without NaNs and four lane
/// indexes.
template <class T>
void everyOperation(val<const T*> in, val<const int32_t*> indices, val<T*> out, val<int32_t> lane, val<T> scalar) {
	using V = val<vec<T>>;
	const auto lanes = static_cast<int64_t>(vec<T>::Lanes());
	V a = V::Load(in), b = V::Load(in + val<int64_t>(lanes)), c = V::Load(in + val<int64_t>(2 * lanes));
	V plain = V::Load(in + val<int64_t>(3 * lanes));
	size_t next = 0;
	auto put = [&](const V& value) {
		storeAt<T>(out, next++, value);
	};
	put(a + b);
	put(a - b);
	put(a * b);
	put(-a);
	put(a.Abs());
	put(Min(a, b));
	put(Max(a, b));
	put(a == b);
	put(a != b);
	put(a < b);
	put(a <= b);
	put(a > b);
	put(a >= b);
	put(a & b);
	put(a | b);
	put(a ^ b);
	put(Blend(a, b, c));
	put(V::Broadcast(scalar));
	put(a.Set(lane, scalar));
	put(V::Broadcast(a.Get(lane)));
	put(V::Broadcast(plain.ReduceAdd()));
	put(V::Broadcast(plain.ReduceMin()));
	put(V::Broadcast(plain.ReduceMax()));
	put(V::Shuffle(a, b, shuffleTable<T>().data()));
	put(V::Gather(in, indices));
	(a + c).Scatter(out + val<int64_t>(static_cast<int64_t>(next++ * vec<T>::Lanes())), indices);
	auto packed = out + val<int64_t>(static_cast<int64_t>(next++ * vec<T>::Lanes()));
	val<int32_t> stored = b.CompressStore(packed, a);
	put(V::Broadcast(static_cast<val<T>>(stored)));
	if constexpr (std::is_integral_v<T>) {
		put(a << b);
		put(a >> b);
		put(a.ShrLogical(b));
		put(a / (plain | V::Broadcast(val<T>(1))));
	} else {
		put(a / b);
		put(Fma(a, b, c));
	}
}

template <class T>
bool sameLane(T x, T y) {
	if constexpr (std::is_floating_point_v<T>) {
		if (std::isnan(x) && std::isnan(y)) {
			return true; // sign and payload of a NaN are not specified (06 §4)
		}
	}
	return std::memcmp(&x, &y, sizeof(T)) == 0;
}

template <class T>
T randomLane(std::mt19937_64& random) {
	if constexpr (std::is_floating_point_v<T>) {
		constexpr T special[] = {T(0),
		                         -T(0),
		                         T(1),
		                         -T(1),
		                         std::numeric_limits<T>::infinity(),
		                         -std::numeric_limits<T>::infinity(),
		                         std::numeric_limits<T>::quiet_NaN(),
		                         std::numeric_limits<T>::denorm_min(),
		                         std::numeric_limits<T>::max(),
		                         T(1.1),
		                         T(3.3)};
		return random() % 2 ? special[random() % std::size(special)] : T(int64_t(random() % 2000) - 1000) / T(7);
	} else {
		constexpr T special[] = {T(0), T(1), T(-1), std::numeric_limits<T>::min(), std::numeric_limits<T>::max(),
		                         T(77)};
		return random() % 2 ? special[random() % std::size(special)] : static_cast<T>(random());
	}
}

template <class T>
void compareWithInterpreter() {
	// built once per width: the lane count is a constant of the trace
	forEachConfiguration([](NautilusEngine& engine) {
		auto reference = nautilus::testing::makeEngine("interpreter");
		auto expectedFunction = reference.registerFunction(everyOperation<T>);
		auto function = engine.registerFunction(everyOperation<T>);
		const auto lanes = vec<T>::Lanes();
		std::mt19937_64 random(17);
		for (int round = 0; round < 40; ++round) {
			std::vector<T> in(4 * lanes);
			for (size_t i = 0; i < 3 * lanes; ++i) {
				in[i] = randomLane<T>(random);
			}
			for (size_t i = 3 * lanes; i < in.size(); ++i) {
				in[i] = static_cast<T>(random() % 100); // sums are exact in any order
			}
			std::vector<int32_t> indices(lanes);
			for (auto& index : indices) {
				index = static_cast<int32_t>(random() % lanes);
			}
			const auto lane = static_cast<int32_t>(random() % 100);
			const auto scalar = randomLane<T>(random);
			std::vector<T> expected(resultCount * lanes, T(5)), actual(resultCount * lanes, T(5));
			expectedFunction(in.data(), indices.data(), expected.data(), lane, scalar);
			function(in.data(), indices.data(), actual.data(), lane, scalar);
			for (size_t i = 0; i < expected.size(); ++i) {
				if (!sameLane(expected[i], actual[i])) {
					INFO("result " << i / lanes << ", lane " << i % lanes << ", round " << round);
					REQUIRE(expected[i] == actual[i]);
					FAIL("the results differ in the sign of a zero");
				}
			}
		}
	});
}

/// More vectors alive at once than any buffer of the 0.3 fallbacks had (32), read in the opposite order, and copies
/// that are independent of what they were copied from.
val<int64_t> manyLiveVectors(val<const int64_t*> in, val<int64_t> rounds) {
	using V = val<vec<int64_t>>;
	std::vector<V> live;
	V value = V::Load(in);
	for (static_val<int> i = 0; i < 100; ++i) {
		live.push_back(value + V::Broadcast(val<int64_t>(static_cast<int64_t>(i))));
	}
	V copy = value;
	for (val<int64_t> i = 0; i < rounds; i = i + 1) {
		// swapped, and rotated through the loop
		V swap = live[0];
		live[0] = live[99];
		live[99] = swap;
		value += live[0];
	}
	V result = copy;
	for (static_val<int> i = 99; i >= 0; --i) {
		result = result * V::Broadcast(val<int64_t>(3)) + live[static_cast<size_t>(static_cast<int>(i))];
	}
	return (result ^ value).ReduceAdd();
}

} // namespace

TEST_CASE("float vector operations agree with their fallbacks on every backend", "[simd][equivalence]") {
	compareWithInterpreter<float>();
}
TEST_CASE("double vector operations agree with their fallbacks on every backend", "[simd][equivalence]") {
	compareWithInterpreter<double>();
}
TEST_CASE("int32 vector operations agree with their fallbacks on every backend", "[simd][equivalence]") {
	compareWithInterpreter<int32_t>();
}
TEST_CASE("int64 vector operations agree with their fallbacks on every backend", "[simd][equivalence]") {
	compareWithInterpreter<int64_t>();
}
TEST_CASE("unsigned vector operations agree with their fallbacks on every backend", "[simd][equivalence]") {
	compareWithInterpreter<uint32_t>();
	compareWithInterpreter<uint64_t>();
}

TEST_CASE("any number of vectors is alive at once", "[simd][lifetime]") {
	const std::vector<int64_t> in {3, -5, 7, 11, 13, -17, 19, 23};
	forEachConfiguration([&](NautilusEngine& engine) {
		auto reference = nautilus::testing::makeEngine("interpreter");
		auto expected = reference.registerFunction(manyLiveVectors);
		auto function = engine.registerFunction(manyLiveVectors);
		for (int64_t rounds : {0, 1, 2, 5}) {
			CHECK(function(in.data(), rounds) == expected(in.data(), rounds));
		}
	});
}

} // namespace nautilus::engine
