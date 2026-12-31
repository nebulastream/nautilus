// Native loops in every combination of how they are written, how, where and on what condition they are left, what else
// is in them and where they are. NativeLoopExitTest.cpp has the shapes that failed once, by name; this test is for
// those that nobody thought of. The shape does not change while a function is traced, so one function has them all.
#include "ExecutionTest.hpp"
#include "nautilus/control_flow.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/region.hpp"
#include "nautilus/static.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdlib>
#include <string>

#ifdef ENABLE_TRACING

namespace nautilus::engine {
namespace {

using V = val<int32_t>;

template <size_t N>
using Names = std::array<const char*, N>;

constexpr Names<6> FORMS {{"while", "do", "for", "whileCond", "doCond", "staticFor"}};
constexpr Names<4> EXITS {{"break", "return", "goto", "Return"}};
constexpr Names<10> CONDITIONS {
    {"if", "ifif", "and", "or", "two", "else", "elseif", "diamondThenExit", "opThenExit", "continue"}};
constexpr Names<3> POSITIONS {{"start", "middle", "end"}};
constexpr Names<10> WORK {
    {"plain", "if", "ifelse", "twoIfs", "innerBreakLoop", "innerFor", "If", "region", "While", "staticFor"}};
constexpr Names<17> CONTEXTS {{"top", "IfThen", "IfElse", "IfBoth", "WhileBody", "ForBody", "region", "outerBreakLoop",
                               "outerFor", "afterIf", "beforeIf", "nativeIf", "WhileCond", "nativeIfElse", "twice",
                               "IfRegion", "NautilusFunction"}};

/// Indexes of the tables above.
struct LoopShape {
	size_t form, exit, condition, position, work, context;

	static constexpr size_t COUNT =
	    FORMS.size() * EXITS.size() * CONDITIONS.size() * POSITIONS.size() * WORK.size() * CONTEXTS.size();

	static LoopShape at(size_t index) {
		auto next = [&](size_t size) {
			const auto digit = index % size;
			index /= size;
			return digit;
		};
		LoopShape s {};
		s.context = next(CONTEXTS.size());
		s.work = next(WORK.size());
		s.position = next(POSITIONS.size());
		s.condition = next(CONDITIONS.size());
		s.exit = next(EXITS.size());
		s.form = next(FORMS.size());
		return s;
	}

	std::string name() const {
		return std::string(FORMS[form]) + "/" + EXITS[exit] + "/" + CONDITIONS[condition] + "/" + POSITIONS[position] +
		       "/" + WORK[work] + "/" + CONTEXTS[context];
	}

	bool isValid() const {
		// a Return may not leave a region or the condition of a loop (NAUT-T005)
		return exit != 3 || (context != 6 && context != 12 && context != 15);
	}

