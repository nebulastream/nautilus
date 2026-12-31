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
#include "nautilus/val_std.hpp"
#include <algorithm>
#include <catch2/catch_all.hpp>
#include <cstddef>
#include <cstdint>
#include <new>
#include <optional>
#include <random>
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
		for (const int64_t x : {1, 12, 20}) {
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
	// both sides of every branch, and then some of the paths
	const auto* passes = statistics->find("tracing.sanitizer.passes");
	REQUIRE(passes != nullptr);
	CHECK(std::get<int64_t>(*passes) > 256);
	CHECK(std::get<int64_t>(*passes) <= 42 + 256);
	const auto* incomplete = statistics->find("tracing.sanitizer.incompleteFunctions");
	REQUIRE(incomplete != nullptr);
	CHECK(std::get<int64_t>(*incomplete) == 1);
}

TEST_CASE("Trace sanitizer: C++ state that differs for a combination of branches", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	// k is an old one only if the first If is not taken and the second one is
	const Program program = +[](I x) -> I {
		I r = x;
		int64_t k = 0;
		If(x > 10, [&] { k = 100; });
		If(x < 15, [&] { r = r + k; });
		return r;
	};
	CHECK(rejectedOrRight(program, {"NAUT-T006 "}));
	auto engine = testing::makeEngine(backend(), [](Options& options) {
		options.setOption("tracing.sanitize", true);
		options.setOption("tracing.sanitizePaths", 0);
	});
	CHECK_NOTHROW(engine.registerFunction(program)); // each side of each branch alone does not show it
}

namespace {

/// Destroyed objects are noticed in the result.
struct Owner {
	int64_t value;
	explicit Owner(int64_t v) : value(v) {
	}
	Owner(const Owner& other) : value(other.value) {
	}
	Owner& operator=(const Owner&) = default;
	~Owner() {
		value = -1;
	}
};

} // namespace

TEST_CASE("Trace sanitizer: an object that is moved out of the body of a loop", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	// `last` takes the storage of `next` over, and the next iteration makes its object there
	const auto problem = problemOf(+[](I x) -> I {
		val<Owner> last(x);
		for (I i = 0; i < x; i = i + 1) {
			val<Owner> next(i);
			last = std::move(next);
		}
		I result = last.get(&Owner::value);
		return result;
	});
	CAPTURE(problem);
	CHECK(problem.starts_with("NAUT-T008 "));
	CHECK(problemOf(+[](I x) -> I {
		      val<Owner> last(x);
		      for (I i = 0; i < x; i = i + 1) {
			      val<Owner> next(i);
			      last = next;
		      }
		      I result = last.get(&Owner::value);
		      return result;
	      }).empty());
}

TEST_CASE("Trace sanitizer: an object that is moved on one path only", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	CHECK(rejectedOrRight(
	    +[](I x) -> I {
		    val<Owner> a(x);
		    val<Owner> b(x + 1);
		    If(x > 10, [&] { b = std::move(a); });
		    I result = b.get(&Owner::value);
		    return result;
	    },
	    {"NAUT-T007 "}));
}

namespace {

__attribute__((noinline)) void addUpTo(I& x, int64_t n) {
	for (I i = 0; i < n; i = i + 1) {
		x = x + i;
	}
}
/// A compiler makes one call of the two, whose return address, and so the tag of what it records, is the same.
__attribute__((noinline)) void addOnEitherSide(I& condition, I& x) {
	if (condition > 10) {
		addUpTo(x, 2);
	} else {
		addUpTo(x, 5);
	}
}
/// The same with a static_val, which tells the calls apart.
__attribute__((noinline)) void addUpToTracked(I& x, int64_t bound) {
	static_val<int64_t> n = bound;
	for (I i = 0; i < int64_t {n}; i = i + 1) {
		x = x + i;
	}
}
__attribute__((noinline)) void addTrackedOnEitherSide(I& condition, I& x) {
	if (condition > 10) {
		addUpToTracked(x, 2);
	} else {
		addUpToTracked(x, 5);
	}
}

} // namespace

