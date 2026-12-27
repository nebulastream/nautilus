// The life of specialized functions: modules, background compilation, failures, options, reports.
#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/specialization/specialized_function.hpp"
#include "nautilus/specialization/specialized_module.hpp"
#include <algorithm>
#include <atomic>
#include <catch2/catch_all.hpp>
#include <deque>
#include <limits>
#include <memory>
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

/// Runs the tasks when the test says so.
struct ManualExecutor final : SpecializationExecutor {
	std::deque<std::function<void()>> tasks;
	bool refuse = false;

	void execute(std::function<void()> task) override {
		if (refuse) {
			throw std::runtime_error("the pool is shut down");
		}
		tasks.push_back(std::move(task));
	}
	void run() {
		while (!tasks.empty()) {
			tasks.front()();
			tasks.pop_front();
		}
	}
};

int64_t twice(int64_t x) {
	return 2 * x;
}
int64_t negated(int64_t x) {
	return -x;
}

} // namespace

TEST_CASE("the functions of a specialized module share their versions", "[specialization][module]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<int64_t> factor;
		ConditionProfile negative;
		SpecializedModule module(engine, manual);
		module.registerFunction<val<int64_t>(val<int64_t>, val<int64_t>)>(
		    "scale", [&](val<int64_t> x, val<int64_t> f) { return x * factor.speculate(f); });
		module.registerFunction<void(val<int64_t*>)>("clamp", [&](val<int64_t*> p) {
			if (negative.branch(*p < 0)) {
				*p = 0;
			}
		});
		REQUIRE_THROWS_AS((module.getFunction<int64_t(int64_t, int64_t)>("scale")), std::logic_error);
		REQUIRE_THROWS_AS(module.specialize(), std::logic_error);
		REQUIRE_THROWS_AS(module.registerFunction<void(val<int64_t>)>("clamp", [](val<int64_t>) {}),
		                  std::invalid_argument);
		module.compile();
		REQUIRE_THROWS_AS(module.compile(), std::logic_error);
		REQUIRE_THROWS_AS(module.registerFunction<void(val<int64_t>)>("late", [](val<int64_t>) {}), std::logic_error);
		SpecializedModule versions(engine, [] { return std::make_shared<int>(1); });
		REQUIRE_THROWS_AS(versions.registerFunction<void(val<int64_t>)>("late", [](val<int64_t>) {}), std::logic_error);
		REQUIRE_THROWS_AS(module.getFunction<void(int64_t*)>("scale"), std::invalid_argument);
		REQUIRE_THROWS_AS(module.getFunction<void(int64_t*)>("nothing"), std::invalid_argument);

		auto scale = module.getFunction<int64_t(int64_t, int64_t)>("scale");
		auto clamp = module.getFunction<void(int64_t*)>("clamp");
		auto check = [&](int64_t x, int64_t f) {
			REQUIRE(scale(x, f) == x * f);
			int64_t value = x;
			clamp(&value);
			REQUIRE(value == std::max<int64_t>(x, 0));
		};
		check(5, 3);
		module.specialize();
		check(6, 3);
		REQUIRE(module.deoptimizations() == 0);
		check(-6, 4);
		REQUIRE(module.deoptimizations() == (isInterpreted(engine) ? 0 : 2));
		module.specialize();
		check(-6, 4);
		check(6, 3);
		REQUIRE(module.deoptimizations() == (isInterpreted(engine) ? 0 : 2));
		REQUIRE(module.specializations() == (isInterpreted(engine) ? 0 : 2));
	});
}

