#include "ConstantBranchFunctions.hpp"
#include "ExecutionTest.hpp"
#include "PathExplosionFunctions.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include <algorithm>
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

// The fixtures below are compared with the interpreter, which runs them as plain C++: with the branches folded,
// and without, to tell what folding gets wrong from what tracing gets wrong.
namespace {

template <typename Function>
void agreesWithInterpreter(engine::NautilusEngine& interpreter, engine::NautilusEngine& engine, Function function,
                           int32_t first = -3, int32_t last = 120) {
	auto expected = interpreter.registerFunction(function);
	auto actual = engine.registerFunction(function);
	for (int32_t value = first; value <= last; ++value) {
		INFO("argument " << value);
		REQUIRE(actual(value) == expected(value));
	}
}

void edgeCasesAgreeWithInterpreter(engine::NautilusEngine& engine) {
	auto interpreter = testing::makeEngine("interpreter");
	SECTION("constantAssignedInsideRegion") {
		agreesWithInterpreter(interpreter, engine, constantAssignedInsideRegion);
	}
	SECTION("constantAssignedInNestedRegion") {
		agreesWithInterpreter(interpreter, engine, constantAssignedInNestedRegion);
	}
	SECTION("regionIsOnlyAConstantBranch") {
		agreesWithInterpreter(interpreter, engine, regionIsOnlyAConstantBranch);
	}
	SECTION("everyKindOfAssignment") {
		agreesWithInterpreter(interpreter, engine, everyKindOfAssignment, -1, 6);
	}
	SECTION("decisionsSharingAValue") {
		agreesWithInterpreter(interpreter, engine, decisionsSharingAValue);
	}
	SECTION("conditionComputedBeforeAssignment") {
		agreesWithInterpreter(interpreter, engine, conditionComputedBeforeAssignment);
	}
	SECTION("decisionInsideDecisionTakenBack") {
		agreesWithInterpreter(interpreter, engine, decisionInsideDecisionTakenBack);
	}
	SECTION("takenBackByTheLastPath") {
		agreesWithInterpreter(interpreter, engine, takenBackByTheLastPath);
	}
	SECTION("conditionFromManyValues") {
		agreesWithInterpreter(interpreter, engine, conditionFromManyValues);
	}
	SECTION("helperCalledWithDifferentConstants") {
		agreesWithInterpreter(interpreter, engine, helperCalledWithDifferentConstants, 0x12300, 0x12400);
	}
	SECTION("logicalOperatorsOnConstants") {
		agreesWithInterpreter(interpreter, engine, logicalOperatorsOnConstants);
	}
	SECTION("selectedConstants") {
		agreesWithInterpreter(interpreter, engine, selectedConstants);
	}
	SECTION("constantEnum") {
		agreesWithInterpreter(interpreter, engine, constantEnum);
	}
	SECTION("constantNullPointer") {
		agreesWithInterpreter(interpreter, engine, constantNullPointer);
	}
	SECTION("constantLoopLeftByReturn") {
		agreesWithInterpreter(interpreter, engine, constantLoopLeftByReturn, -3, 20);
	}
	SECTION("regionInLoopWithConstant") {
		agreesWithInterpreter(interpreter, engine, regionInLoopWithConstant, -1, 6);
	}
	SECTION("regionConstantAssignedInRegion") {
		agreesWithInterpreter(interpreter, engine, regionConstantAssignedInRegion);
	}
	SECTION("constantsOfMixedTypes") {
		agreesWithInterpreter(interpreter, engine, constantsOfMixedTypes, 0, 0);
	}
	SECTION("literalAssignedThenReplayed") {
		auto expected = interpreter.registerFunction(literalAssignedThenReplayed);
		auto actual = engine.registerFunction(literalAssignedThenReplayed);
		for (int32_t x : {-2, 0, 1, 9}) {
			for (int32_t y : {-4, 1, 2, 3, 5}) {
				INFO("arguments " << x << ", " << y);
				REQUIRE(actual(x, y) == expected(x, y));
			}
		}
	}
	SECTION("pathDependentValue") {
		agreesWithInterpreter(interpreter, engine, pathDependentValue);
	}
	SECTION("decidedFalseThenAssigned") {
		agreesWithInterpreter(interpreter, engine, decidedFalseThenAssigned, -1, 6);
	}
}

/// Whether @p function can be compiled. A function that cannot return can be compiled by some backends only,
/// whether or not its constant branches are folded.
template <typename Function>
bool compiles(const std::string& backend, Function function, bool foldConstantBranches) {
	auto engine = testing::makeEngine(backend, [&](engine::Options& options) {
		options.setOption("engine.foldConstantBranches", foldConstantBranches);
	});
	try {
		engine.registerFunction(function);
	} catch (...) {
		// Whatever a backend throws: not every platform lets a test catch it by its type.
		return false;
	}
	return true;
}

template <typename T>
void edgesAgreeWithInterpreter(engine::NautilusEngine& interpreter, engine::NautilusEngine& engine) {
	auto expected = interpreter.registerFunction(constantsAtTheEdges<T>);
	auto actual = engine.registerFunction(constantsAtTheEdges<T>);
	for (uint64_t seed : {uint64_t {0}, uint64_t {1}, uint64_t {0x9e3779b97f4a7c15}}) {
		REQUIRE(actual(seed) == expected(seed));
	}
}

} // namespace