TEST_CASE("Trace sanitizer: a compiler makes one call of those on both sides of a branch", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	rejectedOrRight(
	    +[](I x) -> I {
		    I r = x;
		    addOnEitherSide(x, r);
		    return r;
	    },
	    {"NAUT-T006 ", "NAUT-T007 "});
	CHECK_FALSE(rejectedOrRight(
	    +[](I x) -> I {
		    I r = x;
		    addTrackedOnEitherSide(x, r);
		    return r;
	    },
	    {}));
}

namespace {

/// A random program on four variables and three C++ integers that nothing tracks.
struct Node {
	enum Kind : uint8_t { Add, AddState, SetState, CountState, Select, NativeIf, ExplicitIf, Region, Loop } kind;
	uint32_t a, b, c;
	int64_t number;
	std::vector<Node> then, otherwise;
};
std::vector<Node> randomProgram;

std::vector<Node> randomBlock(std::mt19937& random, int& budget, int depth) {
	std::vector<Node> block;
	const auto below = [&](uint32_t n) {
		return static_cast<uint32_t>(random()) % n;
	};
	for (auto count = 1 + below(4); count > 0 && budget > 0; --count, --budget) {
		const auto kind = depth < 3 && below(100) < 45 ? Node::NativeIf + below(4) : below(5);
		block.push_back({static_cast<Node::Kind>(kind), below(4), below(4), below(3), 1 + below(12), {}, {}});
		if (kind >= Node::NativeIf) {
			block.back().then = randomBlock(random, budget, depth + 1);
			if (kind <= Node::ExplicitIf && below(2) == 0) {
				block.back().otherwise = randomBlock(random, budget, depth + 1);
			}
		}
	}
	return block;
}

void run(const std::vector<Node>& block, std::vector<I>& v, std::vector<int64_t>& state) {
	for (static_val<size_t> i = 0; i < block.size(); ++i) {
		const auto& node = block[size_t {i}];
		switch (node.kind) {
		case Node::Add:
			v[node.a] = v[node.a] * 3 + v[node.b];
			break;
		case Node::AddState:
			v[node.a] = v[node.b] + state[node.c];
			break;
		case Node::SetState:
			state[node.c] = node.number;
			break;
		case Node::CountState:
			++state[node.c];
			break;
		case Node::Select:
			v[node.a] = select(v[node.b] > node.number, v[node.a], v[node.b]);
			break;
		case Node::NativeIf:
			if (v[node.a] > node.number) {
				run(node.then, v, state);
			} else {
				run(node.otherwise, v, state);
			}
			break;
		case Node::ExplicitIf:
			If(v[node.a] > node.number, [&] { run(node.then, v, state); }, [&] { run(node.otherwise, v, state); });
			break;
		case Node::Region:
			region([&] { run(node.then, v, state); });
			break;
		case Node::Loop:
			for (I k = 0; k < node.number % 4; k = k + 1) {
				run(node.then, v, state);
			}
			break;
		}
	}
}

} // namespace

TEST_CASE("Trace sanitizer: random programs with untracked state are rejected or right", "[sanitizer]") {
	if (backend().empty()) {
		SKIP("No compilation backend available");
	}
	const Program program = +[](I x) -> I {
		std::vector<I> v;
		v.reserve(4);
		v.push_back(x);
		v.push_back(x + 3);
		v.push_back(7 - x);
		v.push_back(I(1));
		std::vector<int64_t> state {1, 2, 3};
		run(randomProgram, v, state);
		return v[0] + v[1] * 5 + v[2] * 7 + v[3] * 11;
	};
	int right = 0, rejected = 0;
	for (uint32_t seed = 0; seed < 200; ++seed) {
		CAPTURE(seed);
		std::mt19937 random(seed);
		int budget = 6 + static_cast<int>(seed % 20);
		randomProgram = randomBlock(random, budget, 0);
		++(rejectedOrRight(program, {"NAUT-T006 ", "NAUT-T007 "}) ? rejected : right);
	}
	CHECK(right > 0);
	CHECK(rejected > 0);
	randomProgram.clear();
}

#endif // ENABLE_TRACING

} // namespace nautilus::engine