TEST_CASE("the integer range that a profile has seen", "[specialization][speculation]") {
	auto check = []<typename T>(T, std::vector<T> warm, std::vector<T> outside, bool guarded) {
		forEachBackend([&](engine::NautilusEngine& engine) {
			RangeProfile<T> profile;
			auto f = makeSpecialized(
			    engine,
			    [&](val<T> x, val<int64_t> y) -> val<int64_t> {
				    return static_cast<val<int64_t>>(profile.speculate(x)) ^ y;
			    },
			    manual);
			REQUIRE(profile.isEmpty());
			for (const auto x : warm) {
				REQUIRE(f(x, 1) == (static_cast<int64_t>(x) ^ 1));
			}
			f.specialize();
			for (const auto x : warm) {
				REQUIRE(f(x, 1) == (static_cast<int64_t>(x) ^ 1));
			}
			REQUIRE(f.deoptimizations() == 0);
			for (const auto x : outside) {
				REQUIRE(f(x, 1) == (static_cast<int64_t>(x) ^ 1));
			}
			if (isInterpreted(engine)) {
				return;
			}
			REQUIRE(f.deoptimizations() == (guarded ? outside.size() : 0));
			REQUIRE(f.status().speculations.size() == (guarded ? 1 : 0));
			warm.insert(warm.end(), outside.begin(), outside.end());
			REQUIRE(profile.low() == *std::min_element(warm.begin(), warm.end()));
			REQUIRE(profile.high() == *std::max_element(warm.begin(), warm.end()));
		});
	};
	constexpr auto min64 = std::numeric_limits<int64_t>::min(), max64 = std::numeric_limits<int64_t>::max();
	// the interval is rounded outward: [1, 7], [-8, 3], [-4, -1], [0, 0]
	check(int64_t {}, {1, 5, 7}, {0, 8, -1, min64, max64}, true);
	check(int64_t {}, {-5, 3}, {4, -9, min64, max64}, true);
	check(int64_t {}, {-3, -2}, {0, -5, 1}, true);
	check(int64_t {}, {0}, {1, -1}, true);
	check(int64_t {}, {min64, max64}, {0, 1, -1}, false);
	check(int64_t {}, {min64, 3}, {4, max64}, true);
	check(int8_t {}, {0, 100}, {-1, -128}, true); // no value of the type is above
	check(int8_t {}, {-128, 127}, {0}, false);
	check(uint8_t {}, {0, 200}, {100, 255}, false);
	check(uint8_t {}, {3, 9}, {0, 16, 255}, true);
	check(uint32_t {}, {1, 1000}, {0, 1024, ~uint32_t {0}}, true);
	check(int32_t {}, {-1}, {0, -2, std::numeric_limits<int32_t>::min()}, true);
}

TEST_CASE("profiles of pointers to objects and functions", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		using Function = int64_t (*)(int64_t);
		const int64_t a = 3, b = 40;
		ValueProfile<const int64_t*> table;
		ValueProfile<Function> callee;
		auto f = makeSpecialized(
		    engine,
		    [&](val<const int64_t*> p, val<Function> g, val<int64_t> x) -> val<int64_t> {
			    val<int64_t> r = *table.speculate(p);
			    // a call of a known function instead of an indirect one
			    return r + callee.dispatch(
			                   g, [&](Function known) -> val<int64_t> { return invoke(known, x); },
			                   [&](val<Function>& any) -> val<int64_t> { return any(x); });
		    },
		    manual);
		auto check = [&](const int64_t* p, Function g) {
			REQUIRE(f(p, g, 7) == *p + g(7));
		};
		check(&a, twice);
		f.specialize();
		check(&a, twice);
		REQUIRE(f.deoptimizations() == 0);
		check(&b, twice);
		check(&a, negated);
		if (!isInterpreted(engine)) {
			REQUIRE(f.deoptimizations() == 2);
			REQUIRE(callee.size() == 2);
		}
		f.specialize();
		for (const auto* p : {&a, &b}) {
			check(p, twice);
			check(p, negated);
		}
		REQUIRE(f.deoptimizations() == (isInterpreted(engine) ? 0 : 2));
	});
}

TEST_CASE("interpreted functions have a life without versions", "[specialization][module]") {
	engine::Options options;
	options.setOption("engine.Compilation", false);
	const engine::NautilusEngine engine(options);
	ValueProfile<int64_t> value;
	auto f = makeSpecialized(engine, [&](val<int64_t> x) -> val<int64_t> { return value.speculate(x) + 1; },
	                         {.warmupCalls = 0});
	for (int i = 0; i < 100; ++i) {
		REQUIRE(f(i) == i + 1);
	}
	REQUIRE(f.waitForSpecialization());
	REQUIRE(f.releaseReplacedVersions() == 0);
	const auto status = f.status();
	REQUIRE(status.mode == SpecializationMode::Generic);
	REQUIRE(status.versions == 1);
	REQUIRE(status.specializations == 0);
	REQUIRE_FALSE(status.pending);
}

