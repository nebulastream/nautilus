#include "ProgramTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/function.hpp"
#include "nautilus/nautilus_function.hpp"
#include "nautilus/region.hpp"
#include "nautilus/static.hpp"
#include "nautilus/val.hpp"
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <source_location>
#include <string>
#include <unistd.h>
#include <vector>

#ifdef ENABLE_TRACING
// Only the white-box tests below reach past the engine API into the tracer and the
// conversion, and they only exist when there is a tracer to drive.
#include "NirTestUtil.hpp"
#include "nautilus/common/Arena.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include <map>
#include <memory>
#include <set>
#include <utility>
#include <variant>
#endif

namespace nautilus::engine {

val<int64_t> regionBasic() {
	val<int64_t> sum = 0;
	region([&]() { sum = sum + 42; });
	return sum;
}

/// Line of the region below; the unroll enters it once per iteration, so it is also the
/// line the module's single table entry for that call site must name.
uint32_t staticUnrollRegionLine = 0;

val<int64_t> regionStaticUnroll() {
	val<int64_t> sum = 0;
	for (static_val<int32_t> j = 0; j < 3; j++) {
		staticUnrollRegionLine = __LINE__ + 1;
		region([&]() { sum = sum + val<int32_t>(j); });
	}
	return sum;
}

val<int64_t> regionReplayClosedBody(val<int64_t> n) {
	val<int64_t> sum = 0;
	val<int64_t> i = 0;
	while (i < n) {
		region([&]() { sum = sum + 1; });
		i = i + 1;
	}
	return sum;
}

val<int64_t> regionEscapedValue() {
	val<int64_t> out = 0;
	region([&]() {
		val<int64_t> t = 7;
		out = t;
	});
	return out + 1;
}

val<int64_t> regionInternalBranch(val<int64_t> x) {
	val<int64_t> sum = 0;
	region([&]() {
		if (x > 0) {
			sum = sum + 10;
		} else {
			sum = sum - 1;
		}
	});
	return sum;
}

// Three sequential independent branches in one region: exercises multiple
// local exploration passes (a fresh PathExplorer per region --
// see docs/region.md) resolving several internal CMPs within a single
// region invocation, and the lazily-created exit block converging all eight
// combinations' tails.
val<int64_t> regionChainedIf(val<int64_t> a, val<int64_t> b, val<int64_t> c) {
	val<int64_t> sum = 0;
	region([&]() {
		if (a > 0) {
			sum = sum + 1;
		} else {
			sum = sum + 100;
		}
		if (b > 0) {
			sum = sum + 2;
		} else {
			sum = sum + 200;
		}
		if (c > 0) {
			sum = sum + 4;
		} else {
			sum = sum + 400;
		}
	});
	return sum;
}

// Each branch escapes a write to a different captured variable: exercises
// that local re-invocation of the region body doesn't corrupt a captured
// val<T>'s trace ref (val<T>::state is const), so each variable ends up with
// the correctly-merged value regardless of which local pass most recently
// wrote to it.
val<int64_t> regionBranchWritesDifferentVars(val<int64_t> x) {
	val<int64_t> a = 0;
	val<int64_t> b = 0;
	region([&]() {
		if (x > 0) {
			a = 10;
		} else {
			b = 20;
		}
	});
	return a + b;
}

// A native loop inside a region: the loop's back-edge is a CMP whose tag,
// on revisit, is detected via the tag map within a single local
// pass (the same mechanism that already handles top-level loops) rather than
// through the exploration of branches across passes.
val<int64_t> regionInternalLoop(val<int64_t> n) {
	val<int64_t> sum = 0;
	region([&]() {
		val<int64_t> i = 0;
		while (i < n) {
			sum = sum + 1;
			i = i + 1;
		}
	});
	return sum;
}

val<int64_t> regionNested() {
	val<int64_t> sum = 0;
	region([&]() {
		region([&]() { sum = sum + 1; });
		sum = sum + 2;
	});
	return sum;
}

// A value constructed inside the *inner* region but owned by a container in
// the *outer* region's scope: it is still alive when the inner region ends, so
// it escapes into the enclosing region rather than all the way out to the
// function. Its liveness bookkeeping has to follow it there, because the
// freeValRef for its eventual destruction (below, while the outer region is
// still the active scope) is routed to the outer region too.
val<int64_t> regionNestedEscapeToOuter() {
	val<int64_t> sum = 0;
	region([&]() {
		std::vector<val<int64_t>> v;
		region([&]() { v.push_back(val<int64_t>(7)); });
		sum = sum + v[0];
	}); // v dies here, inside the outer region
	return sum;
}

// The same escape, but the container outlives *both* regions, so the value is
// still alive at each region end in turn -- the case that used to hand the same
// ref to the enclosing function once per region boundary crossed.
val<int64_t> regionNestedEscapeToFunction() {
	val<int64_t> sum = 0;
	std::vector<val<int64_t>> v;
	region([&]() {
		region([&]() { v.push_back(val<int64_t>(7)); });
		sum = sum + v[0];
	});
	return sum + v[0];
}

// Three nesting levels, each handing a freshly created value one level out:
// the innermost escapes into the middle region, the middle's into the outer,
// the outer's out to the function. Each transfer targets a different scope, so
// a rule that always credited the function (or always the immediate parent)
// gets a different level wrong.
val<int64_t> regionTripleNestedEscape() {
	std::vector<val<int64_t>> outer;
	region([&]() {
		std::vector<val<int64_t>> mid;
		region([&]() {
			std::vector<val<int64_t>> inner;
			region([&]() { inner.push_back(val<int64_t>(1)); });
			mid.push_back(inner[0] + 2);
		});
		outer.push_back(mid[0] + 4);
	});
	return outer[0];
}

// Several distinct refs alive at once at the inner region's end, so the
// transfer walks more than one entry.
val<int64_t> regionMultipleEscapes() {
	val<int64_t> sum = 0;
	region([&]() {
		std::vector<val<int64_t>> v;
		region([&]() {
			v.push_back(val<int64_t>(1));
			v.push_back(val<int64_t>(2));
			v.push_back(val<int64_t>(4));
		});
		sum = sum + v[0] + v[1] + v[2];
	});
	return sum;
}

// One escaping value held by several live copies: the transfer has to move the
// whole reference count, not just mark the ref alive once, or the enclosing
// scope's count goes negative on the second destruction.
val<int64_t> regionEscapeWithMultipleCopies() {
	val<int64_t> sum = 0;
	region([&]() {
		std::vector<val<int64_t>> v;
		region([&]() {
			val<int64_t> t = 5;
			v.push_back(t);
			v.push_back(t);
			v.push_back(t);
		});
		sum = sum + v[0] + v[1] + v[2];
	});
	return sum;
}

// A live value built in ONE branch arm and carried out of the region. Each arm
// constructs a different value with no merge point between them, so which one
// escapes depends on which arm ran -- the region equivalent of returning a
// value from the lambda. The tracer's per-pass escape-set check rejects it.
// Escaping by assignment to a captured val<T> (regionBranchWritesDifferentVars
// above) merges across branches and works.
val<int64_t> regionEscapeAcrossBranch(val<int64_t> x) {
	std::optional<val<int64_t>> slot;
	region([&]() {
		if (x > 0) {
			slot.emplace(val<int64_t>(10));
		} else {
			slot.emplace(val<int64_t>(20));
		}
	});
	return *slot;
}

// A live value escaping a region that also contains an internal branch, built
// unconditionally so both arms agree on what escapes. The region body is
// re-invoked once per exploration pass, so the escaping value is rebuilt each
// pass while the previous pass's copy is still held by the enclosing scope --
// the region's liveness bookkeeping has to carry both across the pass boundary.
val<int64_t> regionLiveEscapeWithInternalBranch(val<int64_t> x) {
	std::vector<val<int64_t>> v;
	val<int64_t> sum = 0;
	region([&]() {
		v.push_back(val<int64_t>(7));
		if (x > 0) {
			sum = sum + 1;
		} else {
			sum = sum + 2;
		}
	});
	return sum + v[0];
}

// Two sibling regions nested in the same outer region: the first escapes a
// value, the second closes cleanly and takes the memoization path. The second
// must not inherit or re-transfer what the first left behind.
val<int64_t> regionSiblingNestedEscapes() {
	val<int64_t> sum = 0;
	region([&]() {
		std::optional<val<int64_t>> slot;
		region([&]() { slot.emplace(val<int64_t>(5)); });
		region([&]() { sum = sum + 1; });
		sum = sum + *slot;
	});
	return sum;
}

// The whole nest re-entered under a dynamic loop, so the same call sites are
// engaged repeatedly and any liveness left over from one engagement shows up
// in the next one's parent-state hash.
val<int64_t> regionNestedEscapeInLoop(val<int64_t> n) {
	val<int64_t> sum = 0;
	val<int64_t> i = 0;
	while (i < n) {
		region([&]() {
			std::optional<val<int64_t>> slot;
			region([&]() { slot.emplace(val<int64_t>(3)); });
			sum = sum + *slot;
		});
		i = i + 1;
	}
	return sum;
}

// Same nest re-entered under static unrolling, so each engagement sees a
// different enclosing state hash P -- the key regions are memoized under.
val<int64_t> regionNestedEscapeStaticUnroll() {
	val<int64_t> sum = 0;
	for (static_val<int32_t> j = 0; j < 3; j++) {
		region([&]() {
			std::optional<val<int64_t>> slot;
			region([&]() { slot.emplace(val<int64_t>(j) + 1); });
			sum = sum + *slot;
		});
	}
	return sum;
}

// Control flow in the *outer* region, positioned after the inner region has
// already closed: the inner region's exit wiring (or its memoized
// continuation) has to leave the cursor somewhere the following branch can
// legally extend from, and the branch's own exploration must not re-enter or
// disturb the finished inner region.
val<int64_t> regionBranchAfterInnerRegion(val<int64_t> x) {
	val<int64_t> sum = 0;
	region([&]() {
		region([&]() { sum = sum + 1; });
		if (x > 0) {
			sum = sum + 10;
		} else {
			sum = sum + 20;
		}
	});
	return sum;
}

// Same, with a native loop after the inner region instead of a branch.
val<int64_t> regionLoopAfterInnerRegion(val<int64_t> n) {
	val<int64_t> sum = 0;
	region([&]() {
		region([&]() { sum = sum + 1; });
		val<int64_t> i = 0;
		while (i < n) {
			sum = sum + 2;
			i = i + 1;
		}
	});
	return sum;
}

// Inner region, then a branch, then a *second* inner region inside one arm:
// the second region is entered under a parent state that only one arm reaches,
// so its memo key must not collide with the first region's.
val<int64_t> regionBranchBetweenInnerRegions(val<int64_t> x) {
	val<int64_t> sum = 0;
	region([&]() {
		region([&]() { sum = sum + 1; });
		if (x > 0) {
			region([&]() { sum = sum + 10; });
		} else {
			sum = sum + 20;
		}
		region([&]() { sum = sum + 100; });
	});
	return sum;
}

// Control flow following the *outer* region, at function level.
val<int64_t> regionBranchAfterOuterRegion(val<int64_t> x) {
	val<int64_t> sum = 0;
	region([&]() { region([&]() { sum = sum + 1; }); });
	if (x > 0) {
		sum = sum + 10;
	} else {
		sum = sum + 20;
	}
	return sum;
}

// Branch before the inner region, with the inner region trailing it.
val<int64_t> regionBranchBeforeInnerRegion(val<int64_t> x) {
	val<int64_t> sum = 0;
	region([&]() {
		if (x > 0) {
			sum = sum + 10;
		} else {
			sum = sum + 20;
		}
		region([&]() { sum = sum + 1; });
	});
	return sum;
}

// The minimal shape: a branch inside a region followed by one more traced
// operation. No nesting, no escaping value -- just work after the branch.
val<int64_t> regionBranchNoInnerRegion(val<int64_t> x) {
	val<int64_t> sum = 0;
	region([&]() {
		if (x > 0) {
			sum = sum + 10;
		} else {
			sum = sum + 20;
		}
		sum = sum + 1;
	});
	return sum;
}

// Calls inside a region. These are traced at region level like every other
// operation: gating them on the enclosing function's pause/replay state instead,
// while still tagging them against the region, meant a call on a path the region
// re-explored recorded a duplicate tag and aborted the whole function's trace
// ("Invalid trace. This is maybe caused by a constant loop").
int64_t regionRuntimeAdd(int64_t a, int64_t b) {
	return a + b;
}

val<int64_t> regionCallOnly(val<int64_t> x) {
	val<int64_t> sum = 0;
	nautilus::region([&]() { sum = invoke<>(regionRuntimeAdd, x, val<int64_t>(5)); });
	return sum;
}

// The call sits before the branch, so it is re-executed on every local
// exploration pass -- the shape that used to abort tracing.
val<int64_t> regionCallThenBranch(val<int64_t> x) {
	val<int64_t> sum = 0;
	nautilus::region([&]() {
		sum = invoke<>(regionRuntimeAdd, x, val<int64_t>(5));
		if (x > 0) {
			sum = sum + 100;
		} else {
			sum = sum + 200;
		}
	});
	return sum;
}

// A different call per arm: each pass runs its own call site.
val<int64_t> regionCallInsideBranchArm(val<int64_t> x) {
	val<int64_t> sum = 0;
	nautilus::region([&]() {
		if (x > 0) {
			sum = invoke<>(regionRuntimeAdd, x, val<int64_t>(5));
		} else {
			sum = invoke<>(regionRuntimeAdd, x, val<int64_t>(50));
		}
	});
	return sum;
}

val<int64_t> regionNautilusCalleeBody(val<int64_t> x) {
	return x * 2;
}
static auto regionNautilusCallee = NautilusFunction {"regionNautilusCallee", regionNautilusCalleeBody};

// A nautilus::function call before a branch in the same region: the callee is
// queued and traced as its own function, the region records only the CALL.
val<int64_t> regionNautilusCallThenBranch(val<int64_t> x) {
	val<int64_t> sum = 0;
	nautilus::region([&]() {
		sum = regionNautilusCallee(x);
		if (x > 0) {
			sum = sum + 100;
		} else {
			sum = sum + 200;
		}
	});
	return sum;
}

// A helper that wraps region() would otherwise describe its own body as the region's
// call site -- the same position for every caller. Building the attributes from the
// caller's location instead is what the RegionAttributes overload of region() is for.
template <typename F>
void namedRegionHelper(const char* name, F&& fn, std::source_location location = std::source_location::current()) {
	region(RegionAttributes {name, SourceLocation::from(location)}, std::forward<F>(fn));
}

/// Line of the region the helper below opens, captured next to the call site so the
/// expectation cannot drift when this file is edited.
uint32_t helperRegionLine = 0;

val<int64_t> regionThroughHelper() {
	val<int64_t> sum = 0;
	helperRegionLine = __LINE__ + 1;
	namedRegionHelper("helper", [&]() { sum = sum + 5; });
	return sum + 1;
}

val<int64_t> regionEmptyAndUnnamed() {
	val<int64_t> sum = 0;
	region("empty", [&]() {});
	region([&]() {});
	return sum + 1;
}

val<int64_t> regionOuterDynamicInnerStatic(val<int64_t> n) {
	val<int64_t> sum = 0;
	val<int64_t> i = 0;
	while (i < n) {
		for (static_val<int32_t> j = 0; j < 3; j++) {
			region([&]() { sum = sum + val<int64_t>(j); });
		}
		i = i + 1;
	}
	return sum;
}

void runRegionTests(testing::Stage& stage) {
	SECTION("region basic") {
		auto fn = stage.registerFunction(regionBasic);
		REQUIRE(fn() == 42);
	}

	SECTION("region preserves static unrolling") {
		auto fn = stage.registerFunction(regionStaticUnroll);
		REQUIRE(fn() == 3); // 0+1+2; folding to 0+0+0 would give 0
	}

	SECTION("region replay skips closed body") {
		auto fn = stage.registerFunction(regionReplayClosedBody);
		REQUIRE(fn(4) == 4);
		REQUIRE(fn(0) == 0);
	}

	SECTION("region escaped value lifecycle") {
		auto fn = stage.registerFunction(regionEscapedValue);
		REQUIRE(fn() == 8);
	}

	SECTION("region internal branch") {
		auto fn = stage.registerFunction(regionInternalBranch);
		REQUIRE(fn(1) == 10);
		REQUIRE(fn(-1) == -1);
	}

	SECTION("region chained internal branches") {
		auto fn = stage.registerFunction(regionChainedIf);
		REQUIRE(fn(1, 1, 1) == 7);      // 1+2+4
		REQUIRE(fn(-1, -1, -1) == 700); // 100+200+400
		REQUIRE(fn(1, -1, 1) == 205);   // 1+200+4
		REQUIRE(fn(-1, 1, -1) == 502);  // 100+2+400
		REQUIRE(fn(1, 1, -1) == 403);   // 1+2+400
	}

	SECTION("region branches write different captured vars") {
		auto fn = stage.registerFunction(regionBranchWritesDifferentVars);
		REQUIRE(fn(1) == 10);
		REQUIRE(fn(-1) == 20);
	}

	SECTION("region internal loop") {
		auto fn = stage.registerFunction(regionInternalLoop);
		REQUIRE(fn(5) == 5);
		REQUIRE(fn(0) == 0);
	}

	SECTION("region nesting") {
		auto fn = stage.registerFunction(regionNested);
		REQUIRE(fn() == 3);
	}

	SECTION("region branch after outer region") {
		auto fn = stage.registerFunction(regionBranchAfterOuterRegion);
		REQUIRE(fn(1) == 11);
		REQUIRE(fn(-1) == 21);
	}

	SECTION("region branch after inner region") {
		auto fn = stage.registerFunction(regionBranchAfterInnerRegion);
		REQUIRE(fn(1) == 11);
		REQUIRE(fn(-1) == 21);
	}

	SECTION("region loop after inner region") {
		auto fn = stage.registerFunction(regionLoopAfterInnerRegion);
		REQUIRE(fn(3) == 7); // 1 + 3*2
		REQUIRE(fn(0) == 1);
	}

	SECTION("region branch between inner regions") {
		auto fn = stage.registerFunction(regionBranchBetweenInnerRegions);
		REQUIRE(fn(1) == 111);  // 1 + 10 + 100
		REQUIRE(fn(-1) == 121); // 1 + 20 + 100
	}

	SECTION("region branch before inner region") {
		auto fn = stage.registerFunction(regionBranchBeforeInnerRegion);
		REQUIRE(fn(1) == 11);
		REQUIRE(fn(-1) == 21);
	}

	SECTION("region operation after internal branch") {
		auto fn = stage.registerFunction(regionBranchNoInnerRegion);
		REQUIRE(fn(1) == 11);
		REQUIRE(fn(-1) == 21);
	}

	SECTION("region runtime call alone") {
		auto fn = stage.registerFunction(regionCallOnly);
		REQUIRE(fn(1) == 6);
	}

	SECTION("region runtime call before internal branch") {
		auto fn = stage.registerFunction(regionCallThenBranch);
		REQUIRE(fn(1) == 106);  // (1+5) + 100
		REQUIRE(fn(-1) == 204); // (-1+5) + 200
	}

	SECTION("region runtime call inside branch arm") {
		auto fn = stage.registerFunction(regionCallInsideBranchArm);
		REQUIRE(fn(1) == 6);
		REQUIRE(fn(-1) == 49);
	}

	SECTION("region nautilus function call before internal branch") {
		auto fn = stage.registerFunction(regionNautilusCallThenBranch);
		REQUIRE(fn(1) == 102);  // 1*2 + 100
		REQUIRE(fn(-1) == 198); // -1*2 + 200
	}

	SECTION("region opened through a helper") {
		auto fn = stage.registerFunction(regionThroughHelper);
		REQUIRE(fn() == 6);
	}

	SECTION("region empty and unnamed") {
		auto fn = stage.registerFunction(regionEmptyAndUnnamed);
		REQUIRE(fn() == 1);
	}

	SECTION("region outer dynamic inner static") {
		auto fn = stage.registerFunction(regionOuterDynamicInnerStatic);
		REQUIRE(fn(2) == 6); // 2 * (0+1+2); region re-entered under 3 parent-hash values
		REQUIRE(fn(0) == 0);
	}
}

#ifdef ENABLE_TRACING

// --- White-box tests: these pin the mechanism itself, not just the results. ---
// Everything above compiles and runs a regioned function and checks its value, which
// stays green even if region() degrades to tracing the body inline. The two tests below
// fail in that case: the first because the enclosing function would need more than one
// pass, the second because the trace would not be equivalent.

namespace {

// Counted at *trace* time: the compiled function never runs this C++ code.
int64_t functionPasses = 0;
int64_t regionBodyPasses = 0;

val<int64_t> countedRegioned(val<int64_t> a, val<int64_t> b, val<int64_t> c) {
	functionPasses++;
	val<int64_t> sum = 0;
	region([&]() {
		regionBodyPasses++;
		if (a > 0) {
			sum = sum + 1;
		} else {
			sum = sum + 100;
		}
	});
	region([&]() {
		regionBodyPasses++;
		if (b > 0) {
			sum = sum + 2;
		} else {
			sum = sum + 200;
		}
	});
	region([&]() {
		regionBodyPasses++;
		if (c > 0) {
			sum = sum + 4;
		} else {
			sum = sum + 400;
		}
	});
	return sum;
}

val<int64_t> countedUnregioned(val<int64_t> a, val<int64_t> b, val<int64_t> c) {
	functionPasses++;
	val<int64_t> sum = 0;
	if (a > 0) {
		sum = sum + 1;
	} else {
		sum = sum + 100;
	}
	if (b > 0) {
		sum = sum + 2;
	} else {
		sum = sum + 200;
	}
	if (c > 0) {
		sum = sum + 4;
	} else {
		sum = sum + 400;
	}
	return sum;
}

/// The SSA NIR of @p func as the engine makes it: traced, then converted.
nir::Module checkedSsa(const std::function<void()>& func, const engine::Options& options = engine::Options()) {
	common::Arena arena;
	const auto traced = testing::traceToNir(func, arena, options);
	REQUIRE(testing::nirProblems(traced) == "");
	auto ssa = conversion::convert(traced);
	REQUIRE(testing::nirProblems(ssa) == "");
	return ssa;
}

} // namespace

// The reason regions exist: a branch inside a region is resolved by re-running only that
// region's body, so the enclosing function does not have to be re-run once per branch.
TEST_CASE("Region Bounds Branch Exploration To The Region", "[region]") {
	const auto trace = [](const std::function<void()>& wrapper) {
		common::Arena arena;
		testing::traceToNir(wrapper, arena);
	};

	functionPasses = 0;
	regionBodyPasses = 0;
	trace(details::createFunctionWrapper(countedRegioned));
	const auto regionedFunctionPasses = functionPasses;
	const auto totalRegionBodyPasses = regionBodyPasses;

	functionPasses = 0;
	trace(details::createFunctionWrapper(countedUnregioned));
	const auto unregionedFunctionPasses = functionPasses;

	INFO("regioned function passes: " << regionedFunctionPasses << ", region body passes: " << totalRegionBodyPasses
	                                  << ", unregioned function passes: " << unregionedFunctionPasses);

	// Every branch is inside a region, so the enclosing function has nothing left to
	// explore and is traced in a single pass.
	REQUIRE(regionedFunctionPasses == 1);
	// Without regions the same three branches force the whole function to be re-run.
	REQUIRE(unregionedFunctionPasses > regionedFunctionPasses);
	// Each region costs a small, bounded number of local passes that does not compound
	// with the size of the enclosing function: three regions, one branch each.
	REQUIRE(totalRegionBodyPasses <= 9);
}

// A regioned function must not cost anything in the generated code: the entry and exit block a region adds are spliced
// out of the trace.
TEST_CASE("Region NIR Matches Unregioned NIR", "[region]") {
	const auto regioned = checkedSsa(details::createFunctionWrapper(countedRegioned));
	const auto unregioned = checkedSsa(details::createFunctionWrapper(countedUnregioned));
	INFO("regioned:\n" << nir::print(regioned) << "\nunregioned:\n" << nir::print(unregioned));
	REQUIRE(regioned.functions.size() == unregioned.functions.size());
	// Only the last region leaves a trace: a region has one exit, so its two arms jump to a block that returns, where
	// the arms of the same code without a region return themselves.
	REQUIRE(regioned.blocks.size() == unregioned.blocks.size() + 1);
	REQUIRE(regioned.insts.size() == unregioned.insts.size() + 2);

	// a region nested in a region, without a branch, is one block: no seam is left
	const auto straight = checkedSsa(details::createFunctionWrapper(regionNested));
	INFO("straight-line:\n" << nir::print(straight));
	REQUIRE(straight.blocks.size() == 1);
}

// --- Region attributes: what a region() call site says about itself. ---

namespace {

/// Lines of the region() call sites in regionAttributed below, captured next to each call
/// so the expectations cannot drift when this file is edited.
uint32_t outerRegionLine = 0;
uint32_t innerRegionLine = 0;
uint32_t unnamedRegionLine = 0;

val<int64_t> regionAttributed() {
	val<int64_t> sum = 0;
	outerRegionLine = __LINE__ + 1;
	region("accumulate", [&]() {
		innerRegionLine = __LINE__ + 1;
		region("inner", [&]() { sum = sum + 1; });
		sum = sum + 41;
	});
	unnamedRegionLine = __LINE__ + 1;
	region([&]() { sum = sum + 1; });
	return sum;
}

val<int64_t> regionedCalleeBody(val<int64_t> x) {
	val<int64_t> doubled = 0;
	region("callee", [&]() { doubled = x * 2; });
	return doubled;
}
static auto regionedCallee = NautilusFunction {"regionedCallee", regionedCalleeBody};

/// Two functions in one module, each with its own region: their table indexes both start
/// at zero, their ids must not.
val<int64_t> regionedCaller(val<int64_t> x) {
	val<int64_t> sum = 0;
	region("caller", [&]() { sum = regionedCallee(x) + 1; });
	return sum;
}

/// A branch inside a region: the arms are blocks of their own, and unlike the region's
/// entry and exit seams they survive the block-cleanup passes -- so they are what a
/// block-level region is for.
val<int64_t> regionedBranch(val<int64_t> x) {
	val<int64_t> sum = 0;
	region("branching", [&]() {
		if (x > 0) {
			sum = sum + 10;
		} else {
			sum = sum + 20;
		}
	});
	return sum + 1;
}

/// A value created inside a *named* region and still alive at its end: rejected, and the
/// diagnostic has to name the region the user wrote rather than leave them to find it.
uint32_t rejectedRegionLine = 0;

val<int64_t> regionNamedEscape() {
	val<int64_t> out = 0;
	std::vector<val<int64_t>> escaping;
	rejectedRegionLine = __LINE__ + 1;
	region("escaping", [&]() { escaping.push_back(val<int64_t>(7)); });
	out = escaping[0];
	return out;
}

} // namespace

// The tracer records the attributes in the debug sections of the NIR module (13 §4.9), when an option that reads them
// is set: names, call sites and nesting.
namespace {

struct NirRegion {
	std::string name;
	std::string file;
	uint32_t line = 0;
	std::string parent;
	std::string function;
};

/// The region table of @p module, in the order of the table.
std::vector<NirRegion> regionsOf(const nir::Module& module) {
	const auto nameOf = [&](uint32_t region) {
		const auto id = region == nir::NONE ? nir::NONE : module.debugRegions[region].nameId;
		return id == nir::NONE ? std::string() : std::string(module.debugName(id));
	};
	std::vector<NirRegion> regions;
	for (uint32_t r = 0; r < module.debugRegions.size(); ++r) {
		const auto& record = module.debugRegions[r];
		REQUIRE(record.location != nir::NONE);
		const auto& location = module.debugLocations[record.location];
		regions.push_back({nameOf(r), std::string(module.debugName(location.file)), location.line,
		                   nameOf(record.parent), std::string(module.name(module.functions[record.function].nameId))});
	}
	return regions;
}

engine::Options withRegions() {
	engine::Options options;
	options.setOption("perf.sample", true);
	return options;
}

} // namespace

TEST_CASE("Region Attributes Are In The NIR", "[region]") {
	const auto module = checkedSsa(details::createFunctionWrapper(regionAttributed), withRegions());
	INFO(nir::print(module));
	const auto regions = regionsOf(module);
	REQUIRE(regions.size() == 3);
	CHECK(regions[0].name == "accumulate");
	CHECK(regions[0].line == outerRegionLine);
	CHECK(regions[0].file.find("RegionTest.cpp") != std::string::npos);
	CHECK(regions[0].parent.empty());
	CHECK(regions[1].name == "inner");
	CHECK(regions[1].line == innerRegionLine);
	CHECK(regions[1].parent == "accumulate");
	// an unnamed region still has its position
	CHECK(regions[2].name.empty());
	CHECK(regions[2].line == unnamedRegionLine);
	CHECK(regions[2].parent.empty());
}

TEST_CASE("Region Dumps Name The Region Of An Instruction", "[region]") {
	const auto module = checkedSsa(details::createFunctionWrapper(regionedBranch), withRegions());
	const auto dump = nir::printWithRegions(module);
	INFO(dump);
	CHECK(dump.find("  ; region #0\n") != std::string::npos);
	CHECK(dump.find("; region #0 = \"branching\" at ") != std::string::npos);
	CHECK(dump.find("RegionTest.cpp:") != std::string::npos);
	// the code after the region is in none
	const auto ret = dump.find("  ret ");
	REQUIRE(ret != std::string::npos);
	CHECK(dump.substr(ret, dump.find('\n', ret) - ret).find("region") == std::string::npos);
	// the annotations are comments: the text is still that of the module
	auto parsed = nir::parse(dump);
	REQUIRE(parsed.ok());
	CHECK(nir::print(*parsed.module) == nir::print(module));

	const auto nested =
	    nir::printWithRegions(checkedSsa(details::createFunctionWrapper(regionAttributed), withRegions()));
	INFO(nested);
	CHECK(nested.find("; region #1 = \"inner\" at ") != std::string::npos);
	CHECK(nested.find(", nested in #0\n") != std::string::npos);
	CHECK(nested.find("; region #2 = <unnamed> at ") != std::string::npos);

	// without the region table the dump is the plain text
	const auto plain = checkedSsa(details::createFunctionWrapper(regionedBranch));
	CHECK(nir::printWithRegions(plain) == nir::print(plain));
}

TEST_CASE("Region NIR Table Names The Function And Holds One Entry Per Call Site", "[region]") {
	SECTION("two functions") {
		const auto regions = regionsOf(checkedSsa(details::createFunctionWrapper(regionedCaller), withRegions()));
		REQUIRE(regions.size() == 2);
		std::map<std::string, std::string> functionOf;
		for (const auto& region : regions) {
			functionOf[region.name] = region.function;
		}
		CHECK(functionOf["caller"] == "execute");
		CHECK(functionOf["callee"] == "regionedCallee");
	}
	SECTION("a statically unrolled region is one call site") {
		const auto regions = regionsOf(checkedSsa(details::createFunctionWrapper(regionStaticUnroll), withRegions()));
		REQUIRE(regions.size() == 1);
		CHECK(regions[0].line == staticUnrollRegionLine);
	}
	SECTION("attributes supplied by a helper") {
		const auto regions = regionsOf(checkedSsa(details::createFunctionWrapper(regionThroughHelper), withRegions()));
		REQUIRE(regions.size() == 1);
		CHECK(regions[0].name == "helper");
		CHECK(regions[0].line == helperRegionLine);
	}
	SECTION("the arms of a branch in a region are in the region, the code after it is not") {
		const auto module = checkedSsa(details::createFunctionWrapper(regionedBranch), withRegions());
		INFO(nir::print(module));
		REQUIRE(module.debugRegions.size() == 1);
		size_t inside = 0;
		size_t outside = 0;
		for (uint32_t inst = 0; inst < module.functions[0].instCount; ++inst) {
			(module.regionOf(0, inst) == 0 ? inside : outside)++;
		}
		CHECK(inside > 0);
		CHECK(outside > 0);
	}
}

// The point of carrying the attributes into the tracer: a rejected region body is
// reported against the call site the user wrote.
TEST_CASE("Region Diagnostics Name The Region", "[region]") {
	const auto backends = nautilus::testing::availableBackends();
	if (backends.empty()) {
		SKIP("no compilation backend available");
	}
	auto engine = nautilus::testing::makeEngine(backends.front());

	std::string diagnosis = "<no exception thrown>";
	try {
		engine.registerFunction(regionNamedEscape);
	} catch (const std::exception& e) {
		diagnosis = e.what();
	}
	INFO(diagnosis);
	REQUIRE(diagnosis.find("region()") != std::string::npos);
	REQUIRE(diagnosis.find("\"escaping\"") != std::string::npos);
	REQUIRE(diagnosis.find("RegionTest.cpp:" + std::to_string(rejectedRegionLine)) != std::string::npos);
}

TEST_CASE("Region Compiler Test", "[region]") {
	testing::forEachStage(runRegionTests);
}

// Every way a value created inside a region body can outlive it. The tracer rejects all
// of them; see NirTracer::traceScopeExit for why it cannot do anything else. What is
// pinned here is that each is *diagnosed* -- an exception naming region(), not a crash
// and not a silently wrong trace.
//
// The supported way to carry a value out of a region is to assign to a val<T> declared
// outside it; regionEscapedValue and regionBranchWritesDifferentVars in the suite above
// cover that.
namespace {

/// Registers @p fn on a fresh engine and requires it to be rejected.
/// Note the real backend: the "interpreter" engine sets engine.Compilation = false and so
/// never traces at all, which would make every one of these checks vacuously pass.
template <typename F>
void requireRejected(const std::string& backend, const char* name, F fn) {
	auto engine = nautilus::testing::makeEngine(backend);
	std::string diagnosis = "<no exception thrown>";
	try {
		engine.registerFunction(fn);
	} catch (const std::exception& e) {
		diagnosis = e.what();
	}
	INFO(name << ": " << diagnosis);
	REQUIRE(diagnosis.find("region()") != std::string::npos);
}

} // namespace

namespace {

/// No path leaves the region.
val<int64_t> regionEndless(val<int64_t> x) {
	region("spin", [&]() {
		while (true) {
			if (x > 5) {
				x = x + 1;
			} else {
				x = x + 2;
			}
		}
	});
	return x;
}

} // namespace

TEST_CASE("A Region Body That No Path Leaves Is An Error", "[region]") {
	using Catch::Matchers::ContainsSubstring;
	common::Arena arena;
	// (without the option the body itself would never return: it is a host loop too)
	engine::Options options;
	options.setOption("tracing.unwindPausedPasses", true);
	CHECK_THROWS_WITH(testing::traceToNir(details::createFunctionWrapper(regionEndless), arena, options),
	                  ContainsSubstring("no path through the region body reached its end") &&
	                      ContainsSubstring("spin"));
}

TEST_CASE("Region Rejects Values Outliving The Body", "[region]") {
	// Rejection is decided while tracing, before code generation, so one backend is
	// enough here; the suite above covers these paths across every backend.
	const auto backends = nautilus::testing::availableBackends();
	if (backends.empty()) {
		SKIP("no compilation backend available");
	}
	const auto& backend = backends.front();
	requireRejected(backend, "regionNestedEscapeToOuter", regionNestedEscapeToOuter);
	requireRejected(backend, "regionNestedEscapeToFunction", regionNestedEscapeToFunction);
	requireRejected(backend, "regionTripleNestedEscape", regionTripleNestedEscape);
	requireRejected(backend, "regionMultipleEscapes", regionMultipleEscapes);
	requireRejected(backend, "regionEscapeWithMultipleCopies", regionEscapeWithMultipleCopies);
	requireRejected(backend, "regionSiblingNestedEscapes", regionSiblingNestedEscapes);
	requireRejected(backend, "regionNestedEscapeInLoop", regionNestedEscapeInLoop);
	requireRejected(backend, "regionNestedEscapeStaticUnroll", regionNestedEscapeStaticUnroll);
	requireRejected(backend, "regionLiveEscapeWithInternalBranch", regionLiveEscapeWithInternalBranch);
	requireRejected(backend, "regionEscapeAcrossBranch", regionEscapeAcrossBranch);
}

namespace {

int64_t regionNameCallee(int64_t x) {
	return x + 1;
}

int64_t regionNameNoexceptCallee(int64_t x) noexcept {
	return x + 2;
}

val<int64_t> regionNamedCalls(val<int64_t> x) {
	val<int64_t> v = invoke(regionNameCallee, x);
	v = invoke(regionNameNoexceptCallee, v);
	region("outer", [&]() {
		v = invoke(regionNameCallee, v);
		region("inner", [&]() {
			v = invoke(regionNameCallee, v);
			v = invoke(regionNameNoexceptCallee, v);
		});
	});
	return v;
}

} // namespace

// NIR interns its callees: a callee has one entry, and so one name, whichever region its calls are in (issue #491).
TEST_CASE("Region Native Callees Are One NIR Entry", "[region]") {
	const auto module = checkedSsa(details::createFunctionWrapper(regionNamedCalls));
	INFO(nir::print(module));
	size_t external = 0;
	for (const auto& callee : module.callees) {
		external += callee.kind == static_cast<uint8_t>(nir::CalleeKind::External) ? 1 : 0;
	}
	REQUIRE(external == 2);
}

#else
TEST_CASE("Region Compiler Test", "[region]") {
	SKIP("Region compilation requires the tracing/compiler pipeline (ENABLE_TRACING)");
}
#endif

} // namespace nautilus::engine
