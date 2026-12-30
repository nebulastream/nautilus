// `tracing.sanitize` (docs/tracing.md): what it rejects, and that it leaves a valid program alone. That it accepts
// every program of the program tests, and that their traces are the same with and without it, is checked there
// (`checkTrace` in common/ProgramTest.cpp).

#include "ExecutionTest.hpp"
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/region.hpp"
#include "nautilus/select.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace nautilus::engine {

#ifdef ENABLE_TRACING

namespace {

using I = val<int64_t>;
using Program = I (*)(I);

std::string backend() {
	const auto backends = testing::availableBackends({"tbc", "asmjit", "cpp", "mlir"});
	return backends.empty() ? std::string() : backends.front();
}

NautilusEngine sanitizing() {
	return testing::makeEngine(backend(), [](Options& options) { options.setOption("tracing.sanitize", true); });
}

/// What the sanitizer says about @p program, empty if it takes it.
std::string problemOf(Program program) {
	auto engine = sanitizing();
	try {
		engine.registerFunction(program);
	} catch (const std::exception& e) {
		return e.what();
	}
	return {};
}

/// The sanitizer rejects @p program with one of @p codes, or the compiled function is right: a compiler that sees C++
/// state which differs per path may copy the code behind the merge, and then every path has its own trace.
bool rejectedOrRight(Program program, const std::vector<std::string>& codes) {
	auto engine = sanitizing();
	auto interpreter = testing::makeEngine("interpreter");
	auto expected = interpreter.registerFunction(program);
	try {
		auto compiled = engine.registerFunction(program);
		for (const int64_t x : {1, 20}) {
			CHECK(compiled(x) == expected(x));
		}
		return false;
	} catch (const std::exception& e) {
		const std::string message = e.what();
		CAPTURE(message);
		CHECK(std::any_of(codes.begin(), codes.end(), [&](const auto& code) { return message.starts_with(code); }));
		return true;
	}
}

} // namespace

TEST_CASE("Trace sanitizer: C++ state that differs per path", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	const std::vector<std::string> codes {"NAUT-T006 ", "NAUT-T007 "};
	int rejected = 0;
	// a constant operand
	rejected += rejectedOrRight(
	    +[](I x) -> I {
		    int64_t k = 1;
		    I r = x;
		    if (x > 10) {
			    k = 2;
			    r = r + 100;
		    }
		    r = r * 3;
		    return r + k;
	    },
	    codes);
	// a constant that a val is made of
	rejected += rejectedOrRight(
	    +[](I x) -> I {
		    int64_t k = 1;
		    I r = x;
		    if (x > 10) {
			    k = 2;
			    r = r + 100;
		    }
		    r = r * 3;
		    I c = k;
		    return r + c;
	    },
	    codes);
	// which operations follow
	rejected += rejectedOrRight(
	    +[](I x) -> I {
		    bool doubled = false;
		    I r = x;
		    if (x > 10) {
			    doubled = true;
			    r = r + 1;
		    }
		    r = r + 5;
		    if (doubled) {
			    r = r * 2;
		    }
		    return r;
	    },
	    codes);
	// an operand of a select
	rejected += rejectedOrRight(
	    +[](I x) -> I {
		    int64_t k = 1;
		    if (x > 10) {
			    k = 2;
		    }
		    return select(x > 3, x, I(k));
	    },
	    codes);
	CHECK(rejected > 0);
}

TEST_CASE("Trace sanitizer: the function that is called differs per path", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	rejectedOrRight(
	    +[](I x) -> I {
		    static auto first = NautilusFunction {"sanitizerFirst", +[](I a) -> I { return a + 1000; }};
		    static auto second = NautilusFunction {"sanitizerSecond", +[](I a) -> I { return a + 2000; }};
		    auto* callee = &first;
		    I r = x;
		    if (x > 10) {
			    callee = &second;
			    r = r + 100;
		    }
		    r = r * 3;
		    return (*callee)(r);
	    },
	    {"NAUT-T007 "});
}

TEST_CASE("Trace sanitizer: C++ state that a region sets is used behind it", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	// A later pass skips the region, and `k` is 1 in it. Without the sanitizer, the arm that this pass records
	// subtracts 1 where the C++ subtracts 5.
	const auto problem = problemOf(+[](I x) -> I {
		int64_t k = 1;
		I r = x;
		region([&] {
			k = 5;
			r = r + 1;
		});
		if (x > 10) {
			r = r + k;
		} else {
			r = r - k;
		}
		return r;
	});
	CAPTURE(problem);
	CHECK((problem.starts_with("NAUT-T006 ") || problem.starts_with("NAUT-T007 ")));
}

namespace {
int64_t runs = 0;
} // namespace

