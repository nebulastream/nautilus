// The corners of specialization: the limits of the types and of the options, control flow around guards, functions
// that are destroyed, called and compiled at awkward moments, and random programs against a C++ oracle.
#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/exceptions/ArithmeticException.hpp"
#include "nautilus/specialization/specialized_function.hpp"
#include "nautilus/specialization/specialized_module.hpp"
#include <algorithm>
#include <atomic>
#include <catch2/catch_all.hpp>
#include <functional>
#include <future>
#include <limits>
#include <memory>
#include <random>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace nautilus;
using nautilus::testing::forEachBackend;

namespace {

const SpecializationOptions manual {.warmupCalls = 0, .automatic = false};

bool isInterpreted(const engine::NautilusEngine& engine) {
#ifdef ENABLE_TRACING
	return !engine.isCompiled();
#else
	(void) engine;
	return true;
#endif
}

template <typename T>
std::vector<T> edgeValues() {
	using Limits = std::numeric_limits<T>;
	std::vector<T> values {0,
	                       1,
	                       static_cast<T>(-1),
	                       2,
	                       7,
	                       8,
	                       static_cast<T>(-8),
	                       Limits::min(),
	                       Limits::max(),
	                       static_cast<T>(Limits::min() + 1),
	                       static_cast<T>(Limits::max() - 1)};
	std::sort(values.begin(), values.end());
	values.erase(std::unique(values.begin(), values.end()), values.end());
	return values;
}

void invalidate(Assumption* assumption) {
	assumption->invalidate();
}
void throwIfOdd(int64_t x) {
	if (x % 2 != 0) {
		throw std::runtime_error("odd");
	}
}

} // namespace

// ---- profiles ------------------------------------------------------------------------------------------------------

TEMPLATE_TEST_CASE("every value of a type can be the one that was seen", "[specialization][edge]", int8_t, uint8_t,
                   int16_t, uint16_t, int32_t, uint32_t, int64_t, uint64_t) {
	const auto values = edgeValues<TestType>();
	forEachBackend([&](engine::NautilusEngine& engine) {
		for (const auto seen : values) {
			CAPTURE(+seen);
			ValueProfile<TestType> value;
			RangeProfile<TestType> range;
			auto f = makeSpecialized(
			    engine,
			    [&](val<TestType> a, val<TestType> b) -> val<int64_t> {
				    a = value.speculate(a);
				    b = range.speculate(b);
				    val<int64_t> r = 0;
				    if (a < b) {
					    r = 1;
				    } else if (a == b) {
					    r = 2;
				    }
				    return (r ^ static_cast<val<int64_t>>(a)) + (static_cast<val<int64_t>>(b) & 255);
			    },
			    manual);
			const auto check = [&](TestType a, TestType b) {
				CAPTURE(+a, +b);
				const int64_t r = a < b ? 1 : a == b ? 2 : 0;
				const auto expected = static_cast<int64_t>(static_cast<uint64_t>(r ^ static_cast<int64_t>(a)) +
				                                           static_cast<uint64_t>(static_cast<int64_t>(b) & 255));
				if ((r ^ static_cast<int64_t>(a)) > std::numeric_limits<int64_t>::max() - 255) {
					return; // the sum would overflow
				}
				REQUIRE(f(a, b) == expected);
			};
			check(seen, seen);
			f.specialize();
			check(seen, seen);
			for (const auto a : values) {
				for (const auto b : values) {
					check(a, b);
				}
			}
			f.specialize();
			for (const auto a : values) {
				check(a, seen);
				check(seen, a);
			}
		}
	});
}

