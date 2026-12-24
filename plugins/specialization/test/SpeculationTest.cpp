// Speculative specialization: profiles, guards, deoptimization and the versions of a `SpecializedFunction`.
#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/region.hpp"
#include "nautilus/specialization/specialized_function.hpp"
#include <algorithm>
#include <atomic>
#include <catch2/catch_all.hpp>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

using namespace nautilus;
using nautilus::testing::forEachBackend;

namespace {

/// Specializes only when told to, so that a test controls what each version has seen.
const SpecializationOptions manual {.warmupCalls = 0, .automatic = false};

bool isInterpreted(const engine::NautilusEngine& engine) {
#ifdef ENABLE_TRACING
	return !engine.isCompiled();
#else
	(void) engine;
	return true;
#endif
}

int64_t native(int64_t x) {
	return x * 3 + 1;
}

enum class Kind : int32_t { Add = 1, Sub = 2, Mul = -3 };

std::atomic<int> nativeCalls {0};
void countCall() {
	++nativeCalls;
}
void fail() {
	throw std::runtime_error("negative");
}

} // namespace

TEST_CASE("a value that never changes becomes a constant", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<int64_t> divisor;
		auto f = makeSpecialized(
		    engine,
		    [&](val<int64_t> a, val<int64_t> b) -> val<int64_t> {
			    b = divisor.speculate(b);
			    return a / b + a % b;
		    },
		    manual);
		REQUIRE(f(100, 8) == 16);
		if (isInterpreted(engine)) {
			REQUIRE(f.mode() == SpecializationMode::Generic);
			REQUIRE(divisor.size() == 0);
			f.specialize();
			REQUIRE(f.specializations() == 0);
			return;
		}
		REQUIRE(f.mode() == SpecializationMode::Profile);
		REQUIRE(divisor.size() == 1);

		f.specialize();
		REQUIRE(f.mode() == SpecializationMode::Speculate);
		REQUIRE(f(100, 8) == 16);
		REQUIRE(f(-100, 8) == -16);
		REQUIRE(f.deoptimizations() == 0);

		// another value takes the generic path of the same version, and is recorded
		REQUIRE(f(100, 7) == 16);
		REQUIRE(f(100, 7) == 16);
		REQUIRE(f.deoptimizations() == 2);
		REQUIRE(divisor.size() == 2);

		f.specialize(); // two values: `speculate` gives up
		REQUIRE(f(100, 7) == 16);
		REQUIRE(f(100, 9) == 12);
		REQUIRE(f.deoptimizations() == 2);
	});
}

TEST_CASE("a function specializes itself when it is warm", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<int32_t> op;
		auto f = makeSpecialized(engine,
		                         [&](val<int32_t> code, val<int64_t> a, val<int64_t> b) -> val<int64_t> {
			                         auto apply = [&](int32_t c) -> val<int64_t> {
				                         return c == 0 ? a + b : c == 1 ? a - b : c == 2 ? a * b : a;
			                         };
			                         return op.dispatch(code, apply, [&](val<int32_t>& c) -> val<int64_t> {
				                         val<int64_t> r = a;
				                         if (c == 0) {
					                         r = a + b;
				                         } else if (c == 1) {
					                         r = a - b;
				                         } else if (c == 2) {
					                         r = a * b;
				                         }
				                         return r;
			                         });
		                         },
		                         {.warmupCalls = 10, .deoptimizationThreshold = 3, .background = false});
		auto oracle = [](int32_t c, int64_t a, int64_t b) {
			return c == 0 ? a + b : c == 1 ? a - b : c == 2 ? a * b : a;
		};
		for (int phase = 0; phase < 8; ++phase) {
			for (int i = 0; i < 20; ++i) {
				const int32_t c = i % (phase + 1);
				REQUIRE(f(c, i, 5) == oracle(c, i, 5));
			}
		}
		if (isInterpreted(engine)) {
			return;
		}
		REQUIRE(op.isMegamorphic());
		REQUIRE(f.lastError() == nullptr);
		// at most one version for each of the four values and one for "any"
		REQUIRE(f.specializations() >= 2);
		REQUIRE(f.specializations() <= 6);
		const auto failures = f.deoptimizations();
		for (int i = 0; i < 50; ++i) {
			REQUIRE(f(i, i, 5) == oracle(i, i, 5));
		}
		REQUIRE(f.deoptimizations() == failures);
	});
}