TEST_CASE("Trace sanitizer: a body that is another one in every run", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	runs = 0;
	// also without a branch, where the tracer runs the body once
	CHECK(problemOf(+[](I x) -> I { return x + ++runs; }).starts_with("NAUT-T006 "));
	// a further operation, and one that is missing
	runs = 0;
	CHECK(problemOf(+[](I x) -> I { return ++runs > 1 ? I(x + 1) : x; }).starts_with("NAUT-T007 "));
	runs = 0;
	CHECK(problemOf(+[](I x) -> I { return ++runs > 1 ? x : I(x + 1); }).starts_with("NAUT-T007 "));
	// the second iteration of a loop
	const auto problem = problemOf(+[](I x) -> I {
		I r = 0;
		int64_t k = 0;
		While([&] { return r < x; }, [&] { r = r + ++k; });
		return r;
	});
	CAPTURE(problem);
	CHECK(problem.starts_with("NAUT-T006 "));
}

namespace {
I* outside = nullptr;
std::optional<I> kept;
} // namespace

TEST_CASE("Trace sanitizer: NAUT-T008 an operand that the path did not compute", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	SECTION("made outside of the traced function") {
		I value = 5;
		outside = &value;
		CHECK(problemOf(+[](I x) -> I { return x + *outside; }).starts_with("NAUT-T008 "));
		outside = nullptr;
	}
	SECTION("kept from another path") {
		kept.reset();
		const auto problem = problemOf(+[](I x) -> I {
			I r = x + 1;
			if (x > 10) {
				kept.emplace(x * 7);
				r = r + 1;
			} else if (kept) {
				r = r + *kept;
			}
			return r;
		});
		CAPTURE(problem);
		CHECK(problem.starts_with("NAUT-T008 "));
		kept.reset();
	}
}

TEST_CASE("Trace sanitizer: NAUT-T009 a static_val that outlives the code that made it", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	// never destroyed: the destructor would take a static_val from another trace
	alignas(static_val<int>) static std::byte storage[sizeof(static_val<int>)];
	const auto problem = problemOf(+[](I x) -> I {
		new (storage) static_val<int>(3);
		return x + 1;
	});
	CAPTURE(problem);
	CHECK(problem.starts_with("NAUT-T009 "));
}

TEST_CASE("Trace sanitizer: a problem is reported, not thrown, where a destructor finds it", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	// the destructor is a traced operation that the second run does with another operand
	struct AddsAtTheEnd {
		I& target;
		int64_t by;
		~AddsAtTheEnd() {
			target = target + by;
		}
	};
	runs = 0;
	const auto problem = problemOf(+[](I x) -> I {
		I r = x;
		{
			AddsAtTheEnd guard {r, ++runs};
		}
		return r;
	});
	CAPTURE(problem);
	CHECK(problem.starts_with("NAUT-T006 "));
}

TEST_CASE("Trace sanitizer: a valid program compiles and is counted", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	const auto program = +[](I x) -> I {
		I sum = 0;
		for (static_val<int> i = 0; i < 3; ++i) {
			if (x > i) {
				sum = sum + i;
			}
		}
		For(I(0), x, I(1), [&](const I& i) {
			region([&] { sum = sum + i; });
			If(sum > 100, [] { Break(); });
		});
		while (sum > 50) {
			sum = sum - 7;
		}
		return sum;
	};
	auto interpreter = testing::makeEngine("interpreter");
	auto expected = interpreter.registerFunction(program);
	auto engine = sanitizing();
	auto compiled = engine.registerFunction(program);
	for (const int64_t x : {-1, 0, 1, 2, 3, 40}) {
		CAPTURE(x);
		CHECK(compiled(x) == expected(x));
	}
	const auto counter = [](const auto& function, const char* key) -> int64_t {
		const auto statistics = function.getStatistics();
		REQUIRE(statistics != nullptr);
		const auto* value = statistics->find(key);
		return value == nullptr ? 0 : std::get<int64_t>(*value);
	};
	CHECK(counter(compiled, "tracing.sanitizer.operations") > 0);
	CHECK(counter(compiled, "tracing.sanitizer.passes") > 1);
}

TEST_CASE("Trace sanitizer: more branches than paths that can be run", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	// 2^40 paths; a side of a branch that was seen once is not looked for again
	auto engine = sanitizing();
	auto compiled = engine.registerFunction(+[](I x) -> I {
		I r = 0;
		for (static_val<int> i = 0; i < 40; ++i) {
			if (x > i) {
				r = r + 1;
			}
		}
		return r;
	});
	CHECK(compiled(17) == 17);
	const auto statistics = compiled.getStatistics();
	REQUIRE(statistics != nullptr);
	const auto* passes = statistics->find("tracing.sanitizer.passes");
	REQUIRE(passes != nullptr);
	CHECK(std::get<int64_t>(*passes) <= 42);
}

#endif // ENABLE_TRACING

} // namespace nautilus::engine