TEST_CASE("the fifth value makes a dispatch generic", "[specialization][edge]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<uint64_t> kind;
		int64_t result = 0;
		// a dispatch without a result, whose cases have side effects
		auto f = makeSpecialized(
		    engine,
		    [&](val<uint64_t> k, val<int64_t*> out) -> void {
			    kind.dispatch(
			        k, [&](uint64_t known) { *out = *out + val<int64_t>(static_cast<int64_t>(known % 1000)); },
			        [&](val<uint64_t>& any) { *out = *out + static_cast<val<int64_t>>(any % 1000); });
			    *out = *out + 1;
		    },
		    manual);
		const std::vector<uint64_t> kinds {0, ~uint64_t {0}, uint64_t {1} << 63, 17, 4242};
		for (size_t n = 1; n <= kinds.size(); ++n) {
			for (size_t i = 0; i < n; ++i) {
				result = 5;
				f(kinds[i], &result);
				REQUIRE(result == static_cast<int64_t>(kinds[i] % 1000) + 6);
			}
			REQUIRE(kind.size() == (isInterpreted(engine) ? 0 : std::min<size_t>(n, 4)));
			REQUIRE(kind.isMegamorphic() == (!isInterpreted(engine) && n == 5));
			const auto failures = f.deoptimizations();
			f.specialize();
			for (size_t i = 0; i < n; ++i) {
				result = 0;
				f(kinds[i], &result);
				REQUIRE(result == static_cast<int64_t>(kinds[i] % 1000) + 1);
			}
			REQUIRE(f.deoptimizations() == failures);
		}
	});
}

TEST_CASE("a null pointer is a value like any other", "[specialization][edge]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<int64_t*> pointer;
		auto f = makeSpecialized(
		    engine,
		    [&](val<int64_t*> p) -> val<int64_t> {
			    p = pointer.speculate(p);
			    if (p == nullptr) {
				    return -1;
			    }
			    return *p;
		    },
		    manual);
		int64_t x = 7, y = 8;
		for (int round = 0; round < 3; ++round) {
			REQUIRE(f(nullptr) == -1);
			f.specialize();
			REQUIRE(f(nullptr) == -1);
			REQUIRE(f(&x) == 7);
			REQUIRE(f(&y) == 8);
		}
	});
}

TEST_CASE("an assumption that ends before, during and after a compilation", "[specialization][edge]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		const auto body = [](Assumption& holds) {
			return [&holds](val<int64_t> n, val<int64_t> end) -> val<int64_t> {
				val<int64_t> before = 0;
				for (val<int64_t> i = 0; i < n; i = i + 1) {
					if (i == end) {
						invoke(invalidate, val<Assumption*>(&holds));
					}
					if (holds.isValid()) {
						before = before + 1;
					}
				}
				return before;
			};
		};
		SECTION("before the first") {
			Assumption holds;
			holds.invalidate();
			auto f = makeSpecialized(engine, body(holds), manual);
			REQUIRE(f(5, 100) == 0);
			f.specialize();
			REQUIRE(f(5, 100) == 0);
			REQUIRE(f.deoptimizations() == 0);
		}
		SECTION("in the middle of a loop, by the code itself") {
			Assumption holds;
			auto f = makeSpecialized(engine, body(holds), manual);
			REQUIRE(f(5, 100) == 5);
			f.specialize();
			REQUIRE(f(5, 100) == 5);
			REQUIRE(f(10, 6) == 6);
			REQUIRE(f(10, 100) == 0);
		}
		SECTION("between two compilations") {
			Assumption holds;
			auto f = makeSpecialized(engine, body(holds), manual);
			holds.invalidate();
			f.specialize();
			REQUIRE(f(5, 100) == 0);
			REQUIRE(f.status().speculations.empty());
		}
	});
}

TEST_CASE("two places that share a profile, and a profile of nothing", "[specialization][edge]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<int64_t> shared;
		ConditionProfile condition;
		auto f = makeSpecialized(
		    engine,
		    [&](val<int64_t> a, val<int64_t> b) -> val<int64_t> {
			    val<int64_t> x = shared.speculate(a);
			    val<int64_t> y = shared.dispatch(
			        b, [&](int64_t c) -> val<int64_t> { return x * c; },
			        [&](val<int64_t>& any) -> val<int64_t> { return x * any; });
			    if (condition.branch(val<bool>(true))) { // decided while tracing
				    y = y + 1;
			    }
			    if (condition.branch(a > 100)) { // the same profile, another condition
				    y = y + 2;
			    }
			    return y;
		    },
		    manual);
		const auto check = [&] {
			for (int64_t a : {1, 2, 101}) {
				for (int64_t b : {1, 3, 200}) {
					REQUIRE(f(a, b) == a * b + 1 + (a > 100 ? 2 : 0));
				}
			}
		};
		f.specialize(); // nothing was ever called
		if (!isInterpreted(engine)) {
			REQUIRE(f.mode() == SpecializationMode::Speculate);
		}
		REQUIRE(f(1, 1) == 2);
		f.specialize();
		check();
		f.specialize();
		check();
	});
}