TEST_CASE("a guard that fails in the middle of a loop keeps all state", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ConditionProfile negative;
		auto f = makeSpecialized(
		    engine,
		    [&](val<int64_t*> in, val<int64_t*> out, val<int64_t> n) -> val<int64_t> {
			    val<int64_t> sum = 0;
			    for (val<int64_t> i = 0; i < n; i = i + 1) {
				    val<int64_t> x = in[i];
				    sum = sum + 1; // a side effect in front of the guard, and one behind it
				    out[i] = x;
				    if (negative.branch(x < 0)) {
					    x = invoke(native, x);
				    }
				    sum = sum + x;
				    out[i] = out[i] + x;
			    }
			    return sum;
		    },
		    manual);
		std::vector<int64_t> in(50), out(50);
		auto check = [&] {
			int64_t sum = 0;
			std::vector<int64_t> expected(in.size());
			for (size_t i = 0; i < in.size(); ++i) {
				const auto x = in[i] < 0 ? native(in[i]) : in[i];
				sum += 1 + x;
				expected[i] = in[i] + x;
			}
			REQUIRE(f(in.data(), out.data(), static_cast<int64_t>(in.size())) == sum);
			REQUIRE(out == expected);
		};
		for (size_t i = 0; i < in.size(); ++i) {
			in[i] = static_cast<int64_t>(i * 7);
		}
		check();
		f.specialize();
		check();
		REQUIRE(f.deoptimizations() == 0);
		in[20] = -4;
		in[33] = -5;
		check();
		if (!isInterpreted(engine)) {
			REQUIRE(f.deoptimizations() == 1); // behind the first failure the generic loop runs
		}
		f.specialize();
		check();
		if (!isInterpreted(engine)) {
			REQUIRE(f.deoptimizations() == 1);
		}
	});
}

TEST_CASE("code that never ran is compiled when it does", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		BranchProfile rare;
		ValueProfile<int64_t> scale;
		auto f = makeSpecialized(
		    engine,
		    [&](val<int64_t> a, val<int64_t> s) -> val<int64_t> {
			    val<int64_t> r = a;
			    if (a > 100) {
				    rare.enter();
				    r = r * scale.speculate(s); // the profile of code that did not run is empty
			    }
			    return r + 1;
		    },
		    manual);
		REQUIRE(f(5, 2) == 6);
		f.specialize();
		REQUIRE(f(5, 2) == 6);
		REQUIRE(f(200, 2) == 401);
		if (!isInterpreted(engine)) {
			REQUIRE(rare.wasEntered());
			REQUIRE(f.deoptimizations() == 2); // the branch, and the empty profile in it
			REQUIRE(scale.size() == 1);
		}
		f.specialize();
		REQUIRE(f(200, 2) == 401);
		REQUIRE(f(200, 3) == 601);
	});
}

TEST_CASE("an invalidated assumption switches to the general code", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		Assumption fixed;
		int64_t table = 5;
		auto f = makeSpecialized(
		    engine,
		    [&](val<int64_t> a) -> val<int64_t> {
			    if (fixed.isValid()) {
				    return a + table; // the value of today, as a constant
			    }
			    val<int64_t*> address(&table);
			    return a + *address;
		    },
		    manual);
		REQUIRE(f(1) == 6);
		f.specialize();
		REQUIRE(f(1) == 6);
		fixed.invalidate();
		table = 9;
		REQUIRE_FALSE(fixed.isCurrentlyValid());
		REQUIRE(f(1) == 10);
		if (!isInterpreted(engine)) {
			REQUIRE(f.deoptimizations() == 1);
		}
		f.specialize();
		table = 10;
		REQUIRE(f(1) == 11);
		if (!isInterpreted(engine)) {
			REQUIRE(f.deoptimizations() == 1); // no guard is left
		}
	});
}