TEST_CASE("Constant branch edge cases agree with the interpreter") {
	SECTION("folded") {
		testing::forEachBackend(edgeCasesAgreeWithInterpreter, false, enableFolding);
	}
	SECTION("unfolded") {
		testing::forEachBackend(edgeCasesAgreeWithInterpreter, false);
	}
}

#ifdef ENABLE_TRACING

// One backend is enough here: what is tested is the direction the tracer decides for each branch. Unfolded, each
// of these functions is traced once for each of its 1600 branches, which is why only the folded trace is run.
TEMPLATE_TEST_CASE("Constants at the edges of a type are evaluated like the interpreter does", "", int8_t, int16_t,
                   int32_t, int64_t, uint8_t, uint16_t, uint32_t, uint64_t) {
	auto interpreter = testing::makeEngine("interpreter");
	// These functions are large, so they are compiled by the backend that does the least.
	const auto backends = testing::availableBackends();
	const auto backend = std::find(backends.begin(), backends.end(), "bc") != backends.end() ? "bc" : backends.front();
	auto engine = testing::makeEngine(backend, enableFolding);
	edgesAgreeWithInterpreter<TestType>(interpreter, engine);
}

// Folding must not turn a function that can be compiled into one that cannot, also where the function is one
// that never returns.
TEST_CASE("Loops on a constant that nothing leaves compile folded where they compile unfolded") {
	for (const auto& backend : testing::availableBackends()) {
		DYNAMIC_SECTION(backend) {
			CHECK(compiles(backend, endlessConstantLoop, true) == compiles(backend, endlessConstantLoop, false));
			CHECK(compiles(backend, endlessConstantLoopInRegion, true) ==
			      compiles(backend, endlessConstantLoopInRegion, false));
		}
	}
}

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