TEST_CASE("guards on the way out of loops and functions", "[specialization][edge]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ConditionProfile stop, skip, first;
		BranchProfile rare;
		auto f = makeSpecialized(
		    engine,
		    [&](val<int64_t*> data, val<int64_t> n) -> val<int64_t> {
			    if (first.branch(n == 0)) {
				    return -1;
			    }
			    val<int64_t> sum = 0;
			    for (val<int64_t> i = 0; i < n; i = i + 1) {
				    val<int64_t> x = data[i];
				    if (stop.branch(x == 100)) {
					    break;
				    }
				    if (skip.branch(x == 50)) {
					    continue;
				    }
				    if (x == 99) {
					    rare.enter();
					    return sum;
				    }
				    sum = sum + x;
			    }
			    return sum * 2;
		    },
		    manual);
		const auto check = [&](std::vector<int64_t> data) {
			int64_t expected = 0;
			int64_t factor = 2;
			for (const auto x : data) {
				if (x == 100) {
					break;
				}
				if (x == 50) {
					continue;
				}
				if (x == 99) {
					factor = 1;
					break;
				}
				expected += x;
			}
			expected = data.empty() ? -1 : expected * factor;
			REQUIRE(f(data.data(), static_cast<int64_t>(data.size())) == expected);
		};
		const std::vector<std::vector<int64_t>> inputs {{1, 2, 3},    {},       {1, 100, 3},    {100},
		                                                {1, 50, 3},   {50, 50}, {1, 99, 3},     {99},
		                                                {50, 100, 1}, {50, 99}, {1, 50, 99, 5}, {1, 2, 50, 3, 100, 4}};
		check(inputs[0]);
		for (const auto& input : inputs) { // every input meets a version that has seen the ones before it
			f.specialize();
			for (const auto& other : inputs) {
				if (&other == &input) {
					break;
				}
				check(other);
			}
			check(input);
		}
	});
}

TEST_CASE("exceptions on both sides of a guard", "[specialization][edge]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<int64_t> value;
		auto f = makeSpecialized(
		    engine,
		    [&](val<int64_t> x) -> val<int64_t> {
			    return value.dispatch(
			               x,
			               [&](int64_t known) -> val<int64_t> {
				               invoke(throwIfOdd, val<int64_t>(known));
				               return known;
			               },
			               [&](val<int64_t>& any) -> val<int64_t> {
				               invoke(throwIfOdd, any);
				               return any;
			               }) +
			           1;
		    },
		    manual);
		for (int round = 0; round < 4; ++round) {
			for (int64_t x = 0; x < 2 * (round + 1); ++x) { // even and odd ones, first unseen, then seen
				if (x % 2 != 0) {
					REQUIRE_THROWS_AS(f(x), std::runtime_error);
				} else {
					REQUIRE(f(x) == x + 1);
				}
			}
			f.specialize();
		}
	});
}

TEST_CASE("functions of every shape", "[specialization][edge]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		SECTION("no argument and no profile") {
			auto f = makeSpecialized(engine, []() -> val<int32_t> { return val<int32_t>(42); }, manual);
			REQUIRE(f() == 42);
			f.specialize();
			REQUIRE(f() == 42);
			REQUIRE(f.status().speculations.empty());
		}
		SECTION("booleans, floating point and pointers") {
			ConditionProfile flag;
			auto f = makeSpecialized(
			    engine,
			    [&](val<bool> b, val<float> x, val<double*> out) -> val<bool> {
				    if (flag.branch(b)) {
					    *out = static_cast<val<double>>(x) * 2.0;
				    }
				    return !b;
			    },
			    manual);
			double out = 0;
			REQUIRE_FALSE(f(true, 1.5f, &out));
			f.specialize();
			REQUIRE_FALSE(f(true, 2.5f, &out));
			REQUIRE(out == 5.0);
			REQUIRE(f(false, 9.0f, &out));
			REQUIRE(out == 5.0);
		}
		SECTION("eight arguments") {
			using Int = val<int64_t>;
			RangeProfile<int64_t> range;
			auto f = makeSpecialized(
			    engine,
			    [&](Int a, Int b, Int c, Int d, Int e, Int g, Int h, Int i) -> Int {
				    return a + b * 2 + c * 3 + d * 4 + e * 5 + g * 6 + h * 7 + range.speculate(i) * 8;
			    },
			    manual);
			REQUIRE(f(1, 1, 1, 1, 1, 1, 1, 1) == 36);
			f.specialize();
			REQUIRE(f(1, 1, 1, 1, 1, 1, 1, 1) == 36);
			REQUIRE(f(1, 1, 1, 1, 1, 1, 1, -100) == -772);
		}
	});
}

