// `val<vec<T>>` on every backend, for every element type and width, against the same code without a tracer: all methods
// have to give the same bits.

#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/exceptions/ArithmeticException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/static.hpp"
#include "nautilus/vector.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstring>
#include <deque>
#include <limits>
#include <random>
#include <utility>
#include <vector>

namespace nautilus::engine {
namespace {

struct Width {
	explicit Width(size_t bytes) {
		SetSimdWidth(bytes);
	}
	~Width() {
		ResetSimdWidth();
	}
	Width(const Width&) = delete;
	Width& operator=(const Width&) = delete;
};

#ifdef ENABLE_TRACING
/// Writes one vector after the other.
template <typename T>
struct Sink {
	val<T*> to;
	int32_t next = 0;

	void operator()(const val<vec<T>>& v) {
		v.Store(to + val<int32_t>(next));
		next += static_cast<int32_t>(vec<T>::Lanes());
	}
	void operator()(val<T> scalar) {
		*(to + val<int32_t>(next++)) = scalar;
	}
};
constexpr size_t RESULTS = 64 * 16;

/// The table of a shuffle for the number of lanes at hand. It stays valid, since the interpreter
/// reads it when the function runs.
template <typename T>
const std::vector<int32_t>& lanesOf(auto&& lane) {
	static std::deque<std::vector<int32_t>> tables;
	auto& idx = tables.emplace_back();
	for (size_t k = 0; k < vec<T>::Lanes(); ++k) {
		idx.push_back(static_cast<int32_t>(lane(k)));
	}
	return idx;
}

template <typename T>
void everything(val<const T*> a, val<const T*> b, val<const int32_t*> indices, val<int32_t> lane, val<T*> out) {
	using V = val<vec<T>>;
	const size_t n = vec<T>::Lanes();
	Sink<T> put {out};
	const V x = V::Load(a), y = V::Load(b), z = V::Load(a + val<int32_t>(static_cast<int32_t>(n)));
	put(x + y);
	put(x - y);
	put(x * y);
	put(-x);
	put(x.Abs());
	put(Min(x, y));
	put(Max(x, y));
	put(x == y);
	put(x != y);
	put(x < y);
	put(x <= y);
	put(x > y);
	put(x >= y);
	put(x & y);
	put(x | y);
	put(x ^ y);
	if constexpr (std::is_integral_v<T>) {
		put(x << y);
		put(x >> y);
		put(x.ShrLogical(y));
		// (a divisor that is neither 0 nor -1)
		const V divisor = (y & V::Broadcast(static_cast<T>(63))) | V::Broadcast(static_cast<T>(64));
		put(x / divisor);
		put(x / -divisor);
	} else {
		put(x / y);
		put(Fma(x, y, z));
	}
	// masks: from compares, combined, and from any vector
	put(Blend(x < y, x, y));
	put(Blend((x < y) & (y != z), z, y));
	put(Blend((x < y) | (y == z), z, y));
	put(Blend((x < y) ^ (y >= z), z, y));
	put(Blend(z, x, y));
	put(Blend(x, y, z));
	put(V::Broadcast(x.ReduceAdd()));
	put(x.ReduceMin());
	put(x.ReduceMax());
	put(y.ReduceAdd());
	for (static_val<int> k = 0; k < static_cast<int>(n); k++) {
		put(x.Get(static_cast<int>(k)));
	}
	put(x.Get(lane));
	put(x.Set(lane, val<T>(static_cast<T>(7))));
	put(x.Set(n - 1, y.Get(0)));
	put(V::Gather(a, indices));
	put(V::Shuffle(x, y, lanesOf<T>([&](size_t k) { return n - 1 - k; }).data()));
	put(V::Shuffle(x, y, lanesOf<T>([&](size_t k) { return k / 2 + (k % 2) * n; }).data()));
	put(V::Shuffle(x, y, lanesOf<T>([&](size_t k) { return k + n / 2; }).data()));
	// into places that the first stores have not written, so that what a backend writes too much is found
	val<T*> rest = out + val<int32_t>(static_cast<int32_t>(RESULTS - 4 * n));
	y.Scatter(rest, indices);
	val<int32_t> kept = x.CompressStore(rest + val<int32_t>(static_cast<int32_t>(2 * n)), x < y);
	kept = kept + z.CompressStore(rest + val<int32_t>(static_cast<int32_t>(3 * n)), y);
	put(static_cast<val<T>>(kept));
}

template <typename T>
std::vector<T> values(std::mt19937_64& random, size_t count) {
	std::vector<T> special {
	    T(0), T(1), T(2), T(3), static_cast<T>(-1), std::numeric_limits<T>::max(), std::numeric_limits<T>::lowest()};
	if constexpr (std::is_floating_point_v<T>) {
		special.insert(special.end(), {T(-0.0), std::numeric_limits<T>::infinity(),
		                               std::numeric_limits<T>::denorm_min(), T(0.1), T(-0.3), T(1e-20), T(3e20)});
	}
	std::vector<T> result;
	for (size_t i = 0; i < count; ++i) {
		const auto r = random();
		result.push_back(r % 3 != 0                    ? special[(r >> 8) % special.size()]
		                 : std::is_floating_point_v<T> ? static_cast<T>(static_cast<int64_t>(r >> 40)) / T(1000)
		                                               : static_cast<T>(r >> 8));
	}
	return result;
}

/// The same bits, but for the payload and sign of a NaN that an operation made.
template <typename T>
bool same(T a, T b) {
	if constexpr (std::is_floating_point_v<T>) {
		if (a != a && b != b) {
			return true;
		}
	}
	return std::memcmp(&a, &b, sizeof(T)) == 0;
}

template <typename T>
void compareWithInterpreter(NautilusEngine& engine) {
	auto interpreter = nautilus::testing::makeEngine("interpreter");
	for (const size_t bytes : {16, 32, 64}) {
		const Width width(bytes);
		const size_t n = vec<T>::Lanes();
		CAPTURE(bytes, sizeof(T));
		auto f = engine.registerFunction(everything<T>);
		auto g = interpreter.registerFunction(everything<T>);
		std::mt19937_64 random(bytes + sizeof(T));
		for (int run = 0; run < 20; ++run) {
			const auto a = values<T>(random, 2 * n), b = values<T>(random, n);
			std::vector<int32_t> indices;
			for (size_t k = 0; k < n; ++k) {
				indices.push_back(static_cast<int32_t>(random() % (2 * n)));
			}
			std::vector<T> got(RESULTS, T(42)), expected(RESULTS, T(42));
			const auto lane = static_cast<int32_t>(random()); // (counts modulo the lanes)
			f(a.data(), b.data(), indices.data(), lane, got.data());
			g(a.data(), b.data(), indices.data(), lane, expected.data());
			for (size_t i = 0; i < RESULTS; ++i) {
				if (!same(got[i], expected[i])) {
					CAPTURE(run, i, i / n, got[i], expected[i]);
					FAIL("not what the interpreter computes");
				}
			}
		}
	}
	SUCCEED();
}

/// Vectors that live across blocks: carried by a loop, changed in one arm of an `if`, more of them than registers.
val<int64_t> acrossBlocks(val<const int64_t*> data, val<int64_t> rows, val<int64_t> bound) {
	using V = val<vec<int64_t>>;
	const auto n = static_cast<int64_t>(V::Lanes());
	V sum = V::Broadcast(0), largest = V::Load(data);
	std::vector<V> many;
	for (static_val<int> k = 0; k < 40; k++) {
		many.push_back(V::Broadcast(val<int64_t>(int64_t {static_cast<int>(k)})));
	}
	for (val<int64_t> i = 0; i < rows; i = i + n) {
		const V v = V::Load(data + i);
		sum += Blend(v < V::Broadcast(bound), v, -v);
		if (sum.ReduceMax() > bound) {
			largest = Max(largest, sum);
		} else {
			largest += many[7];
		}
	}
	for (static_val<int> k = 0; k < 40; k++) {
		sum = sum + many[static_cast<size_t>(static_cast<int>(k))];
	}
	return sum.ReduceAdd() + largest.ReduceAdd() * 3;
}

void divide(val<const int32_t*> a, val<const int32_t*> b, val<int32_t*> out) {
	(val<vec<int32_t>>::Load(a) / val<vec<int32_t>>::Load(b)).Store(out);
}

/// Lane numbers count modulo the number of lanes: 17 and -15 are lane 1 for each of them.
val<int32_t> wrappedLanes(val<const int32_t*> a) {
	using V = val<vec<int32_t>>;
	const V v = V::Load(a).Set(17, val<int32_t>(100));
	const auto& last = lanesOf<int32_t>([](size_t) { return 2 * vec<int32_t>::Lanes() + 2; });
	return v.Get(-15) + v.Get(val<int32_t>(-16)) + V::Shuffle(v, v, last.data()).Get(0);
}

/// The copies of `Data()` and vectors that are made from one.
val<int32_t> throughMemory(val<const int32_t*> a) {
	using V = val<vec<int32_t>>;
	V v = V::Load(a);
	const auto copy = v.Data();
	v += v;
	return (V(copy) * v).ReduceAdd();
}

void forEveryBackend(auto&& body) {
	for (const auto& backend : nautilus::testing::availableBackends()) {
		DYNAMIC_SECTION(backend) {
			auto engine = nautilus::testing::makeEngine(backend);
			body(engine);
		}
	}
}
#endif // ENABLE_TRACING

} // namespace

TEST_CASE("Including nautilus/vector.hpp registers the vector operations", "[simd]") {
	const auto& registry = ext::ExtensionRegistry::instance();
	CHECK(registry.findOp("simd.add").has_value());
	CHECK(registry.findOp("simd.shuffle").has_value());
	for (const auto* name : {"simd.fma_f32", "simd.fma_f64"}) {
		const auto id = registry.findIntrinsic(name);
		REQUIRE(id.has_value());
		// (the operands are in memory that the caller gives)
		CHECK((registry.intrinsic(*id)->attrs & (nir::AttrNoOtherWrite | nir::AttrNoUnwind)) ==
		      (nir::AttrNoOtherWrite | nir::AttrNoUnwind));
		CHECK((registry.intrinsic(*id)->attrs & nir::AttrNoArgWrite) == 0);
	}
}

TEST_CASE("Vector methods outside of a trace", "[simd]") {
	const Width width(32);
	const int32_t a[] = {1, -2, 3, -4, 5, -6, 7, std::numeric_limits<int32_t>::min()};
	const auto x = val<vec<int32_t>>::Load(val<const int32_t*>(a));
	const auto raw = [](const val<int32_t>& v) {
		return ::nautilus::details::RawValueResolver<int32_t>::getRawValue(v);
	};
	CHECK(raw(x.Get(3)) == -4);
	CHECK(raw(x.Get(val<int32_t>(11))) == -4);
	CHECK(raw(x.Set(3, 9).Get(3)) == 9);
	CHECK(raw(x.Abs().Get(7)) == std::numeric_limits<int32_t>::min());
	CHECK(raw(x.ReduceMin()) == std::numeric_limits<int32_t>::min());
	CHECK(raw((x + x).Get(7)) == 0);
	CHECK_THROWS_AS(x / (x - x), ArithmeticException);
	// float sums go half by half: (1e8 + -1e8) + (1 + 1), where one after the other would lose a 1
	const float f[] = {1e8f, 1, 0, 0, -1e8f, 1, 0, 0};
	CHECK(::nautilus::details::RawValueResolver<float>::getRawValue(
	          val<vec<float>>::Load(val<const float*>(f)).ReduceAdd()) == 2);
}

#ifdef ENABLE_TRACING
TEMPLATE_TEST_CASE("Vector methods give the same bits on every backend", "[simd]", float, double, int32_t, int64_t,
                   uint32_t, uint64_t) {
	forEveryBackend([](NautilusEngine& engine) { compareWithInterpreter<TestType>(engine); });
}

TEST_CASE("Vectors live across blocks", "[simd]") {
	std::vector<int64_t> data;
	std::mt19937_64 random(5);
	for (int i = 0; i < 96; ++i) {
		data.push_back(static_cast<int64_t>(random() % 1000) - 400);
	}
	auto interpreter = nautilus::testing::makeEngine("interpreter");
	forEveryBackend([&](NautilusEngine& engine) {
		for (const size_t bytes : {16, 32, 64}) {
			const Width width(bytes);
			auto f = engine.registerFunction(acrossBlocks);
			auto g = interpreter.registerFunction(acrossBlocks);
			for (const int64_t rows : {0, 8, 40, 96}) {
				for (const int64_t bound : {-500, 0, 300, 5000}) {
					CAPTURE(bytes, rows, bound);
					REQUIRE(f(data.data(), rows, bound) == g(data.data(), rows, bound));
				}
			}
		}
	});
}

TEST_CASE("A division of integer lanes throws", "[simd]") {
	forEveryBackend([](NautilusEngine& engine) {
		auto f = engine.registerFunction(divide);
		std::vector<int32_t> a(16, 9), b(16, 3), c(16);
		f(a.data(), b.data(), c.data());
		for (size_t k = 0; k < vec<int32_t>::Lanes(); ++k) {
			REQUIRE(c[k] == 3);
		}
		b[vec<int32_t>::Lanes() - 1] = 0;
		REQUIRE_THROWS_AS(f(a.data(), b.data(), c.data()), ArithmeticException);
		a[1] = std::numeric_limits<int32_t>::min();
		b[vec<int32_t>::Lanes() - 1] = 3;
		b[1] = -1;
		REQUIRE_THROWS_AS(f(a.data(), b.data(), c.data()), ArithmeticException);
	});
}

TEST_CASE("Lane numbers count modulo the number of lanes", "[simd]") {
	forEveryBackend([](NautilusEngine& engine) {
		for (const size_t bytes : {16, 32, 64}) {
			const Width width(bytes);
			std::vector<int32_t> a(16, 5);
			a[0] = 7;
			a[2] = 1000;
			auto f = engine.registerFunction(wrappedLanes);
			CAPTURE(bytes);
			REQUIRE(f(a.data()) == 1107);
		}
	});
}

TEST_CASE("Data gives the address of a copy", "[simd]") {
	forEveryBackend([](NautilusEngine& engine) {
		const std::vector<int32_t> a(16, 3);
		auto f = engine.registerFunction(throughMemory);
		REQUIRE(f(a.data()) == 18 * static_cast<int32_t>(vec<int32_t>::Lanes()));
	});
}
TEST_CASE("A moved vector is independent of its source", "[simd][aliasing]") {
	forEveryBackend([](NautilusEngine& engine) {
		const std::vector<int32_t> a(16, 2);
		const std::vector<int32_t> b(16, 7);
		std::vector<int32_t> first(16);
		std::vector<int32_t> second(16);
		const std::vector<int32_t> twos(vec<int32_t>::Lanes(), 2);
		const std::vector<int32_t> sevens(vec<int32_t>::Lanes(), 7);
		auto check = [&](const auto& function, const auto& wantFirst, const auto& wantSecond) {
			function(a.data(), b.data(), first.data(), second.data());
			REQUIRE(std::equal(wantFirst.begin(), wantFirst.end(), first.begin()));
			REQUIRE(std::equal(wantSecond.begin(), wantSecond.end(), second.begin()));
		};
		auto swapped = engine.registerFunction(
		    +[](val<const int32_t*> a, val<const int32_t*> b, val<int32_t*> first, val<int32_t*> second) {
			    auto x = val<vec<int32_t>>::Load(a);
			    auto y = val<vec<int32_t>>::Load(b);
			    std::swap(x, y);
			    x.Store(first);
			    y.Store(second);
		    });
		check(swapped, sevens, twos);
		auto moved = engine.registerFunction(
		    +[](val<const int32_t*> a, val<const int32_t*> b, val<int32_t*> first, val<int32_t*> second) {
			    auto x = val<vec<int32_t>>::Load(a);
			    auto y = std::move(x);
			    x = val<vec<int32_t>>::Load(b);
			    x.Store(first);
			    y.Store(second);
		    });
		check(moved, sevens, twos);
	});
}
#endif // ENABLE_TRACING

} // namespace nautilus::engine
