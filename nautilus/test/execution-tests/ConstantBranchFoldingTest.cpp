#include "ConstantBranchFunctions.hpp"
#include "ExecutionTest.hpp"
#include "PathExplosionFunctions.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include <catch2/catch_all.hpp>

#ifdef ENABLE_TRACING
#include "nautilus/CompilableFunction.hpp"
#include "nautilus/tracing/ExecutionTrace.hpp"
#include "nautilus/tracing/TraceContext.hpp"
#include <list>
#endif

namespace nautilus::engine {

namespace {

void enableFolding(engine::Options& options) {
	options.setOption("engine.foldConstantBranches", true);
}

/// The results every fixture has to produce whether or not its constant branches are folded.
void constantBranchTest(engine::NautilusEngine& engine) {
	SECTION("constantTrueBranch") {
		auto f = engine.registerFunction(constantTrueBranch);
		REQUIRE(f(1) == 2);
		REQUIRE(f(-5) == -4);
	}
	SECTION("constantComparison") {
		auto f = engine.registerFunction(constantComparison);
		REQUIRE(f(1) == 17);
	}
	SECTION("constantFalseGuardsNestedBranches") {
		auto f = engine.registerFunction(constantFalseGuardsNestedBranches);
		REQUIRE(f(-3) == -2);
		REQUIRE(f(500) == 501);
	}
	SECTION("constantArgumentToHelper") {
		auto f = engine.registerFunction(constantArgumentToHelper);
		REQUIRE(f(0x12345) == 0x2345);
	}
	SECTION("constantBoundLoop") {
		auto f = engine.registerFunction(constantBoundLoop);
		REQUIRE(f(3) == 30);
	}
	SECTION("assignedOnOtherPath") {
		auto f = engine.registerFunction(assignedOnOtherPath);
		REQUIRE(f(20) == 120);
		REQUIRE(f(5) == -95);
	}
	SECTION("assignedBeforeMerge") {
		auto f = engine.registerFunction(assignedBeforeMerge);
		REQUIRE(f(20, 9) == 30);
		REQUIRE(f(20, 1) == 121);
		REQUIRE(f(5, 9) == 15);
		REQUIRE(f(5, 1) == -94);
	}
	SECTION("firstIterationFlag") {
		auto f = engine.registerFunction(firstIterationFlag);
		REQUIRE(f(0) == 0);
		REQUIRE(f(1) == 100);
		REQUIRE(f(4) == 106);
	}
	SECTION("assignedOnlyInDeadBranch") {
		auto f = engine.registerFunction(assignedOnlyInDeadBranch);
		REQUIRE(f(1) == 2);
	}
	SECTION("pathDependentLiteral") {
		auto f = engine.registerFunction(pathDependentLiteral);
		REQUIRE(f(4) == -6);
		REQUIRE(f(-4) == 6);
	}
	SECTION("constantTrueLoop") {
		auto f = engine.registerFunction(constantTrueLoop);
		REQUIRE(f(0) == 0);
		REQUIRE(f(7) == 7);
	}
	SECTION("staticLoopConstants") {
		auto f = engine.registerFunction(staticLoopConstants);
		// ((x + 0) * 2 + 2) * 2
		REQUIRE(f(1) == 8);
		REQUIRE(f(5) == 24);
	}
	SECTION("constantInsideRegion") {
		auto f = engine.registerFunction(constantInsideRegion);
		REQUIRE(f(4) == 5);
	}
	SECTION("constantOutsideRegionAssignedLater") {
		auto f = engine.registerFunction(constantOutsideRegionAssignedLater);
		REQUIRE(f(4) == 0);
	}
	SECTION("constantOnOnePath") {
		auto f = engine.registerFunction(constantOnOnePath);
		REQUIRE(f(7) == 1007);
		REQUIRE(f(8) == 8);
	}
	SECTION("constantFloatComparison") {
		auto f = engine.registerFunction(constantFloatComparison);
		REQUIRE(f(1) == 2);
	}
}

} // namespace

TEST_CASE("Constant branches execute the same folded and unfolded") {
	SECTION("unfolded") {
		testing::forEachBackend(constantBranchTest);
	}
	SECTION("folded") {
		testing::forEachBackend(constantBranchTest, true, enableFolding);
	}
}

// The path explosion fixtures return literals from inlined callees and branch on the results, so most of their
// branches are constant on some paths and not on others.
TEST_CASE("Folded constant branches agree with the interpreter") {
	auto interpreter = testing::makeEngine("interpreter");
	testing::forEachBackend(
	    [&](engine::NautilusEngine& engine) {
		    const auto agree = [&](val<int32_t> (*function)(val<int32_t>)) {
			    auto expected = interpreter.registerFunction(function);
			    auto actual = engine.registerFunction(function);
			    for (int32_t value = -3; value <= 45; ++value) {
				    REQUIRE(actual(value) == expected(value));
			    }
		    };
		    agree(pathExplosion_baseline_oneCall);
		    agree(pathExplosion_baseline_threeCallsNoBranch);
		    agree(pathExplosion_independentIfs_4);
		    agree(pathExplosion_postCallBranch_1);
		    agree(pathExplosion_postCallBranch_2);
		    agree(pathExplosion_postCallBranch_3);
		    agree(pathExplosion_constraintBlind_dead);
	    },
	    false, enableFolding);
}

#ifdef ENABLE_TRACING

namespace {

/// What a function was traced into.
struct TraceShape {
	size_t blocks = 0;
	size_t operations = 0;
	size_t branches = 0;
	std::string text;
};

template <typename Function>
TraceShape traceShape(Function function, bool foldConstantBranches) {
	engine::Options options;
	options.setOption("engine.foldConstantBranches", foldConstantBranches);
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", details::createFunctionWrapper(function));
	common::Arena arena;
	auto module = tracing::TraceContext::Trace(functions, options, arena);
	auto* trace = module->getFunction("execute");
	TraceShape shape;
	shape.text = trace->toString();
	for (const auto* block : trace->getBlocks()) {
		++shape.blocks;
		shape.operations += block->operations.size();
		for (const auto* operation : block->operations) {
			if (operation->op == tracing::CMP) {
				++shape.branches;
			}
		}
	}
	return shape;
}

} // namespace

TEST_CASE("Constant branches are not traced") {
	SECTION("a literal condition") {
		auto folded = traceShape(constantTrueBranch, true);
		CHECK(folded.branches == 0);
		CHECK(folded.blocks == 1);
		CHECK(folded.text.find("MUL") == std::string::npos);
		CHECK(traceShape(constantTrueBranch, false).branches == 1);
	}
	SECTION("a condition computed from literals") {
		auto folded = traceShape(constantComparison, true);
		CHECK(folded.branches == 0);
		CHECK(folded.blocks == 1);
		CHECK(folded.text.find("SUB") == std::string::npos);
	}
	SECTION("control flow inside the branch that is not taken") {
		auto folded = traceShape(constantFalseGuardsNestedBranches, true);
		CHECK(folded.branches == 0);
		CHECK(folded.blocks == 1);
		CHECK(traceShape(constantFalseGuardsNestedBranches, false).branches == 5);
	}
	SECTION("a literal passed to a helper") {
		auto folded = traceShape(constantArgumentToHelper, true);
		CHECK(folded.branches == 0);
		CHECK(folded.blocks == 1);
	}
	SECTION("a variable assigned only in a branch that is not taken") {
		auto folded = traceShape(assignedOnlyInDeadBranch, true);
		CHECK(folded.branches == 0);
		CHECK(folded.blocks == 1);
	}
	SECTION("a loop that is left through a break") {
		auto folded = traceShape(constantTrueLoop, true);
		CHECK(folded.branches == 1);
		CHECK(traceShape(constantTrueLoop, false).branches == 2);
	}
	SECTION("the constants of an unrolled loop") {
		auto folded = traceShape(staticLoopConstants, true);
		CHECK(folded.branches == 0);
		CHECK(folded.blocks == 1);
	}
	SECTION("a constant created inside a region") {
		auto folded = traceShape(constantInsideRegion, true);
		CHECK(folded.branches == 0);
		CHECK(folded.text.find("MUL") == std::string::npos);
	}
	SECTION("literals returned by an inlined callee") {
		auto folded = traceShape(pathExplosion_postCallBranch_3, true);
		auto unfolded = traceShape(pathExplosion_postCallBranch_3, false);
		CHECK(folded.branches * 2 < unfolded.branches);
		CHECK(folded.operations * 3 < unfolded.operations * 2);
	}
}

TEST_CASE("Values that are assigned are not constants") {
	// Each of these is traced exactly as it is without the option.
	SECTION("a loop counter") {
		CHECK(traceShape(constantBoundLoop, true).text == traceShape(constantBoundLoop, false).text);
	}
	SECTION("a flag cleared in the loop it guards") {
		CHECK(traceShape(firstIterationFlag, true).branches == traceShape(firstIterationFlag, false).branches);
	}
	SECTION("a variable assigned on a path that is explored later") {
		CHECK(traceShape(assignedOnOtherPath, true).branches == 2);
	}
	SECTION("a variable assigned on a path that merges before the branch") {
		CHECK(traceShape(assignedBeforeMerge, true).branches == 3);
	}
	SECTION("a call site that sees two literals") {
		CHECK(traceShape(pathDependentLiteral, true).branches == 2);
	}
	SECTION("a variable assigned after the region that branches on it") {
		CHECK(traceShape(constantOutsideRegionAssignedLater, true).branches ==
		      traceShape(constantOutsideRegionAssignedLater, false).branches);
	}
	SECTION("a flag assigned under a branch on an argument") {
		CHECK(traceShape(constantOnOnePath, true).branches == 2);
	}
	SECTION("a comparison of floating-point literals") {
		CHECK(traceShape(constantFloatComparison, true).branches == 1);
	}
}

TEST_CASE("Constant branch folding is off by default") {
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", details::createFunctionWrapper(constantTrueBranch));
	common::Arena arena;
	auto module = tracing::TraceContext::Trace(functions, engine::Options(), arena);
	CHECK(module->getFunction("execute")->toString() == traceShape(constantTrueBranch, false).text);
	CHECK(traceShape(constantTrueBranch, false).branches == 1);
}

#endif // ENABLE_TRACING

} // namespace nautilus::engine