TEST_CASE("a range profile that many threads record", "[specialization][edge]") {
	details::RangeProfileStorage storage(true, 64);
	REQUIRE(storage.isEmpty());
	std::vector<std::thread> threads;
	for (int64_t t = 0; t < 4; ++t) {
		threads.emplace_back([&, t] {
			for (int64_t i = 0; i < 5000; ++i) {
				storage.record(static_cast<uint64_t>(t % 2 == 0 ? i * (t + 1) : -i * (t + 1)));
			}
		});
	}
	for (auto& thread : threads) {
		thread.join();
	}
	REQUIRE(static_cast<int64_t>(storage.low()) == -4 * 4999);
	REQUIRE(static_cast<int64_t>(storage.high()) == 3 * 4999);
}

TEST_CASE("a specialized module before it is compiled", "[specialization][edge]") {
	const engine::NautilusEngine engine {engine::Options {}};
	SpecializedModule module(engine);
	REQUIRE(module.mode() == SpecializationMode::Profile);
	REQUIRE(module.getStatistics() == nullptr);
	REQUIRE(module.waitForSpecialization());
	REQUIRE(module.waitForSpecialization(std::chrono::milliseconds(0)));
	REQUIRE(module.releaseReplacedVersions() == 0);
	REQUIRE(module.deoptimizations() == 0);
	REQUIRE(module.lastError() == nullptr);
	const auto status = module.status();
	REQUIRE(status.versions == 0);
	REQUIRE(status.name.find("SpecializationEdgeCaseTest.cpp:") != std::string::npos); // the place of creation
	REQUIRE_FALSE(status.toString().empty());
}

#ifdef ENABLE_TRACING

namespace {

/// The backends: the interpreter does not define what a division by zero does.
template <typename Body>
void forEachCheckedBackend(Body&& body) {
	for (const auto& backend : nautilus::testing::availableBackends()) {
		DYNAMIC_SECTION(backend) {
			auto engine = nautilus::testing::makeEngine(backend);
			body(engine);
		}
	}
}

/// Runs a task at once, on the thread that hands it over.
struct InlineExecutor final : SpecializationExecutor {
	void execute(std::function<void()> task) override {
		task();
	}
};

} // namespace

TEMPLATE_TEST_CASE("specialized divisions throw where others do", "[specialization][edge]", int32_t, uint32_t, int64_t,
                   uint64_t) {
	using Limits = std::numeric_limits<TestType>;
	const auto values = edgeValues<TestType>();
	forEachCheckedBackend([&](engine::NautilusEngine& engine) {
		for (const auto seen : values) { // zero and minus one included: the constant divisor is a bad one then
			CAPTURE(+seen);
			ValueProfile<TestType> value;
			RangeProfile<TestType> range, dividend;
			auto byValue = makeSpecialized(
			    engine,
			    [&](val<TestType> a, val<TestType> b) -> val<TestType> {
				    b = value.speculate(b);
				    return (a / b) ^ (a % b);
			    },
			    manual);
			auto byRange = makeSpecialized(
			    engine,
			    [&](val<TestType> a, val<TestType> b) -> val<TestType> {
				    a = dividend.speculate(a);
				    b = range.speculate(b);
				    return (a / b) ^ (a % b);
			    },
			    manual);
			const auto check = [&](TestType a, TestType b) {
				CAPTURE(+a, +b);
				bool throws = b == 0;
				if constexpr (std::is_signed_v<TestType>) {
					throws = throws || (a == Limits::min() && b == -1);
				}
				if (throws) {
					REQUIRE_THROWS_AS(byValue(a, b), ArithmeticException);
					REQUIRE_THROWS_AS(byRange(a, b), ArithmeticException);
				} else {
					REQUIRE(byValue(a, b) == ((a / b) ^ (a % b)));
					REQUIRE(byRange(a, b) == ((a / b) ^ (a % b)));
				}
			};
			check(seen, seen);
			byValue.specialize();
			byRange.specialize();
			for (const auto a : values) {
				for (const auto b : values) {
					check(a, b);
				}
			}
		}
	});
}