TEST_CASE("guards in regions and nested scopes", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<int64_t> first, second, third;
		auto f = makeSpecialized(
		    engine,
		    [&](val<int64_t> n, val<int64_t> a, val<int64_t> b, val<int64_t> c) -> val<int64_t> {
			    val<int64_t> sum = 0;
			    for (val<int64_t> i = 0; i < n; i = i + 1) {
				    region([&] {
					    // no scope of its own: the generic code reaches to the end of the guard
					    val<int64_t> x = first.speculate(a);
					    if (x > i) {
						    sum = sum + x * i;
					    }
				    });
				    {
					    SpeculationScope inner;
					    val<int64_t> y = second.speculate(b);
					    sum = sum + y * 2;
				    }
				    sum = sum + i;
			    }
			    val<int64_t> z = third.speculate(c);
			    return sum + z * 5;
		    },
		    manual);
		auto oracle = [](int64_t n, int64_t a, int64_t b, int64_t c) {
			int64_t sum = 0;
			for (int64_t i = 0; i < n; ++i) {
				sum += (a > i ? a * i : 0) + b * 2 + i;
			}
			return sum + c * 5;
		};
		REQUIRE(f(10, 4, 5, 6) == oracle(10, 4, 5, 6));
		f.specialize();
		for (int64_t a : {4, 40}) {
			for (int64_t b : {5, 50}) {
				for (int64_t c : {6, 60}) {
					REQUIRE(f(10, a, b, c) == oracle(10, a, b, c));
				}
			}
		}
		f.specialize();
		REQUIRE(f(10, 40, 50, 60) == oracle(10, 40, 50, 60));
	});
}

TEST_CASE("specialized functions without a result and with exceptions", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ConditionProfile valid;
		auto f = makeSpecialized(
		    engine,
		    [&](val<int64_t*> p) -> void {
			    if (valid.branch(*p < 0)) {
				    invoke(fail);
			    }
			    *p = *p + 1;
			    invoke(countCall);
		    },
		    manual);
		int64_t x = 1;
		nativeCalls = 0;
		f(&x);
		f.specialize();
		f(&x);
		REQUIRE(x == 3);
		x = -1;
		REQUIRE_THROWS_AS(f(&x), std::runtime_error);
		REQUIRE(x == -1);
		REQUIRE(nativeCalls == 2);
		f.specialize();
		REQUIRE_THROWS_AS(f(&x), std::runtime_error);
		x = 5;
		f(&x);
		REQUIRE(x == 6);
	});
}

TEST_CASE("profiles of enums and narrow integers", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<Kind> kind;
		ValueProfile<int8_t> narrow;
		auto f = makeSpecialized(
		    engine,
		    [&](val<Kind> k, val<int8_t> n) -> val<int64_t> {
			    val<int64_t> x = static_cast<val<int64_t>>(narrow.speculate(n));
			    return kind.dispatch(
			        k,
			        [&](Kind c) -> val<int64_t> { return c == Kind::Add   ? x + 10
				                                         : c == Kind::Sub ? x - 10
				                                                          : x * 10; },
			        [&](val<Kind>& c) -> val<int64_t> {
				        val<int64_t> r = x * 10;
				        if (c == Kind::Add) {
					        r = x + 10;
				        } else if (c == Kind::Sub) {
					        r = x - 10;
				        }
				        return r;
			        });
		    },
		    manual);
		for (int round = 0; round < 3; ++round) {
			REQUIRE(f(Kind::Mul, -2) == -20);
			REQUIRE(f(Kind::Add, -2) == 8);
			if (round == 1) {
				REQUIRE(f(Kind::Sub, -128) == -138);
			}
			f.specialize();
		}
		REQUIRE(f(Kind::Sub, -128) == -138);
		REQUIRE(f(Kind::Mul, 127) == 1270);
	});
}

TEST_CASE("the number of specializations is bounded", "[specialization][speculation]") {
	forEachBackend(
	    [](engine::NautilusEngine& engine) {
		    ValueProfile<int64_t> profiles[6];
		    auto f = makeSpecialized(
		        engine,
		        [&](val<int64_t> a) -> val<int64_t> {
			        val<int64_t> sum = 0;
			        for (static_val<int> i = 0; i < 6; ++i) {
				        sum = sum + profiles[i].speculate(a + static_cast<int64_t>(i));
			        }
			        return sum;
		        },
		        {.warmupCalls = 1, .deoptimizationThreshold = 1, .maxSpecializations = 2, .background = false});
		    for (int64_t i = 0; i < 40; ++i) {
			    REQUIRE(f(i) == 6 * i + 15);
		    }
		    REQUIRE(f.specializations() <= 2);
		    REQUIRE(f.lastError() == nullptr);
	    },
	    false);
}