#ifdef ENABLE_TRACING

TEST_CASE("no call waits for a background specialization", "[specialization][module]") {
	forEachBackend(
	    [](engine::NautilusEngine& engine) {
		    const auto executor = std::make_shared<ManualExecutor>();
		    ValueProfile<int64_t> factor;
		    auto body = [&](val<int64_t> x, val<int64_t> f) -> val<int64_t> {
			    return x * factor.speculate(f);
		    };
		    auto f = std::make_unique<SpecializedFunction<int64_t(int64_t, int64_t)>>(
		        engine, body,
		        SpecializationOptions {.warmupCalls = 3, .deoptimizationThreshold = 2, .executor = executor});
		    for (int64_t i = 0; i < 20; ++i) {
			    REQUIRE((*f)(i, 5) == i * 5);
		    }
		    REQUIRE(f->mode() == SpecializationMode::Profile);
		    REQUIRE(executor->tasks.size() == 1); // one, however many calls come
		    REQUIRE(f->status().pending);
		    REQUIRE_FALSE(f->waitForSpecialization(std::chrono::milliseconds(1)));
		    executor->run();
		    REQUIRE(f->mode() == SpecializationMode::Speculate);
		    REQUIRE(f->waitForSpecialization());
		    REQUIRE(f->specializations() == 1);

		    for (int64_t i = 0; i < 20; ++i) {
			    REQUIRE((*f)(i, 6) == i * 6);
		    }
		    REQUIRE(executor->tasks.size() == 1);
		    f->specialize(); // by hand, before the task runs, which then has nothing to do
		    REQUIRE(f->specializations() == 2);
		    executor->run();
		    REQUIRE(f->specializations() == 2);

		    // a task that is queued outlives its function
		    f = std::make_unique<SpecializedFunction<int64_t(int64_t, int64_t)>>(
		        engine, body, SpecializationOptions {.warmupCalls = 0, .executor = executor});
		    REQUIRE((*f)(1, 6) == 6);
		    REQUIRE(executor->tasks.size() == 1);
		    f.reset();
		    executor->run();
	    },
	    false);
}

TEST_CASE("specialization on the shared executor", "[specialization][module]") {
	forEachBackend(
	    [](engine::NautilusEngine& engine) {
		    ValueProfile<int64_t> divisor;
		    auto f = makeSpecialized(
		        engine, [&](val<int64_t> x, val<int64_t> d) -> val<int64_t> { return x / divisor.speculate(d); },
		        {.warmupCalls = 5, .deoptimizationThreshold = 2});
		    for (int64_t d : {8, 5}) {
			    for (int64_t i = 0; i < 10; ++i) {
				    REQUIRE(f(i * 100, d) == i * 100 / d);
			    }
			    REQUIRE(f.waitForSpecialization());
		    }
		    REQUIRE(f.specializations() == 2);
		    REQUIRE(f.lastError() == nullptr);
	    },
	    false);
	REQUIRE(SpecializationExecutor::shared() != nullptr);
}

TEST_CASE("an executor runs every task", "[specialization][module]") {
	const auto executor = SpecializationExecutor::create(3);
	std::atomic<int> sum {0};
	for (int i = 1; i <= 100; ++i) {
		executor->execute([&, i] { sum += i; });
	}
	while (sum != 5050) {
		std::this_thread::yield();
	}
	REQUIRE(sum == 5050);
}