TEST_CASE("the smallest and the largest values of the options", "[specialization][edge]") {
	forEachBackend(
	    [](engine::NautilusEngine& engine) {
		    ValueProfile<int64_t> value;
		    const auto run = [&](SpecializationOptions options, int calls = 40) {
			    options.background = false;
			    auto f = makeSpecialized(
			        engine, [&](val<int64_t> x) -> val<int64_t> { return value.speculate(x) + 1; }, options);
			    for (int64_t i = 0; i < calls; ++i) {
				    REQUIRE(f(i) == i + 1);
			    }
			    REQUIRE(f.lastError() == nullptr);
			    return std::pair(f.mode(), f.specializations());
		    };
		    using std::pair;
		    constexpr auto never = std::numeric_limits<uint64_t>::max();
		    // the threshold is the number of calls before the one that specializes
		    REQUIRE(run({.warmupCalls = 0}, 1) == pair(SpecializationMode::Speculate, 1u));
		    REQUIRE(run({.warmupCalls = 1}, 1) == pair(SpecializationMode::Profile, 0u));
		    REQUIRE(run({.warmupCalls = 1}, 2) == pair(SpecializationMode::Speculate, 1u));
		    REQUIRE(run({.warmupCalls = never}) == pair(SpecializationMode::Profile, 0u));
		    REQUIRE(run({.warmupCalls = 1, .maxSpecializations = 0}) == pair(SpecializationMode::Generic, 0u));
		    // no failure is tolerated: every call finds the version due, until there are enough
		    REQUIRE(run({.warmupCalls = 1, .deoptimizationThreshold = 0, .maxSpecializations = 3}) ==
		            pair(SpecializationMode::Generic, 3u));
		    REQUIRE(run({.warmupCalls = 1, .deoptimizationThreshold = never}) ==
		            pair(SpecializationMode::Speculate, 1u));
		    REQUIRE(run({.warmupCalls = 1, .enabled = false}) == pair(SpecializationMode::Generic, 0u));
		    REQUIRE(run({.warmupCalls = 1, .automatic = false}) == pair(SpecializationMode::Profile, 0u));
	    },
	    false);
}

TEST_CASE("options of the engine that make no sense are ignored", "[specialization][edge]") {
	const auto backend = nautilus::testing::availableBackends().front();
	const auto engine = nautilus::testing::makeEngine(backend, [](engine::Options& options) {
		options.setOption("specialization.warmupCalls", -5);
		options.setOption("specialization.maxSpecializations", std::string("many"));
		options.setOption("specialization.enabled", std::string("perhaps"));
	});
	auto f = makeSpecialized(engine, [](val<int64_t> x) -> val<int64_t> { return x + 1; },
	                         {.warmupCalls = 10, .background = false});
	for (int64_t i = 0; i < 10; ++i) {
		REQUIRE(f(i) == i + 1);
	}
	REQUIRE(f.mode() == SpecializationMode::Profile);
	REQUIRE(f(10) == 11);
	REQUIRE(f.specializations() == 1);
}

TEST_CASE("the number of failures that are tolerated", "[specialization][edge]") {
	const auto engine = nautilus::testing::makeEngine(nautilus::testing::availableBackends().front());
	for (const uint32_t maxFailures : {0u, 1u, 2u, 5u}) {
		CAPTURE(maxFailures);
		uint32_t attempts = 0;
		auto f = makeSpecialized(engine,
		                         [&](val<int64_t> x) -> val<int64_t> {
			                         if (SpecializationContext::current()->mode() == SpecializationMode::Speculate) {
				                         ++attempts;
				                         throw 42; // not even a std::exception
			                         }
			                         return x + 1;
		                         },
		                         {.warmupCalls = 1, .maxFailures = maxFailures, .background = false});
		for (int64_t i = 0; i < 200; ++i) {
			REQUIRE(f(i) == i + 1);
		}
		REQUIRE(attempts == std::max(1u, maxFailures));
		REQUIRE(f.mode() == SpecializationMode::Generic);
		REQUIRE(f.status().lastError == "unknown error");
		REQUIRE_THAT(f.status().toString(),
		             Catch::Matchers::ContainsSubstring(std::to_string(attempts) +
		                                                " failed compilations, the last with: unknown error"));
	}
}