TEST_CASE("without a context a value profile only records nothing", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<int64_t> value;
		BranchProfile rare;
		ConditionProfile condition;
		auto f = engine.registerFunction(std::function([&](val<int64_t> a) -> val<int64_t> {
			a = value.speculate(a);
			if (condition.branch(a > 10)) {
				rare.enter();
				return a * 2;
			}
			return a;
		}));
		REQUIRE(f(3) == 3);
		REQUIRE(f(30) == 60);
		REQUIRE(value.size() == 0);
		REQUIRE_FALSE(rare.wasEntered());
		REQUIRE(condition.isValid());
	});
}

TEST_CASE("a specialized function is called from many threads", "[specialization][speculation]") {
	forEachBackend([](engine::NautilusEngine& engine) {
		ValueProfile<int64_t> factor;
		ConditionProfile odd;
		auto f = makeSpecialized(engine,
		                         [&](val<int64_t> a, val<int64_t> b) -> val<int64_t> {
			                         val<int64_t> r = a * factor.speculate(b);
			                         if (odd.branch(a % 2 == 1)) {
				                         r = r + 1;
			                         }
			                         return r;
		                         },
		                         {.warmupCalls = 50, .deoptimizationThreshold = 5, .maxSpecializations = 8});
		std::atomic<int> wrong {0};
		std::vector<std::thread> threads;
		for (int t = 0; t < 4; ++t) {
			threads.emplace_back([&, t] {
				for (int64_t i = 0; i < 2000; ++i) {
					const int64_t b = i < 1000 ? 3 : 3 + t;
					const int64_t a = i < 500 ? 2 * i : i;
					wrong += f(a, b) != a * b + (a % 2 == 1 ? 1 : 0);
				}
			});
		}
		for (auto& thread : threads) {
			thread.join();
		}
		REQUIRE(wrong == 0);
		REQUIRE(f.waitForSpecialization());
		REQUIRE(f.lastError() == nullptr);
		if (!isInterpreted(engine)) {
			REQUIRE(f.specializations() >= 1);
		}
	});
}

#ifdef ENABLE_TRACING
TEST_CASE("the code behind a guard is folded on every backend", "[specialization][speculation]") {
	for (const std::string backend : {"tbc", "tbc-jit", "cpp", "asmjit"}) {
		const auto available = nautilus::testing::availableBackends();
		if (std::find(available.begin(), available.end(), backend) == available.end()) {
			continue;
		}
		DYNAMIC_SECTION(backend) {
			auto engine = nautilus::testing::makeEngine(backend);
			ValueProfile<int64_t> mode;
			auto f = makeSpecialized(
			    engine,
			    [&](val<int64_t> m, val<int64_t> x) -> val<int64_t> {
				    m = mode.speculate(m);
				    if (m == 1) {
					    x = x + 1;
				    } else if (m == 2) {
					    x = x * 3;
				    }
				    return x;
			    },
			    manual);
			REQUIRE(f(2, 5) == 15);
			f.specialize();
			REQUIRE(f(2, 5) == 15);
			REQUIRE(f(1, 5) == 6);
			REQUIRE(f(3, 5) == 5);
			const auto statistics = f.getStatistics();
			REQUIRE(statistics != nullptr);
			// both comparisons with the constant that the guard passed, and the second `m == 2` where it failed: the
			// conversion folds what repeats a branch, the pass of the plugin what follows from one
			int64_t folded = 0;
			for (const auto* name : {"conversion.foldedBranches", "specialization.foldedBranches"}) {
				if (const auto* count = statistics->find(name)) {
					folded += std::get<int64_t>(*count);
				}
			}
			REQUIRE(folded == 3);
		}
	}
}

TEST_CASE("the default engine specializes and promotes", "[specialization][speculation]") {
	const engine::NautilusEngine engine {engine::Options {}};
	ValueProfile<int64_t> divisor;
	auto f = makeSpecialized(engine,
	                         [&](val<int64_t> a, val<int64_t> b) -> val<int64_t> { return a / divisor.speculate(b); },
	                         {.warmupCalls = 10, .deoptimizationThreshold = 2, .background = false});
	for (int64_t i = 0; i < 200; ++i) {
		const int64_t b = i < 100 ? 8 : 5;
		REQUIRE(f(i * 13, b) == i * 13 / b);
	}
	REQUIRE(f.specializations() >= 1);
	REQUIRE(f.lastError() == nullptr);
}
#endif