	/// A native loop without a native branch, in the arm or body of an explicit construct: the scope records without
	/// tags until it meets a native branch, so it never sees that the loop repeats, and records until memory is full.
	bool isRecordedForever() const {
		const bool endless = form <= 2;
		const bool inConstruct = context >= 1 && context <= 5;
		const bool noNativeBranch = (work == 0 || work == 6 || work == 8) && condition != 9;
		return exit == 3 && endless && inConstruct && noNativeBranch;
	}
};

LoopShape shape {};

// Macros, as `break`, `continue` and `goto` have to be in the loop itself.
// clang-format off
#define LEAVE { if (shape.exit == 0) { break; } if (shape.exit == 1) { return s + 1000; } goto left; }
#define TEST(P) if (shape.position == P) { \
	if (shape.exit == 3) { \
		if (shape.condition == 0) { If(i >= n, [&] { Return(s + 7); }); } \
		if (shape.condition == 1) { If(i >= n, [&] { If(i % 2 == 0, [&] { Return(s + 7); }); }); } \
		if (shape.condition == 2) { If(i >= n && i % 2 == 0, [&] { Return(s + 7); }); } \
		if (shape.condition == 3) { If(i >= n || s > 200, [&] { Return(s + 7); }); } \
		if (shape.condition == 4) { If(s > 50, [&] { Return(s + 8); }); If(i >= n, [&] { Return(s + 7); }); } \
		if (shape.condition == 5) { If(i < n, [&] { s = s + 3; }, [&] { Return(s + 7); }); } \
		if (shape.condition == 6) { If(i % 3 == 1, [&] { s = s + 2; }, [&] { If(i >= n, [&] { Return(s + 7); }, [&] { s = s + 1; }); }); } \
		if (shape.condition == 7) { If(i >= n, [&] { if (s % 2 == 0) { s = s + 1; } else { s = s + 2; } Return(s + 7); }); } \
		if (shape.condition == 8) { If(i >= n, [&] { s = s * 3; Return(s + 7); }); } \
		if (shape.condition == 9) { if (i < n) { i = i + 1; continue; } If(i >= n, [&] { Return(s + 7); }); } \
	} else { \
		if (shape.condition == 0) { if (i >= n) LEAVE } \
		if (shape.condition == 1) { if (i >= n) { if (i % 2 == 0) LEAVE } } \
		if (shape.condition == 2) { if (i >= n && i % 2 == 0) LEAVE } \
		if (shape.condition == 3) { if (i >= n || s > 200) LEAVE } \
		if (shape.condition == 4) { if (s > 50) LEAVE if (i >= n) LEAVE } \
		if (shape.condition == 5) { if (i < n) { s = s + 3; } else LEAVE } \
		if (shape.condition == 6) { if (i % 3 == 1) { s = s + 2; } else if (i >= n) LEAVE else { s = s + 1; } } \
		if (shape.condition == 7) { if (i >= n) { if (s % 2 == 0) { s = s + 1; } else { s = s + 2; } LEAVE } } \
		if (shape.condition == 8) { if (i >= n) { s = s * 3; LEAVE } } \
		if (shape.condition == 9) { if (i < n) { i = i + 1; continue; } LEAVE } \
	} }
__attribute__((noinline)) void work(V& s, V& i) {
	if (shape.work == 0) { s = s + i; }
	if (shape.work == 1) { if (i % 2 == 0) { s = s + 3; } }
	if (shape.work == 2) { if (i % 2 == 0) { s = s + 3; } else { s = s - 1; } }
	if (shape.work == 3) { if (i % 2 == 0) { s = s + 3; } s = s + 1; if (s % 3 == 0) { s = s + 5; } }
	if (shape.work == 4) { V j = 0; while (true) { if (j >= i) { break; } j = j + 1; s = s + j; } }
	if (shape.work == 5) { for (V j = 0; j < i; j = j + 1) { s = s + j; } }
	if (shape.work == 6) { If(i % 2 == 0, [&] { s = s + 3; }, [&] { s = s - 1; }); }
	if (shape.work == 7) { region([&] { if (i % 2 == 0) { s = s + 3; } }); }
	if (shape.work == 8) { V j = 0; While([&] { return j < i; }, [&] { s = s + 2; j = j + 1; }); }
	if (shape.work == 9) { for (static_val<int> j = 0; j < 2; ++j) { if (s % 2 == 0) { s = s + 3; } s = s + 1; } }
}
#define BODY TEST(0) work(s, i); TEST(1) s = s + 1; i = i + 1; TEST(2)
__attribute__((noinline)) V loop(V n, V s) {
	V i = 0;
	if (shape.form == 0) { while (true) { BODY } }
	else if (shape.form == 1) { do { BODY } while (true); }
	else if (shape.form == 2) { for (;; s = s + 1) { BODY } }
	else if (shape.form == 3) { while (i < n + 3) { BODY } }
	else if (shape.form == 4) { do { BODY } while (i < n + 3); }
	else { for (static_val<int> k = 0; k < 3; ++k) { BODY } }
	s = s + 100;
left:
	return s + i;
}
NautilusFunction loopFunction {"native_loop_shape", [](V n, V s) { return loop(n, s); }};
V loopInContext(V n) {
	V r = n;
	switch (shape.context) {
	case 0: return loop(n, 0);
	case 1: If(n > 3, [&] { r = loop(n, 0); }); return r;
	case 2: If(n > 3, [&] { r = r + 1; }, [&] { r = loop(n, 0); }); return r;
	case 3: If(n > 3, [&] { r = loop(n, 0); }, [&] { r = loop(n + 2, 1); }); return r;
	case 4: { V k = 0; While([&] { return k < 3; }, [&] { r = r + loop(n, k); k = k + 1; }); return r; }
	case 5: For(V(0), V(3), [&](V& k) { r = r + loop(k, r % 5); }); return r;
	case 6: region([&] { r = loop(n, 0); }); return r + 1;
	case 7: { V k = 0; while (true) { r = r + loop(k, 0); if (k >= 3) { break; } k = k + 1; } return r; }
	case 8: for (V k = 0; k < 3; k = k + 1) { r = r + loop(k, 0); } return r;
	case 9: if (n > 4) { r = r + 1; } else { r = r * 2; } return loop(n, r % 7);
	case 10: r = loop(n, 0); if (r > 20) { r = r - 5; } return r * 2;
	case 11: if (n > 4) { r = loop(n, 0); } return r + 1;
	case 12: { V k = 0; While([&] { V m = loop(k, 0); return m < 1200 && k < 4; }, [&] { r = r + k; k = k + 1; }); return r; }
	case 13: if (n > 4) { r = loop(n, 0); } else { r = loop(n + 1, 2); } return r + 1;
	case 14: r = loop(n, 0); r = r + loop(n + 1, 1); return r;
	case 15: If(n > 3, [&] { region([&] { r = loop(n, 0); }); r = r + 1; }); return r;
	default: return loopFunction(n, V(0)) + 1;
	}
}
// clang-format on

// ---- C++ state that a static_val tracks ----------------------------------------------------------------------------

constexpr Names<8> WRITTEN {"ifArm", "elseArm", "bothArms", "nestedIf", "loopBody", "forBody", "helper", "earlyBreak"};
constexpr Names<6> BETWEEN {{"nothing", "op", "ifMerge", "breakLoop", "region", "If"}};
constexpr Names<13> USES {{"unused", "extraOp", "otherOp", "constant", "assignConstant", "operand", "tripCount",
                           "extraIf", "extraRegion", "extraReturn", "extraLoop", "condition", "opThenIf"}};

struct StateShape {
	size_t written, between, use;
};

StateShape stateShape {};

// clang-format off
__attribute__((noinline)) void setBehind(V x, static_val<bool>& d) { if (x > 5) { d = true; } }
V trackedState(V x) {
	static_val<bool> d = false;
	V r = x + 1;
	switch (stateShape.written) {
	case 0: if (x > 5) { d = true; r = r + 1; } break;
	case 1: if (x > 5) { r = r + 1; } else { d = true; r = r - 1; } break;
	case 2: if (x > 5) { r = r + 1; d = true; } else { r = r * 3; } break;
	case 3: if (x > 2) { r = r + 1; if (x > 5) { d = true; r = r + 2; } r = r + 3; } break;
	case 4: { V i = 0; while (true) { if (i >= 3) { break; } if (i * 2 + x - 4 > 5) { d = true; r = r + 1; } i = i + 1; } break; }
	case 5: for (V i = 0; i < 3; i = i + 1) { if (i * 2 + x - 4 > 5) { d = true; r = r + 1; } r = r + 2; } break;
	case 6: setBehind(x, d); break;
	case 7: { V i = 0; while (i < 4) { if (i + x > 5) { d = true; break; } i = i + 1; } r = r + i; break; }
	default: break;
	}
	switch (stateShape.between) {
	case 0: break;
	case 1: r = r + 5; break;
	case 2: r = r + 5; if (r % 2 == 0) { r = r + 1; } break;
	case 3: { V i = 0; while (true) { if (i >= x) { break; } i = i + 1; r = r + 1; } break; }
	case 4: region([&] { r = r * 2; }); break;
	case 5: If(r > 8, [&] { r = r - 2; }); break;
	default: break;
	}
	const bool s = d;
	switch (stateShape.use) {
	case 0: break;
	case 1: if (s) { r = r * 2; } break;
	case 2: if (s) { r = r * 2; } else { r = r - 3; } break;
	case 3: r = r * (s ? 7 : 3); break;
	case 4: { V q = 0; q = s ? 7 : 3; r = r + q; break; }
	case 5: { V a = x * 2, b = x + 40; r = r + (s ? a : b); break; }
	case 6: for (static_val<int> i = 0; i < (s ? 4 : 2); ++i) { r = r * 2; } break;
	case 7: if (s) { if (r > 7) { r = r * 2; } } break;
	case 8: if (s) { region([&] { r = r * 2; }); } break;
	case 9: if (s) { return r * 100; } break;
	case 10: if (s) { V i = 0; while (true) { if (i >= x) { break; } i = i + 1; r = r + 3; } } break;
	case 11: if (s ? val<bool>(x > 8) : val<bool>(x > 3)) { r = r + 50; } break;
	case 12: if (s) { r = r * 2; } if (x > 9) { r = r + 100; } break;
	default: break;
	}
	return r + 1;
}
// clang-format on

/// A backend that compiles fast: what is tested is the tracer.
NautilusEngine compilingEngine(bool continueAfterMerge) {
	const auto backends = testing::availableBackends();
	const bool hasTbc = std::find(backends.begin(), backends.end(), "tbc") != backends.end();
	return testing::makeEngine(hasTbc ? "tbc" : backends.front(), [&](Options& options) {
		options.setOption("tracing.continueAfterMerge", continueAfterMerge);
	});
}

void checkAgainst(const NautilusEngine& interpreter, const NautilusEngine& compiler, V (*function)(V)) {
	auto expected = interpreter.registerFunction(function);
	auto compiled = compiler.registerFunction(function);
	for (int32_t n = -1; n < 10; ++n) {
		INFO("n = " << n);
		REQUIRE(compiled(n) == expected(n));
	}
}

} // namespace