TEST_CASE("a function that fails to compile at first is not created", "[specialization][edge]") {
	const auto engine = nautilus::testing::makeEngine(nautilus::testing::availableBackends().front());
	const auto broken = [](val<int64_t> x) -> val<int64_t> {
		if (SpecializationContext::current() != nullptr) {
			throw std::runtime_error("broken");
		}
		return x;
	};
	REQUIRE_THROWS_AS(makeSpecialized(engine, broken), std::runtime_error);
	REQUIRE(SpecializationContext::current() == nullptr); // nothing of the attempt is left on this thread
	auto f = engine.registerFunction(std::function<val<int64_t>(val<int64_t>)>(broken));
	REQUIRE(f(3) == 3);
}

TEST_CASE("calls go on while a compilation takes its time", "[specialization][edge]") {
	forEachBackend(
	    [](engine::NautilusEngine& engine) {
		    std::promise<void> started, release;
		    auto released = release.get_future().share();
		    std::atomic<bool> blocked {false};
		    ValueProfile<int64_t> value;
		    using Function = SpecializedFunction<int64_t(int64_t)>;
		    auto f = std::make_unique<Function>(
		        engine,
		        [&](val<int64_t> x) -> val<int64_t> {
			        if (SpecializationContext::current()->mode() == SpecializationMode::Speculate &&
			            !blocked.exchange(true)) {
				        started.set_value();
				        released.wait();
			        }
			        return value.speculate(x) + 1;
		        },
		        SpecializationOptions {.warmupCalls = 2});
		    for (int i = 0; i < 3; ++i) {
			    REQUIRE((*f)(6) == 7);
		    }
		    started.get_future().wait();
		    for (int i = 0; i < 100; ++i) {
			    REQUIRE((*f)(6) == 7);
		    }
		    const auto status = f->status(); // does not wait either
		    REQUIRE(status.pending);
		    REQUIRE(status.mode == SpecializationMode::Profile);
		    REQUIRE_FALSE(f->waitForSpecialization(std::chrono::milliseconds(0)));
		    REQUIRE(f->releaseReplacedVersions() == 0);
		    SECTION("and the version is used when it is done") {
			    release.set_value();
			    REQUIRE(f->waitForSpecialization());
			    REQUIRE(f->mode() == SpecializationMode::Speculate);
			    REQUIRE((*f)(6) == 7);
			    REQUIRE(f->releaseReplacedVersions() == 1);
			    REQUIRE((*f)(8) == 9);
		    }
		    SECTION("and the destructor waits for it") {
			    std::atomic<bool> destroyed {false};
			    std::thread owner([&] {
				    f.reset();
				    destroyed = true;
			    });
			    std::this_thread::sleep_for(std::chrono::milliseconds(5));
			    REQUIRE_FALSE(destroyed);
			    release.set_value();
			    owner.join();
			    REQUIRE(destroyed);
		    }
	    },
	    false);
}

TEST_CASE("an executor that runs the task at once", "[specialization][edge]") {
	const auto engine = nautilus::testing::makeEngine(nautilus::testing::availableBackends().front());
	ValueProfile<int64_t> value;
	SpecializedFunction<int64_t(int64_t)>* self = nullptr;
	int events = 0;
	SpecializationOptions options {.warmupCalls = 3, .executor = std::make_shared<InlineExecutor>()};
	options.listener = [&](const SpecializationEvent&) {
		++events;
		if (self != nullptr) { // reading and calling is allowed
			REQUIRE(self->status().versions == 2);
			REQUIRE((*self)(5) == 6);
		}
	};
	SpecializedFunction<int64_t(int64_t)> f(
	    engine,
	    [&](val<int64_t> x) -> val<int64_t> {
		    if (self != nullptr) { // and so is calling the function while it is compiled
			    if ((*self)(5) != 6) {
				    throw std::logic_error("wrong result");
			    }
		    }
		    return value.speculate(x) + 1;
	    },
	    options);
	self = &f;
	for (int i = 0; i < 10; ++i) {
		REQUIRE(f(5) == 6);
	}
	REQUIRE(events == 2);
	REQUIRE(f.specializations() == 1);
	REQUIRE(f.lastError() == nullptr);
}