TEST_CASE("failed specializations back off and end in generic code", "[specialization][module]") {
	forEachBackend(
	    [](engine::NautilusEngine& engine) {
		    int speculateFails = 0;
		    bool genericFails = false;
		    std::vector<std::string> events;
		    ValueProfile<int64_t> value;
		    auto body = [&](val<int64_t> x) -> val<int64_t> {
			    const auto mode = SpecializationContext::current()->mode();
			    if (mode == SpecializationMode::Speculate && speculateFails != 0) {
				    --speculateFails;
				    throw std::runtime_error("too large");
			    }
			    if (mode == SpecializationMode::Generic && genericFails) {
				    throw std::runtime_error("no memory");
			    }
			    return value.speculate(x) + 1;
		    };
		    SpecializationOptions options {.warmupCalls = 10, .maxFailures = 2, .background = false, .name = "f"};
		    options.listener = [&](const SpecializationEvent& event) {
			    REQUIRE(event.name == "f");
			    events.push_back(std::string(event.mode == SpecializationMode::Profile     ? "profile"
			                                 : event.mode == SpecializationMode::Speculate ? "speculate"
			                                                                               : "generic") +
			                     (event.error.empty() ? "" : ":" + std::string(event.error)) +
			                     (event.final ? "!" : ""));
			    throw std::runtime_error("a listener must not disturb a call");
		    };
		    auto call = [](auto& f, int times) {
			    for (int i = 0; i < times; ++i) {
				    REQUIRE(f(4) == 5);
			    }
		    };
		    using Events = std::vector<std::string>;
		    SECTION("one failure is forgotten") {
			    speculateFails = 1;
			    auto f = makeSpecialized(engine, body, options);
			    call(f, 20);
			    REQUIRE(events == Events {"profile", "speculate:too large"});
			    REQUIRE(f.lastError() != nullptr);
			    REQUIRE(f.mode() == SpecializationMode::Profile);
			    call(f, 20);
			    REQUIRE(events == Events {"profile", "speculate:too large", "speculate"});
			    REQUIRE(f.mode() == SpecializationMode::Speculate);
			    REQUIRE_FALSE(f.status().gaveUp);
			    REQUIRE(f.status().failures == 1);
		    }
		    SECTION("a function that cannot be specialized becomes generic") {
			    speculateFails = -1;
			    auto f = makeSpecialized(engine, body, options);
			    call(f, 100);
			    REQUIRE(events == Events {"profile", "speculate:too large", "speculate:too large", "generic"});
			    REQUIRE(f.mode() == SpecializationMode::Generic);
			    REQUIRE(f.specializations() == 0);
		    }
		    SECTION("a function that cannot be compiled again stays as it is") {
			    speculateFails = -1;
			    genericFails = true;
			    auto f = makeSpecialized(engine, body, options);
			    call(f, 1000);
			    REQUIRE(events ==
			            Events {"profile", "speculate:too large", "speculate:too large", "generic:no memory!"});
			    REQUIRE(f.mode() == SpecializationMode::Profile);
			    const auto status = f.status();
			    REQUIRE(status.gaveUp);
			    REQUIRE(status.failures == 3);
			    REQUIRE(status.lastError == "no memory");
			    REQUIRE_THROWS_AS(f.specialize(), std::runtime_error); // by hand it reports to the caller
			    speculateFails = 0;
			    f.specialize();
			    REQUIRE_FALSE(f.status().gaveUp);
			    call(f, 10);
		    }
		    SECTION("an executor that refuses") {
			    const auto executor = std::make_shared<ManualExecutor>();
			    executor->refuse = true;
			    options.background = true;
			    options.executor = executor;
			    auto f = makeSpecialized(engine, body, options);
			    call(f, 15);
			    REQUIRE(f.status().lastError == "the pool is shut down");
			    REQUIRE_FALSE(f.status().pending);
			    executor->refuse = false;
			    call(f, 20);
			    executor->run();
			    REQUIRE(f.mode() == SpecializationMode::Speculate);
		    }
	    },
	    false);
}