TEST_CASE("Native loop shapes: every way to leave a loop") {
	// 47 is prime to the size of every dimension, so the 2,500 shapes have every pair of values of two dimensions.
	// NAUTILUS_LOOP_SHAPES_STEP=1 runs all 117,000, in some minutes.
	const char* chosen = std::getenv("NAUTILUS_LOOP_SHAPES_STEP");
	const size_t step = chosen != nullptr ? std::strtoul(chosen, nullptr, 10) : 47;
	REQUIRE(step > 0);
	const bool continueAfterMerge = GENERATE(true, false);
	CAPTURE(continueAfterMerge);
	const auto interpreter = testing::makeEngine("interpreter");
	const auto compiler = compilingEngine(continueAfterMerge);
	for (size_t index = 0; index < LoopShape::COUNT; index += step) {
		shape = LoopShape::at(index);
		if (!shape.isValid() || shape.isRecordedForever()) {
			continue;
		}
		INFO(shape.name());
		checkAgainst(interpreter, compiler, loopInContext);
	}
}

TEST_CASE("Native loop shapes: C++ state in a static_val") {
	const bool continueAfterMerge = GENERATE(true, false);
	CAPTURE(continueAfterMerge);
	const auto interpreter = testing::makeEngine("interpreter");
	const auto compiler = compilingEngine(continueAfterMerge);
	for (stateShape.written = 0; stateShape.written < WRITTEN.size(); ++stateShape.written) {
		for (stateShape.between = 0; stateShape.between < BETWEEN.size(); ++stateShape.between) {
			for (stateShape.use = 0; stateShape.use < USES.size(); ++stateShape.use) {
				INFO(WRITTEN[stateShape.written] << "/" << BETWEEN[stateShape.between] << "/" << USES[stateShape.use]);
				checkAgainst(interpreter, compiler, trackedState);
			}
		}
	}
}

} // namespace nautilus::engine

#endif