TEST_CASE("many threads specialize by hand", "[specialization][edge]") {
	const auto engine = nautilus::testing::makeEngine(nautilus::testing::availableBackends().front());
	ValueProfile<int64_t> value;
	auto f = makeSpecialized(engine, [&](val<int64_t> x) -> val<int64_t> { return value.speculate(x) * 2; },
	                         {.warmupCalls = 5, .deoptimizationThreshold = 1, .maxSpecializations = 6});
	std::atomic<int> wrong {0};
	std::vector<std::thread> threads;
	for (int64_t t = 0; t < 4; ++t) {
		threads.emplace_back([&, t] {
			for (int64_t i = 0; i < 30; ++i) {
				wrong += f(i / 10 + t) != 2 * (i / 10 + t);
				if (i % 10 == t) {
					f.specialize();
				}
			}
		});
	}
	for (auto& thread : threads) {
		thread.join();
	}
	REQUIRE(f.waitForSpecialization());
	REQUIRE(wrong == 0);
	REQUIRE(f.specializations() == 6);
	REQUIRE(f.mode() == SpecializationMode::Generic);
	REQUIRE(f.status().versions == 8); // the bound that the documentation gives: maxSpecializations + 2
}

TEST_CASE("executors that end with work left", "[specialization][edge]") {
	REQUIRE(SpecializationExecutor::shared().get() != nullptr);
	{
		const auto one = SpecializationExecutor::shared();
		REQUIRE(one == SpecializationExecutor::shared());
	}
	std::atomic<int> ran {0};
	std::promise<void> started, release;
	auto released = release.get_future().share();
	{
		auto executor = SpecializationExecutor::create(0); // at least one thread
		executor->execute([&] {
			started.set_value();
			released.wait();
			++ran;
		});
		started.get_future().wait();
		for (int i = 0; i < 10; ++i) {
			executor->execute([&] { ++ran; });
		}
		std::thread ender([&] { executor.reset(); });
		std::this_thread::sleep_for(std::chrono::milliseconds(5));
		release.set_value();
		ender.join();
	}
	REQUIRE(ran >= 1); // the one that ran has ended; nothing of the rest runs after the executor is gone
	const int then = ran;
	std::this_thread::yield();
	REQUIRE(ran == then);
}

// ---- random programs -----------------------------------------------------------------------------------------------