TEST_CASE("the options of the engine win over the ones in the code", "[specialization][module]") {
	ValueProfile<int64_t> value;
	auto body = [&](val<int64_t> x) -> val<int64_t> {
		return value.speculate(x) + 1;
	};
	const auto run = [&](auto... set) {
		const auto engine = nautilus::testing::makeEngine(nautilus::testing::availableBackends().front(),
		                                                  [&](engine::Options& options) {
			                                                  (void) options;
			                                                  (options.setOption(set.first, set.second), ...);
		                                                  });
		auto f = makeSpecialized(engine, body,
		                         {.warmupCalls = 1000000, .deoptimizationThreshold = 1000000, .background = false});
		for (int64_t i = 0; i < 50; ++i) {
			REQUIRE(f(i) == i + 1);
		}
		return std::pair(f.mode(), f.specializations());
	};
	using std::pair;
	const pair warm {"specialization.warmupCalls", 5};
	REQUIRE(run() == pair(SpecializationMode::Profile, 0u));
	REQUIRE(run(pair {"specialization.enabled", false}, warm) == pair(SpecializationMode::Generic, 0u));
	REQUIRE(run(warm) == pair(SpecializationMode::Speculate, 1u));
	REQUIRE(run(warm, pair {"specialization.maxSpecializations", 0}) == pair(SpecializationMode::Generic, 0u));
	REQUIRE(run(warm, pair {"specialization.background", true}).second <= 1u);
	ValueProfile<int64_t> fresh;
	const auto engine =
	    nautilus::testing::makeEngine(nautilus::testing::availableBackends().front(), [](engine::Options& options) {
		    options.setOption("specialization.deoptimizationThreshold", 1);
	    });
	auto f = makeSpecialized(engine, [&](val<int64_t> x) -> val<int64_t> { return fresh.speculate(x) + 1; },
	                         {.warmupCalls = 1, .background = false});
	for (const int64_t x : {1, 1, 1, 2, 2, 2}) {
		REQUIRE(f(x) == x + 1);
	}
	REQUIRE(f.specializations() == 2);
}

TEST_CASE("the status says what a version relies on and which guard failed", "[specialization][module]") {
	forEachBackend(
	    [](engine::NautilusEngine& engine) {
		    ValueProfile<int32_t> op;
		    RangeProfile<int64_t> range;
		    ConditionProfile negative, never;
		    BranchProfile rare;
		    Assumption fact;
		    SpecializationOptions options = manual;
		    options.name = "query";
		    auto f = makeSpecialized(
		        engine,
		        [&](val<int32_t> o, val<int64_t> x) -> val<int64_t> {
			        o = op.speculate(o);
			        x = range.speculate(x);
			        if (negative.branch(x < 0)) {
				        x = 0;
			        }
			        if (x > 1000) {
				        rare.enter();
				        if (never.branch(x > 2000)) {
					        x = 1;
				        }
			        }
			        if (fact.isValid()) {
				        x = x + 1;
			        } else {
				        x = x + val<int64_t>(1);
			        }
			        return x + static_cast<val<int64_t>>(o);
		        },
		        options);
		    REQUIRE(f(-3, 5) == 3);
		    REQUIRE(f.status().speculations.empty());
		    f.specialize();
		    auto status = f.status();
		    REQUIRE(status.name == "query");
		    REQUIRE(status.versions == 2);
		    REQUIRE(status.compileTime.count() > 0);
		    std::vector<std::string> assumptions;
		    for (const auto& speculation : status.speculations) {
			    assumptions.push_back(speculation.assumption);
			    REQUIRE(speculation.file.find("SpecializedModuleTest.cpp") != std::string::npos);
			    REQUIRE(speculation.line != 0);
		    }
		    REQUIRE(assumptions == std::vector<std::string> {"value is -3", "value in [1, 7]", "condition is false",
		                                                     "branch is not reached", "code is not reached",
		                                                     "assumption holds"});
		    REQUIRE_FALSE(status.lastFailedGuard.has_value());

		    REQUIRE(f(-3, 9) == 7);
		    REQUIRE(f.status().lastFailedGuard->assumption == "value in [1, 7]");
		    REQUIRE(f(4, 5) == 10);
		    REQUIRE(f.status().lastFailedGuard->assumption == "value is -3");
		    f.specialize();
		    REQUIRE(f(4, 9) == 14);

		    // the counters survive the versions they belong to
		    REQUIRE(f.deoptimizations() == 2);
		    REQUIRE(f.releaseReplacedVersions() == 2);
		    REQUIRE(f.releaseReplacedVersions() == 0);
		    REQUIRE(f(-3, 9) == 7);
		    status = f.status();
		    REQUIRE(status.versions == 1);
		    REQUIRE(status.deoptimizations == 2);
		    REQUIRE(status.lastFailedGuard->assumption == "value is -3");
		    const auto text = status.toString();
		    REQUIRE(text.find("query: specialized, 2 specializations, 2 failed guards, 1 versions") == 0);
		    REQUIRE(text.find("relies on: value in [1, 15] at ") != std::string::npos);
		    REQUIRE(text.find("last failed guard: value is -3 at ") != std::string::npos);
	    },
	    false);
}