TEST_CASE("Constant branch edge cases are traced as expected") {
	const auto branches = [](auto function, bool fold) {
		return traceShape(function, fold).branches;
	};
	SECTION("every kind of assignment takes a value out of the constants") {
		CHECK(branches(everyKindOfAssignment, true) == branches(everyKindOfAssignment, false));
	}
	SECTION("an assignment in a region takes back a decision of the function") {
		CHECK(branches(constantAssignedInsideRegion, true) == branches(constantAssignedInsideRegion, false));
		CHECK(branches(constantAssignedInNestedRegion, true) == branches(constantAssignedInNestedRegion, false));
		CHECK(branches(regionConstantAssignedInRegion, true) == branches(regionConstantAssignedInRegion, false));
	}
	SECTION("an assignment takes back every decision that used the value, and no other") {
		// The three branches that depend on `k` stay, the one on `j` goes.
		CHECK(branches(decisionsSharingAValue, false) == 6);
		CHECK(branches(decisionsSharingAValue, true) == 5);
		// The branch on `a` stays, the two on `b` in its directions go.
		CHECK(branches(decisionInsideDecisionTakenBack, false) == 5);
		CHECK(branches(decisionInsideDecisionTakenBack, true) == 3);
	}
	SECTION("a decision is taken back by the last path that is explored") {
		CHECK(branches(takenBackByTheLastPath, true) == branches(takenBackByTheLastPath, false));
		CHECK(branches(decidedFalseThenAssigned, true) == branches(decidedFalseThenAssigned, false));
	}
	SECTION("a condition is only evaluated from a limited number of values") {
		// Of the three constant conditions only the one that is computed from a handful of values is decided.
		CHECK(branches(conditionFromManyValues, false) == 3);
		CHECK(branches(conditionFromManyValues, true) == 2);
	}
	SECTION("a helper is folded for each of the constants it is called with") {
		CHECK(branches(helperCalledWithDifferentConstants, true) == 0);
		CHECK(traceShape(helperCalledWithDifferentConstants, true).blocks == 1);
	}
#ifdef ENABLE_SHORT_CIRCUIT_BOOL
	SECTION("a short-circuit operator branches on each operand, and the constant ones are folded") {
		// What is left are the three comparisons with the argument that are reached: `off && x > 3` never
		// evaluates its right-hand side.
		CHECK(branches(logicalOperatorsOnConstants, false) == 11);
		CHECK(branches(logicalOperatorsOnConstants, true) == 3);
	}
#else
	SECTION("a logical operator is a constant only if both operands are") {
		CHECK(branches(logicalOperatorsOnConstants, false) == 6);
		CHECK(branches(logicalOperatorsOnConstants, true) == 4);
	}
#endif
	SECTION("a select is a constant if its condition and the selected value are") {
		CHECK(branches(selectedConstants, true) == 1);
	}
	SECTION("enums are constants, pointers are not") {
		CHECK(branches(constantEnum, true) == 0);
		CHECK(branches(constantNullPointer, true) == 1);
	}
	SECTION("values of mixed types are converted like the compiler converts them") {
		CHECK(branches(constantsOfMixedTypes, true) == 0);
	}
	SECTION("a value that is created on each path is a constant on each path") {
		CHECK(branches(pathDependentValue, false) == 3);
		CHECK(branches(pathDependentValue, true) == 1);
	}
	SECTION("a region that only holds a folded branch leaves nothing behind") {
		CHECK(traceShape(regionIsOnlyAConstantBranch, true).blocks == 1);
		CHECK(branches(regionInLoopWithConstant, true) == 1);
	}
	SECTION("the edges of the integer types are all decided") {
		CHECK(branches(constantsAtTheEdges<int8_t>, true) == 0);
		CHECK(branches(constantsAtTheEdges<uint64_t>, true) == 0);
	}
	SECTION("a function or region that cannot be left without the direction a constant rules out keeps it") {
		for (const auto& shape :
		     {traceShape(endlessConstantLoop, true), traceShape(endlessConstantLoopInRegion, true)}) {
			CHECK(shape.branches == 1);
			CHECK(shape.text.find("RETURN") != std::string::npos);
		}
		// A loop that is left in its body does not need it.
		CHECK(branches(constantLoopLeftByReturn, true) == 1);
		CHECK(branches(constantLoopLeftByReturn, false) == 2);
	}
	SECTION("a loop the tracer does not see changes the literal of one call site") {
		// Such a function is not traced into what it computes, with or without the option; what matters here is
		// that the second literal takes back the decision that was made for the first.
		CHECK(traceShape(literalChangesAtOneCallSite, true).text ==
		      traceShape(literalChangesAtOneCallSite, false).text);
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