namespace {

/// A program is a list of steps on two inputs and an accumulator, each around one profile. The accumulator is brought
/// back to 24 bits and a sign after every step, so that nothing overflows.
struct Step {
	int kind;
	int64_t constant;
};

template <typename Int>
Int bounded(Int x) {
	return (x & 0xffffff) - 0x7fffff;
}

int64_t scale(int64_t x) {
	return x * 3;
}

int64_t runNative(const std::vector<Step>& program, int64_t a, int64_t b) {
	int64_t acc = 1;
	for (const auto& [kind, k] : program) {
		switch (kind) {
		case 0:
			acc += a * k;
			break;
		case 1:
			acc += b != 0 ? acc / b + a % b : k;
			break;
		case 2:
			acc = a < k ? acc + 7 : acc ^ b;
			break;
		case 3:
			acc = b > k ? acc * 5 : acc;
			break;
		case 4:
			acc += (a & 7) * k;
			break;
		case 5:
			for (int64_t i = 0; i < (b & 3); ++i) {
				acc = bounded(acc + (b + i) * k);
			}
			break;
		case 6:
			acc += k;
			break;
		case 7:
			acc = acc % 8 + acc / 4;
			break;
		case 8:
			acc += scale(a);
			break;
		case 9:
			if (a == k) {
				return acc;
			}
			break;
		case 10: // where a conjunction is false or a disjunction is true, one side alone says nothing
			acc += a > k && b > k ? 1 : a > k ? 2 : b > k ? 4 : 8;
			break;
		case 11:
			acc += a == k || b < k ? (a == k ? 16 : 32) : 64;
			break;
		}
		acc = bounded(acc);
	}
	return acc;
}

struct ProgramProfiles {
	ValueProfile<int64_t> value[10], inLoop[10], small[10];
	RangeProfile<int64_t> range[10], accumulator[10];
	ConditionProfile condition[10], exit[10];
	BranchProfile rare[10];
	Assumption fact[10];
	ValueProfile<int64_t (*)(int64_t)> callee[10];
};

val<int64_t> trace(const std::vector<Step>& program, ProgramProfiles& p, val<int64_t> a, val<int64_t> b) {
	val<int64_t> acc = 1;
	for (static_val<size_t> s = 0; s < program.size(); ++s) {
		const size_t i = s;
		const int64_t k = program[i].constant;
		switch (program[i].kind) {
		case 0:
			acc = acc + p.value[i].speculate(a) * k;
			break;
		case 1: {
			val<int64_t> d = p.range[i].speculate(b);
			if (d != 0) {
				acc = acc + acc / d + a % d;
			} else {
				acc = acc + k;
			}
			break;
		}
		case 2:
			if (p.condition[i].branch(a < k)) {
				acc = acc + 7;
			} else {
				acc = acc ^ b;
			}
			break;
		case 3:
			if (b > k) {
				p.rare[i].enter();
				acc = acc * 5;
			}
			break;
		case 4: {
			val<int64_t> low = a & 7;
			acc = acc + p.small[i].dispatch(
			                low, [&](int64_t known) -> val<int64_t> { return known * k; },
			                [&](val<int64_t>& any) -> val<int64_t> { return any * k; });
			break;
		}
		case 5:
			for (val<int64_t> j = 0; j < (b & 3); j = j + 1) {
				const SpeculationScope scope;
				acc = bounded(val<int64_t>(acc + p.inLoop[i].speculate(b + j) * k));
			}
			break;
		case 6:
			if (p.fact[i].isValid()) {
				acc = acc + k;
			} else {
				acc = acc - (-k);
			}
			break;
		case 7:
			acc = p.accumulator[i].speculate(acc);
			acc = acc % 8 + acc / 4;
			break;
		case 8: {
			val<int64_t (*)(int64_t)> f(&scale);
			acc = acc + p.callee[i].dispatch(
			                f, [&](int64_t (*known)(int64_t)) -> val<int64_t> { return invoke(known, a); },
			                [&](val<int64_t (*)(int64_t)>& any) -> val<int64_t> { return any(a); });
			break;
		}
		case 9:
			if (p.exit[i].branch(a == k)) {
				return acc;
			}
			break;
		case 10:
			if (p.condition[i].branch(a > k && b > k)) {
				acc = acc + 1;
			} else if (a > k) {
				acc = acc + 2;
			} else if (b > k) {
				acc = acc + 4;
			} else {
				acc = acc + 8;
			}
			break;
		case 11:
			if (p.condition[i].branch(a == k || b < k)) {
				if (a == k) {
					acc = acc + 16;
				} else {
					acc = acc + 32;
				}
			} else {
				acc = acc + 64;
			}
			break;
		}
		acc = bounded(acc);
	}
	return acc;
}

} // namespace

TEST_CASE("random programs compute the same in every version", "[specialization][edge][random]") {
	forEachBackend(
	    [](engine::NautilusEngine& engine) {
		    const auto backend = engine.getNameOfBackend();
		    const uint32_t programs = backend == "cpp" || backend == "mlir" ? 6 : 40; // they compile slowly
		    for (uint32_t seed = 0; seed < programs; ++seed) {
			    std::mt19937 random(seed);
			    const auto draw = [&](int64_t low, int64_t high) {
				    return low + static_cast<int64_t>(random() % static_cast<uint32_t>(high - low + 1));
			    };
			    std::vector<Step> program(static_cast<size_t>(draw(3, 10)));
			    for (auto& step : program) {
				    step = {static_cast<int>(draw(0, 11)), draw(-20, 20)};
			    }
			    ProgramProfiles profiles;
			    auto f = makeSpecialized(
			        engine,
			        [&](val<int64_t> a, val<int64_t> b) -> val<int64_t> { return trace(program, profiles, a, b); },
			        manual);
			    int64_t a = draw(-20, 20), b = draw(-20, 20);
			    for (int version = 0; version < 5; ++version) {
				    for (int call = 0; call < 30; ++call) {
					    CAPTURE(seed, version, a, b);
					    REQUIRE(f(a, b) == runNative(program, a, b));
					    // mostly what was seen before, then more and more of everything
					    if (draw(0, 9) < version * 2) {
						    a = draw(-20, 20);
						    b = draw(0, 3) == 0 ? draw(-(int64_t {1} << 30), int64_t {1} << 30) : draw(-20, 20);
					    }
				    }
				    if (version == 3) {
					    profiles.fact[static_cast<size_t>(draw(0, 9))].invalidate();
				    }
				    f.specialize();
			    }
			    REQUIRE(f.lastError() == nullptr);
		    }
	    },
	    false);
}

#endif