TEST_CASE("a profiling version has no failed guards", "[specialization][module]") {
	forEachBackend(
	    [](engine::NautilusEngine& engine) {
		    BranchProfile rare;
		    auto f = makeSpecialized(
		        engine,
		        [&](val<int64_t> x) -> val<int64_t> {
			        if (x > 5) {
				        rare.enter();
				        x = x * 2;
			        }
			        return x;
		        },
		        manual);
		    REQUIRE(f(7) == 14);
		    REQUIRE(rare.wasEntered());
		    REQUIRE(f.deoptimizations() == 0);
	    },
	    false);
}

TEST_CASE("a range that was seen makes a division cheap", "[specialization][speculation]") {
	for (const auto& backend : nautilus::testing::availableBackends({"tbc", "cpp", "asmjit"})) {
		DYNAMIC_SECTION(backend) {
			auto engine = nautilus::testing::makeEngine(backend);
			RangeProfile<int64_t> dividend, divisor;
			auto f = makeSpecialized(
			    engine,
			    [&](val<int64_t> a, val<int64_t> b) -> val<int64_t> {
				    a = dividend.speculate(a);
				    return a / divisor.speculate(b) + a % 8;
			    },
			    manual);
			REQUIRE(f(100, 7) == 18);
			f.specialize();
			REQUIRE(f(100, 7) == 18);
			REQUIRE(f(-100, 7) == -18);
			const auto statistics = f.getStatistics();
			for (const char* name : {"specialization.uncheckedDivisions", "specialization.reducedDivisions"}) {
				INFO(name);
				const auto* count = statistics->find(name);
				REQUIRE(count != nullptr);
				REQUIRE(std::get<int64_t>(*count) >= 1);
			}
		}
	}
}

TEST_CASE("functions come and go while threads call and compile", "[specialization][module][stress]") {
	forEachBackend(
	    [](engine::NautilusEngine& engine) {
		    for (int round = 0; round < 6; ++round) {
			    ValueProfile<int64_t> factor;
			    RangeProfile<int64_t> range;
			    ConditionProfile odd;
			    std::atomic<int> compiled {0};
			    SpecializationOptions options {.warmupCalls = 20, .deoptimizationThreshold = 2};
			    options.listener = [&](const SpecializationEvent&) {
				    ++compiled;
			    };
			    auto f = makeSpecialized(
			        engine,
			        [&](val<int64_t> a, val<int64_t> b) -> val<int64_t> {
				        val<int64_t> r = range.speculate(a) * factor.speculate(b);
				        if (odd.branch(a % 2 == 1)) {
					        r = r + 1;
				        }
				        return r;
			        },
			        options);
			    std::atomic<int> wrong {0};
			    std::vector<std::thread> threads;
			    for (int t = 0; t < 3; ++t) {
				    threads.emplace_back([&, t] {
					    for (int64_t i = 0; i < 400; ++i) {
						    const int64_t a = i < 200 ? 2 * (i % 10) : i, b = i < 300 ? 3 : 3 + t;
						    wrong += f(a, b) != a * b + (a % 2 == 1 ? 1 : 0);
						    if (i % 100 == 0) {
							    wrong += f.status().versions == 0;
						    }
					    }
				    });
			    }
			    for (auto& thread : threads) {
				    thread.join();
			    }
			    REQUIRE(wrong == 0);
			    REQUIRE(f.lastError() == nullptr);
			    f.releaseReplacedVersions(); // no call runs; a compilation may
			    REQUIRE(f(4, 3) == 12);
			    // and the function goes away, whether something is queued, running or done
		    }
	    },
	    false);
}

#endif
