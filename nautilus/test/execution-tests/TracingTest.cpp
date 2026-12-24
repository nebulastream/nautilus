#include "BoolOperations.hpp"
#include "CastFunctions.hpp"
#include "ControlFlowFunctions.hpp"
#include "EnumFunction.hpp"
#include "ExceptionFunctions.hpp"
#include "ExpressionFunctions.hpp"
#include "FunctionPtrFunctions.hpp"
#include "LoopFunctions.hpp"
#include "NautilusFunction.hpp"
#include "NestedIfBenchmarks.hpp"
#include "NirEval.hpp"
#include "PathExplosionFunctions.hpp"
#include "PointerFunctions.hpp"
#include "ReferenceDumpHelper.hpp"
#include "RegionFunctions.hpp"
#include "RunctimeCallFunctions.hpp"
#include "SelectOperations.hpp"
#include "StaticLoopFunctions.hpp"
#include "ValueTypeFunctions.hpp"
#include "nautilus/CompilableFunction.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/compiler/ir/passes/ConstantFoldingAndCopyPropagationPass.hpp"
#include "nautilus/compiler/ir/passes/EmptyBlockEliminationPass.hpp"
#include "nautilus/compiler/ir/passes/ExceptionRegionPreparationPass.hpp"
#include "nautilus/compiler/ir/passes/IRPassManager.hpp"
#include "nautilus/compiler/ir/passes/IRVerifier.hpp"
#include "nautilus/compiler/ir/util/ControlFlowUtil.hpp"
#include "nautilus/config.hpp"
#include "nautilus/conversion/Conversion.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/nir/Canonicalize.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/tracing/CopyAttribution.hpp"
#include "nautilus/tracing/ExecutionTrace.hpp"
#include "nautilus/tracing/TraceContext.hpp"
#include "nautilus/tracing/nir/NirTrace.hpp"
#include "nautilus/tracing/nir/NirTracer.hpp"
#include "nautilus/tracing/phases/TraceToIRConversionPhase.hpp"
#include "nautilus/tracing/tag/SourceLocationResolver.hpp"
#include <algorithm>
#include <array>
#include <catch2/catch_all.hpp>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <regex>
#include <stdexcept>
#include <tuple>

namespace nautilus::log::options {

bool getLogAddresses();
void setLogAddresses(bool);
void setLogSourceLocations(bool);

} // namespace nautilus::log::options
namespace nautilus::engine {

/// Thin alias over the shared `testing::checkReferenceDump` helper so the
/// existing call sites keep compiling unchanged.
inline bool checkTestFile(std::string actual, const std::string category, const std::string group,
                          const std::string& name, const std::string& extension = ".trace") {
	return testing::checkReferenceDump(actual, category, group, name, extension);
}

// Exception-handling trace fixtures live in the shared common header so the
// LLVM IR suite reuses the exact same functions.
using nautilus::testing::exceptionCallWithCleanup;
using nautilus::testing::exceptionCallWithoutCleanup;
using nautilus::testing::GoldenExceptionCleanup;
using nautilus::testing::goldenThrowWithCleanup;
using nautilus::testing::goldenThrowWithoutCleanup;

/// The diagnostics of @p module, followed by the module itself if there are any: "" for a valid module.
std::string invalidNir(const nir::Module& module) {
	std::string text;
	for (const auto& diagnostic : nir::verify(module)) {
		text += diagnostic.str() + "\n";
	}
	return text.empty() ? text : text + nir::print(module);
}

/// The text of the canonical form: the two tracers number the functions of a module in a different order.
std::string canonicalText(const nir::Module& ssa) {
	return nir::print(nir::canonicalize(ssa));
}

/// The pre-SSA NIR of @p func as the default pipeline records it: by the direct NIR tracer, not by way of the 0.3
/// trace.
nir::Module traceDirect(const std::function<void()>& func, common::Arena& arena,
                        const engine::Options& options = engine::Options()) {
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", func);
	return std::move(tracing::nirtrace::NirTracer::Trace(functions, options, arena).module);
}

void runTraceTests(const std::string& category, std::vector<std::tuple<std::string, std::function<void()>>>& tests) {
	// disable logging of addresses such that the trace is deterministic
	nautilus::log::options::setLogAddresses(false);
	// and of source locations, so a checked-in dump does not depend on where the build
	// compiled from or on which compiler produced it (see setLogSourceLocations). Region
	// names and ids survive, which is what these dumps are pinning; the exact line each
	// region() sits on is asserted in RegionTest.cpp instead.
	nautilus::log::options::setLogSourceLocations(false);
	for (auto& [name, func] : tests) {
		DYNAMIC_SECTION(name) {
			auto rootFunction = compiler::CompilableFunction("execute", func);
			std::list<compiler::CompilableFunction> functionsToTrace;
			functionsToTrace.push_back(rootFunction);

			// Trace all functions (initially just "execute", but may include nested functions)

			common::Arena arena;
			auto executionTrace = tracing::TraceContext::Trace(functionsToTrace, engine::Options(), arena);
			DYNAMIC_SECTION("tracing") {
				REQUIRE(checkTestFile(executionTrace.get()->toString(), category, "tracing", name));
			}
			DYNAMIC_SECTION("nir") {
				// the trace as pre-SSA NIR must verify (docs/plans/nautilus-0.4/01-tracing-frontend.md §6)
				auto nirModule = tracing::nirtrace::toPreSSA(*executionTrace);
				auto diagnostics = nir::verify(nirModule);
				std::string all;
				for (auto& d : diagnostics) {
					all += d.str() + "\n";
				}
				if (!diagnostics.empty()) {
					all += nir::print(nirModule);
				}
				INFO(all);
				REQUIRE(diagnostics.empty());
				// and so must the SSA NIR the conversion makes of it
				auto ssa = conversion::convert(nirModule);
				auto ssaDiagnostics = nir::verify(ssa);
				std::string ssaAll;
				for (auto& d : ssaDiagnostics) {
					ssaAll += d.str() + "\n";
				}
				if (!ssaDiagnostics.empty()) {
					ssaAll += nir::print(ssa);
				}
				INFO(ssaAll);
				REQUIRE(ssaDiagnostics.empty());
				// host addresses differ from run to run; the dump keeps the shape of the pointers table
				auto text = std::regex_replace(nir::print(nirModule), std::regex("0x[0-9a-f]+"), "0x0");
				REQUIRE(checkTestFile(text, category, "nir", name, ".nir"));
			}
			DYNAMIC_SECTION("nir-direct") {
				// The front end of the default pipeline: its trace must be valid, and so must the SSA NIR made of it.
				// It is compared with the SSA NIR of the 0.3 trace instead of a dump of its own: the dumps above
				// already pin that one, and the two tracers must agree after the conversion.
				common::Arena directArena;
				const auto direct = traceDirect(func, directArena);
				REQUIRE(invalidNir(direct) == "");
				const auto ssa = conversion::convert(direct);
				REQUIRE(invalidNir(ssa) == "");
				REQUIRE(canonicalText(ssa) ==
				        canonicalText(conversion::convert(tracing::nirtrace::toPreSSA(*executionTrace))));
			}
			DYNAMIC_SECTION("ir") {
				auto ir = tracing::TraceToIRConversionPhase().apply(
				    std::shared_ptr<tracing::TraceModule>(std::move(executionTrace)));
				REQUIRE(checkTestFile(ir.get()->toString(), category, "ir", name, ".nautilus"));
				compiler::ir::rebuildPredecessorLists(*ir);
				const auto verification = compiler::ir::IRVerifier::verify(*ir);
				INFO(verification.toString());
				REQUIRE(verification.ok());
			}
			DYNAMIC_SECTION("after_constant_folding") {
				// Re-run the tracing pipeline for this section since
				// earlier ones consumed their IR.
				auto rootFunction3 = compiler::CompilableFunction("execute", func);
				std::list<compiler::CompilableFunction> functionsToTrace3;
				functionsToTrace3.push_back(rootFunction3);
				common::Arena arena3;
				auto executionTrace3 = tracing::TraceContext::Trace(functionsToTrace3, engine::Options(), arena3);
				auto ir3 = tracing::TraceToIRConversionPhase().apply(
				    std::shared_ptr<tracing::TraceModule>(std::move(executionTrace3)));
				engine::Options passOpts;
				compiler::ir::IRPassManager passManager(passOpts);
				passManager.addPass(std::make_unique<compiler::ir::ConstantFoldingAndCopyPropagationPass>());
				passManager.run(*ir3);
				REQUIRE(checkTestFile(ir3.get()->toString(), category, "after_constant_folding", name, ".nautilus"));
			}
			DYNAMIC_SECTION("after_empty_block_elim") {
				// Re-run the tracing pipeline: the "ir" section moved
				// the trace into its conversion, so we need a fresh one.
				auto rootFunction2 = compiler::CompilableFunction("execute", func);
				std::list<compiler::CompilableFunction> functionsToTrace2;
				functionsToTrace2.push_back(rootFunction2);
				common::Arena arena2;
				auto executionTrace2 = tracing::TraceContext::Trace(functionsToTrace2, engine::Options(), arena2);
				auto ir2 = tracing::TraceToIRConversionPhase().apply(
				    std::shared_ptr<tracing::TraceModule>(std::move(executionTrace2)));
				engine::Options passOpts;
				compiler::ir::IRPassManager passManager(passOpts);
				passManager.addPass(std::make_unique<compiler::ir::EmptyBlockEliminationPass>());
				passManager.run(*ir2);
				REQUIRE(checkTestFile(ir2.get()->toString(), category, "after_empty_block_elim", name, ".nautilus"));
			}
		}
	}
}

TEST_CASE("Exception handling call trace golden") {
	nautilus::log::options::setLogAddresses(false);
	nautilus::log::options::setLogSourceLocations(false);
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"withoutCleanup", details::createFunctionWrapper(exceptionCallWithoutCleanup)},
	    {"withCleanup", details::createFunctionWrapper(exceptionCallWithCleanup)},
	};

	for (const auto& [name, function] : tests) {
		DYNAMIC_SECTION(name) {
			common::Arena arena;
			std::list<compiler::CompilableFunction> functions;
			functions.emplace_back("execute", function);
			auto trace = tracing::TraceContext::Trace(functions, engine::Options {}, arena);
			auto traceDump = trace->toString();
			traceDump.pop_back();
			REQUIRE(checkTestFile(traceDump, "exception-handling-tests", "tracing", name));

			DYNAMIC_SECTION("nir-direct") {
				// the default pipeline's front end agrees with the 0.3 trace on the calls and their cleanup
				common::Arena directArena;
				const auto direct = traceDirect(function, directArena);
				REQUIRE(invalidNir(direct) == "");
				const auto ssa = conversion::convert(direct);
				REQUIRE(invalidNir(ssa) == "");
				REQUIRE(canonicalText(ssa) == canonicalText(conversion::convert(tracing::nirtrace::toPreSSA(*trace))));
			}

			DYNAMIC_SECTION("after_region_pass") {
				common::Arena arena2;
				std::list<compiler::CompilableFunction> functions2;
				functions2.emplace_back("execute", function);
				auto trace2 = tracing::TraceContext::Trace(functions2, engine::Options {}, arena2);
				auto ir =
				    tracing::TraceToIRConversionPhase().apply(std::shared_ptr<tracing::TraceModule>(std::move(trace2)));
				engine::Options passOpts;
				compiler::ir::IRPassManager passManager(passOpts);
				passManager.addPass(std::make_unique<compiler::ir::ExceptionRegionPreparationPass>());
				passManager.run(*ir);
				REQUIRE(checkTestFile(ir->toString(), "exception-tests", "after_region_pass", name, ".nautilus"));
			}
		}
	}
}

TEST_CASE("Expression Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"assignment1", details::createFunctionWrapper(assignment1)},
	    {"assignment2", details::createFunctionWrapper(assignment2)},
	    {"assignment3", details::createFunctionWrapper(assignment3)},
	    {"assignment4", details::createFunctionWrapper(assignment4)},
	    {"assignment5", details::createFunctionWrapper(assignment5)},
	    {"int8AddExpression", details::createFunctionWrapper(int8AddExpression)},
	    {"int16AddExpression", details::createFunctionWrapper(int16AddExpression)},
	    {"int32AddExpression", details::createFunctionWrapper(int32AddExpression)},
	    {"int64AddExpression", details::createFunctionWrapper(int64AddExpression)},
	    {"floatAddExpression", details::createFunctionWrapper(floatAddExpression)},
	    {"doubleAddExpression", details::createFunctionWrapper(doubleAddExpression)},
	    {"castFloatToDoubleAddExpression", details::createFunctionWrapper(castFloatToDoubleAddExpression)},
	    {"castInt8ToInt64AddExpression", details::createFunctionWrapper(castInt8ToInt64AddExpression)},
	    {"castInt8ToInt64AddExpression2", details::createFunctionWrapper(castInt8ToInt64AddExpression2)},
	    {"incrementPost", details::createFunctionWrapper(incrementPost)},
	    {"incrementPre", details::createFunctionWrapper(incrementPre)},
	    {"decrementPost", details::createFunctionWrapper(decrementPost)},
	    {"decrementPre", details::createFunctionWrapper(decrementPre)},
	    {"assignAdd", details::createFunctionWrapper(assignAdd)},
	    {"assignSub", details::createFunctionWrapper(assignSub)},
	    {"assignMul", details::createFunctionWrapper(assignMul)},
	    {"assignDiv", details::createFunctionWrapper(assignDiv)},
	    {"assignMod", details::createFunctionWrapper(assignMod)},
	    {"assignAnd", details::createFunctionWrapper(assignAnd)},
	    {"assignOr", details::createFunctionWrapper(assignOr)},
	    {"assignXor", details::createFunctionWrapper(assignXor)},
	    {"assignShl", details::createFunctionWrapper(assignShl)},
	    {"assignShr", details::createFunctionWrapper(assignShr)},
	    {"shiftLeft_i8", details::createFunctionWrapper(shiftLeft<int8_t>)},
	    {"shiftRight_i8", details::createFunctionWrapper(shiftRight<int8_t>)},
	    {"shiftRight_ui8", details::createFunctionWrapper(shiftRight<uint8_t>)},
	    {"shiftRight_i32", details::createFunctionWrapper(shiftRight<int32_t>)},
	    {"shiftRight_ui32", details::createFunctionWrapper(shiftRight<uint32_t>)},
	    {"shiftRight_i64", details::createFunctionWrapper(shiftRight<int64_t>)},
	    {"shiftRight_ui64", details::createFunctionWrapper(shiftRight<uint64_t>)},
	    {"negate_i8", details::createFunctionWrapper(negate<int8_t>)},
	    {"negate_f32", details::createFunctionWrapper(negate<float>)},
	    {"negate_f64", details::createFunctionWrapper(negate<double>)},
	    {"logicalNot_bool", details::createFunctionWrapper(logicalNot<bool>)},
	    {"mulInt64AndNotDefinedI64", details::createFunctionWrapper(mulInt64AndNotDefinedI64)},
	    {"subInt8AndInt8", details::createFunctionWrapper(subInt8AndInt8)},
	    {"addInt8AndInt32", details::createFunctionWrapper(addInt8AndInt32)},
	    {"addInt64AndLiteral", details::createFunctionWrapper(addInt64AndLiteral)},
	    {"literalMinusInt64", details::createFunctionWrapper(literalMinusInt64)},
	    {"compareUInt64AndLiteral", details::createFunctionWrapper(compareUInt64AndLiteral)},
	    {"mulDoubleAndLiteral", details::createFunctionWrapper(mulDoubleAndLiteral)},
	    {"addFloatAndInt64Literal", details::createFunctionWrapper(addFloatAndInt64Literal)},
	    {"addInt64AndStaticVal", details::createFunctionWrapper(addInt64AndStaticVal)},
	    {"compareUInt32AndStaticVal", details::createFunctionWrapper(compareUInt32AndStaticVal)},
	};
	runTraceTests("expression-tests", tests);
}
TEST_CASE("Control-flow Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"ifThenCondition", details::createFunctionWrapper(ifThenCondition)},
	    {"multipleVoidReturnsFunction", details::createFunctionWrapper(multipleVoidReturnsFunction)},
	    //{"conditionalReturn", details::createFunctionWrapper(conditionalReturn)},
	    //{"multipleReturns", details::createFunctionWrapper(multipleReturns)},
	    {"ifThenElseCondition", details::createFunctionWrapper(ifThenElseCondition)},
	    {"nestedIfThenElseCondition", details::createFunctionWrapper(nestedIfThenElseCondition)},
	    {"nestedIfNoElseCondition", details::createFunctionWrapper(nestedIfNoElseCondition)},
	    {"doubleIfCondition", details::createFunctionWrapper(doubleIfCondition)},
	    {"ifElseIfCondition", details::createFunctionWrapper(ifElseIfCondition)},
	    {"orCondition", details::createFunctionWrapper(orCondition)},
	    {"andCondition", details::createFunctionWrapper(andCondition)},
	    {"deeplyNestedIfElseCondition", details::createFunctionWrapper(deeplyNestedIfElseCondition)},
	    {"deeplyNestedIfElseIfCondition", details::createFunctionWrapper(deeplyNestedIfElseIfCondition)},
	    {"andFunction", details::createFunctionWrapper(andFunction)},
	    {"nestedIf", details::createFunctionWrapper(nestedIf)},
	    {"ifElseIfElse", details::createFunctionWrapper(ifElseIfElse)},
	    {"logicalAnd", details::createFunctionWrapper(logicalAnd)},
	    {"logicalOr", details::createFunctionWrapper(logicalOr)},
	    {"ifNotEqual", details::createFunctionWrapper(ifNotEqual)},
	    {"multipleConditions", details::createFunctionWrapper(multipleConditions)},
	    {"ifElseIfOnly", details::createFunctionWrapper(ifElseIfOnly)},
	    {"compoundAssignment", details::createFunctionWrapper(compoundAssignment)},
	    {"multipleElse", details::createFunctionWrapper(multipleElse)},
	    {"ifWithTernary", details::createFunctionWrapper(ifWithTernary)},
	    {"complexLogicalExpressions", details::createFunctionWrapper(complexLogicalExpressions)},
	    {"shortCircuitEvaluation", details::createFunctionWrapper(shortCircuitEvaluation)},
	    {"ifWithFunctionCall", details::createFunctionWrapper(ifWithFunctionCall)},
	    {"compoundStatements", details::createFunctionWrapper(compoundStatements)},
	    {"varyingComplexity", details::createFunctionWrapper(varyingComplexity)},
	    {"logicalXOR", details::createFunctionWrapper(logicalXOR)},
	    {"nestedIfElseDifferentLevels", details::createFunctionWrapper(nestedIfElseDifferentLevels)},
	    {"constructComplexReturnObject", details::createFunctionWrapper(constructComplexReturnObject)},
	    {"constructComplexReturnObject2", details::createFunctionWrapper(constructComplexReturnObject2)},
	    {"nestedIf10", details::createFunctionWrapper(nestedIf10)},
	    {"nestedIf100", details::createFunctionWrapper(nestedIf100)},
	    {"chainedIf10", details::createFunctionWrapper(chainedIf10)},
	    {"chainedIf100", details::createFunctionWrapper(chainedIf100)},
	    {"chainedIf500", details::createFunctionWrapper(chainedIf500)}

	};
	runTraceTests("control-flow-tests", tests);
}

TEST_CASE("Loop Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"ifInsideLoop", details::createFunctionWrapper(ifInsideLoop)},
	    {"sumLoop", details::createFunctionWrapper(sumLoop)},
	    {"nestedSumLoop", details::createFunctionWrapper(nestedSumLoop)},
	    {"ifSumLoop", details::createFunctionWrapper(ifSumLoop)},
	    {"ifElseSumLoop", details::createFunctionWrapper(ifElseSumLoop)},
	    {"elseOnlySumLoop", details::createFunctionWrapper(elseOnlySumLoop)},
	    {"nestedIfSumLoop", details::createFunctionWrapper(nestedIfSumLoop)},
	    {"nestedIfElseSumLoop", details::createFunctionWrapper(nestedIfElseSumLoop)},
	    {"nestedElseOnlySumLoop", details::createFunctionWrapper(nestedElseOnlySumLoop)},
	    {"sumOfNumbers", details::createFunctionWrapper(sumOfNumbers)},
	    {"factorial", details::createFunctionWrapper(factorial)},
	    {"reverseNumber", details::createFunctionWrapper(reverseNumber)},
	    {"fibonacci", details::createFunctionWrapper(fibonacci)},
	    {"gcd", details::createFunctionWrapper(gcd)},
	    {"decimalToBinary", details::createFunctionWrapper(decimalToBinary)},
	    {"isPrime", details::createFunctionWrapper(isPrime)},
	    {"collatz", details::createFunctionWrapper(collatz)},
	    {"digitSum", details::createFunctionWrapper(digitSum)},
	    {"sumOfSquares", details::createFunctionWrapper(sumOfSquares)},
	    {"countDigits", details::createFunctionWrapper(countDigits)},
	    {"forBreak", details::createFunctionWrapper(forBreak)},
	    {"whileBreak", details::createFunctionWrapper(whileBreak)},
	    {"whileContinue", details::createFunctionWrapper(whileContinue)},
	};
	runTraceTests("loop-tests", tests);
}

TEST_CASE("Runtime Call Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"simpleDirectCall", details::createFunctionWrapper(simpleDirectCall)},
	    {"loopDirectCall", details::createFunctionWrapper(loopDirectCall)},
	    {"useFirstArg", details::createFunctionWrapper(useFirstArg)},
	    {"useSecondArg", details::createFunctionWrapper(useSecondArg)},
	    {"useNoArg", details::createFunctionWrapper(useNoArg)},
	    {"lambdaRuntimeFunction", details::createFunctionWrapper(lambdaRuntimeFunction)},
	    {"nestedLambdaRuntimeFunction", details::createFunctionWrapper(nestedLambdaRuntimeFunction)},
	    {"callSameFunction", details::createFunctionWrapper(callSameFunction)},
	    {"voidFuncCall", details::createFunctionWrapper(voidFuncCall)},
	    {"callTwoFunctions", details::createFunctionWrapper(callTwoFunctions)}};
	runTraceTests("runtime-call-tests", tests);
}

TEST_CASE("Enum Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"handleEnum", details::createFunctionWrapper(handleEnum)},
	    {"isEnum", details::createFunctionWrapper(isEnum)},
	    {"getEnum", details::createFunctionWrapper(getEnum)},
	    {"callEnumFunction", details::createFunctionWrapper(callEnumFunction)},
	    {"callEnumClassFunction", details::createFunctionWrapper(callEnumClassFunction)},
	    {"handleEnumLogLevel", details::createFunctionWrapper(handleEnumLogLevel)},
	};
	runTraceTests("enum-tests", tests);
}

TEST_CASE("Bool Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"boolNot", details::createFunctionWrapper(boolNot)},
	    {"boolAnd", details::createFunctionWrapper(boolAnd)},
	    {"boolOr", details::createFunctionWrapper(boolOr)},
	    {"boolAssignment", details::createFunctionWrapper(boolAssignment)},
	    {"boolAssignmentOr", details::createFunctionWrapper(boolAssignmentOr)},
	    {"boolConst", details::createFunctionWrapper(boolConst)},
	    {"boolEquals", details::createFunctionWrapper(boolEquals)},
	    {"boolNotEquals", details::createFunctionWrapper(boolNotEquals)},
	    {"boolIfElse", details::createFunctionWrapper(boolIfElse)},
	    {"boolNestedFunction", details::createFunctionWrapper(boolNestedFunction)},
	    {"boolStoredUsedTwice", details::createFunctionWrapper(boolStoredUsedTwice)},
	    {"boolToIntArithmetic", details::createFunctionWrapper(boolToIntArithmetic)},
	};
	runTraceTests("bool-tests", tests);
}

TEST_CASE("Static Trace Test") {

	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
// these tests are sensitive to compiler options and not supported on ARM
#ifndef __aarch64__
	    {"staticLoop", details::createFunctionWrapper(staticLoop)},
	    {"staticLoopWithDynamicLoop", details::createFunctionWrapper(staticLoopWithDynamicLoop)},
	    {"staticLoopWithDynamicLoopPostIncrement",
	     details::createFunctionWrapper(staticLoopWithDynamicLoopPostIncrement)},
	    {"staticLoopWithDynamicLoopPreIncrement",
	     details::createFunctionWrapper(staticLoopWithDynamicLoopPreIncrement)},
	    {"staticLoopWithDynamicLoopNotEqual", details::createFunctionWrapper(staticLoopWithDynamicLoopNotEqual)},
#endif
	    {"staticIterator", details::createFunctionWrapper(staticIterator)},
	    {"staticConstIterator", details::createFunctionWrapper(staticConstIterator)},
	    {"staticLoopIncrement", details::createFunctionWrapper(staticLoopIncrement)},
	    {"staticWhileLoopDecrement", details::createFunctionWrapper(staticWhileLoopDecrement)},
	    {"staticPreIncrement", details::createFunctionWrapper(staticPreIncrement)},
	    {"staticPreDecrement", details::createFunctionWrapper(staticPreDecrement)},
	    {"staticNestedLoop", details::createFunctionWrapper(staticNestedLoop)},
	    {"staticLoopMultipleAccumulators", details::createFunctionWrapper(staticLoopMultipleAccumulators)},
	    {"staticLoopSingleIteration", details::createFunctionWrapper(staticLoopSingleIteration)},
	    {"staticCountdown", details::createFunctionWrapper(staticCountdown)},
	    {"staticLoopWithArg", details::createFunctionWrapper(staticLoopWithArg)},
	    {"staticSequentialLoops", details::createFunctionWrapper(staticSequentialLoops)},
	    {"staticLoopAccumulateCounter", details::createFunctionWrapper(staticLoopAccumulateCounter)},
	    {"staticIteratorSum", details::createFunctionWrapper(staticIteratorSum)},
	    {"staticRawArrayIterator", details::createFunctionWrapper(staticRawArrayIterator)},
	    {"staticStdArrayIterator", details::createFunctionWrapper(staticStdArrayIterator)},
	    {"staticEnumerateWeightedSum", details::createFunctionWrapper(staticEnumerateWeightedSum)},
	    {"staticEnumerateSum", details::createFunctionWrapper(staticEnumerateSum)}};
	runTraceTests("static-loop-tests", tests);
}

TEST_CASE("Value Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    // default constructor
	    {"constructAndAccess", details::createFunctionWrapper(constructAndAccess)},
	    {"constructSetBothFields", details::createFunctionWrapper(constructSetBothFields)},
	    {"constructNonTrivialDefault", details::createFunctionWrapper(constructNonTrivialDefault)},
	    // parameterised constructor
	    {"constructWithArgs", details::createFunctionWrapper(constructWithArgs)},
	    // copy constructor and copy assignment
	    {"copyConstruct", details::createFunctionWrapper(copyConstruct)},
	    {"copyAssign", details::createFunctionWrapper(copyAssign)},
	    {"copyConstructNonTrivial", details::createFunctionWrapper(copyConstructNonTrivial)},
	    // move constructor (no traceCopy/ASSIGN op should appear for the move itself)
	    {"moveConstructTrivial", details::createFunctionWrapper(moveConstructTrivial)},
	    {"returnByValue", details::createFunctionWrapper(returnByValue)},
	    // static (fully-unrolled) loop with per-iteration alloca assigned into an outer struct
	    {"staticLoopAssignStructToOuter", details::createFunctionWrapper(staticLoopAssignStructToOuter)},
	    // destructor
	    {"nonTrivialDestructor", details::createFunctionWrapper(nonTrivialDestructor)},
	    // loops
	    {"modifyInLoop", details::createFunctionWrapper(modifyInLoop)},
	    {"copyInLoop", details::createFunctionWrapper(copyInLoop)},
	    {"constructAndCall", details::createFunctionWrapper(constructAndCall)},
	    // struct in conditional return paths
	    {"structInConditionalReturn", details::createFunctionWrapper(structInConditionalReturn)},
	    {"structInBothBranches", details::createFunctionWrapper(structInBothBranches)},
	    // mixed-alignment struct tests
	    {"mixedAlignSetAll", details::createFunctionWrapper(mixedAlignSetAll)},
	    {"mixedAlignNoClobber", details::createFunctionWrapper(mixedAlignNoClobber)},
	    {"reversePaddingAccess", details::createFunctionWrapper(reversePaddingAccess)},
	    {"doubleAndByteAccess", details::createFunctionWrapper(doubleAndByteAccess)},
	    {"mixedAlignModifyInLoop", details::createFunctionWrapper(mixedAlignModifyInLoop)},
	    {"mixedAlignConditionalReturn", details::createFunctionWrapper(mixedAlignConditionalReturn)},
	    // multi-struct, multi-loop tests
	    {"multiStructMultiLoop", details::createFunctionWrapper(multiStructMultiLoop)},
	    {"twoStructsSameLoop", details::createFunctionWrapper(twoStructsSameLoop)},
	    {"outerAndInnerStructLoop", details::createFunctionWrapper(outerAndInnerStructLoop)},
	    {"multiStructConditionalLoop", details::createFunctionWrapper(multiStructConditionalLoop)},
	    {"structInNestedConditionalReturn", details::createFunctionWrapper(structInNestedConditionalReturn)},
	    // nested function + struct tests
	    {"modifyStructInLoopWithNestedCall", details::createFunctionWrapper(modifyStructInLoopWithNestedCall)},
	    {"constructStructInLoopWithNestedCall", details::createFunctionWrapper(constructStructInLoopWithNestedCall)},
	    {"multipleNestedCallsInLoop", details::createFunctionWrapper(multipleNestedCallsInLoop)},
	    // alloca merge bug: different-sized structs with non-overlapping lifetimes
	    {"allocaMergeBug", details::createFunctionWrapper(allocaMergeBug)},
	    {"allocaMergeInLoop", details::createFunctionWrapper(allocaMergeInLoop)},

	};
	runTraceTests("value-tracing-tests", tests);
}

TEST_CASE("Pointer Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"getField", details::createFunctionWrapper(getField)},
	    {"setFieldConst", details::createFunctionWrapper(setFieldConst)},
	    {"setFieldIndirect", details::createFunctionWrapper(setFieldIndirect)},
	    {"customPointerAdd", details::createFunctionWrapper(customPointerAdd)},
	    {"pointerAdd", details::createFunctionWrapper(pointerAdd)},
	    {"pointerAddConst", details::createFunctionWrapper(pointerAddConst)},
	    {"pointerSub", details::createFunctionWrapper(pointerSub)},
	    {"pointerSubConst", details::createFunctionWrapper(pointerSubConst)},
	    {"ptrAssignment", details::createFunctionWrapper(ptrAssignment)},
	    {"load", details::createFunctionWrapper(load)},
	    {"loadConst", details::createFunctionWrapper(loadConst)},
	    {"castVoidPtr", details::createFunctionWrapper(castVoidPtr)},
	    {"isNullptr_i8", details::createFunctionWrapper(isNullptr<int8_t>)},
	    {"ptrEquals_i8", details::createFunctionWrapper(ptrEquals<int8_t>)},
	    {"ptrNotEquals_i8", details::createFunctionWrapper(ptrNotEquals<int8_t>)},
	    {"ptrLessThan_i8", details::createFunctionWrapper(ptrLessThan<int8_t>)},
	    {"ptrLessThanEquals_i8", details::createFunctionWrapper(ptrLessThanEquals<int8_t>)},
	    {"ptrGreaterThan_i8", details::createFunctionWrapper(ptrGreaterThan<int8_t>)},
	    {"ptrGreaterThanEquals_i8", details::createFunctionWrapper(ptrGreaterThanEquals<int8_t>)},
	    {"castPtrAndGetValue_i8", details::createFunctionWrapper(castPtrAndGetValue<int8_t, int16_t>)},
	    {"sumArray", details::createFunctionWrapper(sumArray)},
	    {"addArray_i8", details::createFunctionWrapper(addArray<int8_t>)},
	    {"callMemcpy", details::createFunctionWrapper(callMemcpy)},
	    {"passCustomClass", details::createFunctionWrapper(passCustomClass)},
	    {"castCustomClass", details::createFunctionWrapper(castCustomClass)},
	    {"specializeType", details::createFunctionWrapper(specializeType)},
	    {"useWrapper", details::createFunctionWrapper(useWrapper)},
	    // pointer arithmetic with different pointer element types (fixed int32_t offset)
	    {"pointerAdd_i8_i32", details::createFunctionWrapper(pointerAddInt<int8_t, int32_t>)},
	    {"pointerAdd_i16_i32", details::createFunctionWrapper(pointerAddInt<int16_t, int32_t>)},
	    {"pointerAdd_i64_i32", details::createFunctionWrapper(pointerAddInt<int64_t, int32_t>)},
	    // pointer arithmetic with different integer offset types (fixed int32_t pointer element)
	    {"pointerAdd_i32_i8", details::createFunctionWrapper(pointerAddInt<int32_t, int8_t>)},
	    {"pointerAdd_i32_i16", details::createFunctionWrapper(pointerAddInt<int32_t, int16_t>)},
	    {"pointerAdd_i32_i64", details::createFunctionWrapper(pointerAddInt<int32_t, int64_t>)},
	    {"pointerAdd_i32_ui32", details::createFunctionWrapper(pointerAddInt<int32_t, uint32_t>)},
	    {"pointerAdd_i32_ui64", details::createFunctionWrapper(pointerAddInt<int32_t, uint64_t>)},
	    // pointer subtraction with different types
	    {"pointerSub_i8_i32", details::createFunctionWrapper(pointerSubInt<int8_t, int32_t>)},
	    {"pointerSub_i16_i32", details::createFunctionWrapper(pointerSubInt<int16_t, int32_t>)},
	    {"pointerSub_i64_i32", details::createFunctionWrapper(pointerSubInt<int64_t, int32_t>)},
	    {"pointerSub_i32_i8", details::createFunctionWrapper(pointerSubInt<int32_t, int8_t>)},
	    {"pointerSub_i32_i16", details::createFunctionWrapper(pointerSubInt<int32_t, int16_t>)},
	    {"pointerSub_i32_i64", details::createFunctionWrapper(pointerSubInt<int32_t, int64_t>)},
	    // constant pointer arithmetic for different element types
	    {"pointerAddConst_i8", details::createFunctionWrapper(pointerAddConstInt<int8_t>)},
	    {"pointerAddConst_i16", details::createFunctionWrapper(pointerAddConstInt<int16_t>)},
	    {"pointerAddConst_i64", details::createFunctionWrapper(pointerAddConstInt<int64_t>)},
	    {"pointerSubConst_i8", details::createFunctionWrapper(pointerSubConstInt<int8_t>)},
	    {"pointerSubConst_i16", details::createFunctionWrapper(pointerSubConstInt<int16_t>)},
	    {"pointerSubConst_i64", details::createFunctionWrapper(pointerSubConstInt<int64_t>)},
	    // compound assignment operators: +=, -=, ++
	    {"pointerPlusAssign_i32_i32", details::createFunctionWrapper(pointerPlusAssign<int32_t, int32_t>)},
	    {"pointerPlusAssign_i8_i32", details::createFunctionWrapper(pointerPlusAssign<int8_t, int32_t>)},
	    {"pointerPlusAssign_i64_i32", details::createFunctionWrapper(pointerPlusAssign<int64_t, int32_t>)},
	    {"pointerPlusAssign_i32_i8", details::createFunctionWrapper(pointerPlusAssign<int32_t, int8_t>)},
	    {"pointerPlusAssign_i32_i64", details::createFunctionWrapper(pointerPlusAssign<int32_t, int64_t>)},
	    {"pointerMinusAssign_i32_i32", details::createFunctionWrapper(pointerMinusAssign<int32_t, int32_t>)},
	    {"pointerMinusAssign_i8_i32", details::createFunctionWrapper(pointerMinusAssign<int8_t, int32_t>)},
	    {"pointerMinusAssign_i64_i32", details::createFunctionWrapper(pointerMinusAssign<int64_t, int32_t>)},
	    {"pointerMinusAssign_i32_i8", details::createFunctionWrapper(pointerMinusAssign<int32_t, int8_t>)},
	    {"pointerMinusAssign_i32_i64", details::createFunctionWrapper(pointerMinusAssign<int32_t, int64_t>)},
	    {"pointerPreIncrement_i8", details::createFunctionWrapper(pointerPreIncrement<int8_t>)},
	    {"pointerPreIncrement_i32", details::createFunctionWrapper(pointerPreIncrement<int32_t>)},
	    {"pointerPreIncrement_i64", details::createFunctionWrapper(pointerPreIncrement<int64_t>)},
	    // offsets C++ already knows, and pointer arithmetic without copies (issue #517)
	    {"pointerAddZero", details::createFunctionWrapper(pointerAddZero)},
	    {"derefPointerTemporary", details::createFunctionWrapper(derefPointerTemporary)},
	    {"pointerSubUnsignedConst", details::createFunctionWrapper(pointerSubUnsignedConst)},
	    {"bytePointerIndexSizeT", details::createFunctionWrapper(bytePointerIndexSizeT)},
	    {"staticOffsetLoop", details::createFunctionWrapper(staticOffsetLoop)},
	    {"getSecondField", details::createFunctionWrapper(getSecondField)},
	    {"storeThroughStaleReference", details::createFunctionWrapper(storeThroughStaleReference)},
	    {"assignToZeroOffset", details::createFunctionWrapper(assignToZeroOffset)},
	    {"addToAllInLoop", details::createFunctionWrapper(addToAllInLoop)},
	    {"moveThenReassign", details::createFunctionWrapper(moveThenReassign)},
	};
	runTraceTests("pointer-tests", tests);
}

namespace {
std::string traceWithOptions(std::function<void()> func, const engine::Options& options) {
	nautilus::log::options::setLogAddresses(false);
	nautilus::log::options::setLogSourceLocations(false);
	std::list<compiler::CompilableFunction> functionsToTrace;
	functionsToTrace.emplace_back("execute", func);
	common::Arena arena;
	return tracing::TraceContext::Trace(functionsToTrace, options, arena)->toString();
}
} // namespace

namespace {
val<int32_t> copyTwice(val<int32_t> x) {
	val<int32_t> a = x;
	val<int32_t> b = a;
	b = b + 1;
	return a + b;
}
} // namespace

// dump.copySites records the tag of every copy, and formatCopySites groups them by call site.
TEST_CASE("Copy sites are attributed") {
	auto traceCopySites = [](const engine::Options& options) {
		std::list<compiler::CompilableFunction> functionsToTrace;
		functionsToTrace.emplace_back("execute", details::createFunctionWrapper(copyTwice));
		common::Arena arena;
		auto module = tracing::TraceContext::Trace(functionsToTrace, options, arena);
		tracing::SourceLocationResolver resolver;
		return std::make_pair(module->getFunction("execute")->copySites.size(),
		                      tracing::formatCopySites(*module, resolver));
	};

	auto [unrecorded, emptyReport] = traceCopySites(engine::Options());
	CHECK(unrecorded == 0);
	CHECK(emptyReport.starts_with("0 copies traced"));

	engine::Options options;
	options.setOption("dump.copySites", true);
	auto [recorded, report] = traceCopySites(options);
	// `a = x` and `b = a`; `b = b + 1` is an assignment, not a copy.
	CHECK(recorded == 2);
	CHECK(report.starts_with("2 copies traced"));
	CHECK(report.find("by call chain") != std::string::npos);
	CHECK(report.find("by the first frame outside nautilus") != std::string::npos);
}

// engine.foldStaticConstants=false traces offsets and literals the way they were traced before they were folded.
TEST_CASE("Static constant folding can be disabled") {
	engine::Options unfolded;
	unfolded.setOption("engine.foldStaticConstants", false);

	auto folded = traceWithOptions(details::createFunctionWrapper(pointerAddConst), engine::Options());
	CHECK(folded.find("MUL") == std::string::npos);
	auto pointerAddConstUnfolded = traceWithOptions(details::createFunctionWrapper(pointerAddConst), unfolded);
	CHECK(pointerAddConstUnfolded.find("CONST\t$2\t2\t:ui64") != std::string::npos);
	CHECK(pointerAddConstUnfolded.find("CONST\t$3\t4\t:ui64") != std::string::npos);
	CHECK(pointerAddConstUnfolded.find("MUL") != std::string::npos);

	auto bytePointerUnfolded = traceWithOptions(details::createFunctionWrapper(bytePointerIndexSizeT), unfolded);
	CHECK(bytePointerUnfolded.find("MUL") != std::string::npos);

	auto literalFolded = traceWithOptions(details::createFunctionWrapper(addInt64AndLiteral), engine::Options());
	CHECK(literalFolded.find("CAST") == std::string::npos);
	auto literalUnfolded = traceWithOptions(details::createFunctionWrapper(addInt64AndLiteral), unfolded);
	CHECK(literalUnfolded.find("CONST\t$2\t1\t:i32") != std::string::npos);
	CHECK(literalUnfolded.find("CAST") != std::string::npos);

	// a static_val is folded like a literal
	auto staticFolded = traceWithOptions(details::createFunctionWrapper(addInt64AndStaticVal), engine::Options());
	CHECK(staticFolded.find("CAST") == std::string::npos);
	CHECK(staticFolded.find("CONST\t$2\t3\t:i64") != std::string::npos);
	auto staticUnfolded = traceWithOptions(details::createFunctionWrapper(addInt64AndStaticVal), unfolded);
	CHECK(staticUnfolded.find("CONST\t$2\t3\t:i32") != std::string::npos);
	CHECK(staticUnfolded.find("CAST") != std::string::npos);
	auto staticCompareFolded =
	    traceWithOptions(details::createFunctionWrapper(compareUInt32AndStaticVal), engine::Options());
	CHECK(staticCompareFolded.find("CAST") == std::string::npos);
	CHECK(staticCompareFolded.find("CONST\t$2\t4294967295\t:ui32") != std::string::npos);

	// The option applies to the trace it was given to only.
	CHECK(traceWithOptions(details::createFunctionWrapper(pointerAddConst), engine::Options()) == folded);
}

// The same option in the default pipeline: the recorded NIR has the arithmetic or not, the converted NIR never does.
TEST_CASE("Static constant folding can be disabled in the NIR tracer") {
	const auto countOf = [](const nir::Module& module, nir::Op op) {
		return std::count_if(module.insts.begin(), module.insts.end(),
		                     [&](const nir::Inst& inst) { return inst.op == static_cast<uint16_t>(op); });
	};
	const auto check = [&](const std::function<void()>& func, nir::Op op) {
		engine::Options unfoldedOptions;
		unfoldedOptions.setOption("engine.foldStaticConstants", false);
		common::Arena foldedArena, unfoldedArena;
		const auto folded = traceDirect(func, foldedArena);
		const auto unfolded = traceDirect(func, unfoldedArena, unfoldedOptions);
		INFO("folded:\n" << nir::print(folded) << "\nunfolded:\n" << nir::print(unfolded));
		CHECK(countOf(folded, op) == 0);
		CHECK(countOf(unfolded, op) > 0);
		CHECK(nir::print(conversion::convert(folded)) == nir::print(conversion::convert(unfolded)));
	};
	check(details::createFunctionWrapper(pointerAddConst), nir::Op::Mul);
	check(details::createFunctionWrapper(addInt64AndLiteral), nir::Op::Cast);
	check(details::createFunctionWrapper(addInt64AndStaticVal), nir::Op::Cast);
}

TEST_CASE("Cast Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"staticCast_i8_i8", details::createFunctionWrapper(staticCastExpression<int8_t, int8_t>)},
	    {"staticCast_i8_i16", details::createFunctionWrapper(staticCastExpression<int8_t, int16_t>)},
	    {"staticCast_i8_i32", details::createFunctionWrapper(staticCastExpression<int8_t, int32_t>)},
	    {"staticCast_i8_i64", details::createFunctionWrapper(staticCastExpression<int8_t, int64_t>)},
	    {"staticCast_i8_ui8", details::createFunctionWrapper(staticCastExpression<int8_t, uint8_t>)},
	    {"staticCast_i8_ui16", details::createFunctionWrapper(staticCastExpression<int8_t, uint16_t>)},
	    {"staticCast_i8_ui32", details::createFunctionWrapper(staticCastExpression<int8_t, uint32_t>)},
	    {"staticCast_i8_ui64", details::createFunctionWrapper(staticCastExpression<int8_t, uint64_t>)},
	    {"staticCast_i16_i8", details::createFunctionWrapper(staticCastExpression<int16_t, int8_t>)},
	    // i16 casts
	    {"staticCast_i16_i16", details::createFunctionWrapper(staticCastExpression<int16_t, int16_t>)},
	    {"staticCast_i16_i32", details::createFunctionWrapper(staticCastExpression<int16_t, int32_t>)},
	    {"staticCast_i16_i64", details::createFunctionWrapper(staticCastExpression<int16_t, int64_t>)},
	    {"staticCast_i16_ui8", details::createFunctionWrapper(staticCastExpression<int16_t, uint8_t>)},
	    {"staticCast_i16_ui16", details::createFunctionWrapper(staticCastExpression<int16_t, uint16_t>)},
	    {"staticCast_i16_ui32", details::createFunctionWrapper(staticCastExpression<int16_t, uint32_t>)},
	    {"staticCast_i16_ui64", details::createFunctionWrapper(staticCastExpression<int16_t, uint64_t>)},
	    // i32 casts
	    {"staticCast_i32_i8", details::createFunctionWrapper(staticCastExpression<int32_t, int8_t>)},
	    {"staticCast_i32_i16", details::createFunctionWrapper(staticCastExpression<int32_t, int16_t>)},
	    {"staticCast_i32_i32", details::createFunctionWrapper(staticCastExpression<int32_t, int32_t>)},
	    {"staticCast_i32_i64", details::createFunctionWrapper(staticCastExpression<int32_t, int64_t>)},
	    {"staticCast_i32_ui8", details::createFunctionWrapper(staticCastExpression<int32_t, uint8_t>)},
	    {"staticCast_i32_ui16", details::createFunctionWrapper(staticCastExpression<int32_t, uint16_t>)},
	    {"staticCast_i32_ui32", details::createFunctionWrapper(staticCastExpression<int32_t, uint32_t>)},
	    {"staticCast_i32_ui64", details::createFunctionWrapper(staticCastExpression<int32_t, uint64_t>)},
	    // i64 casts
	    {"staticCast_i64_i8", details::createFunctionWrapper(staticCastExpression<int64_t, int8_t>)},
	    {"staticCast_i64_i16", details::createFunctionWrapper(staticCastExpression<int64_t, int16_t>)},
	    {"staticCast_i64_i32", details::createFunctionWrapper(staticCastExpression<int64_t, int32_t>)},
	    {"staticCast_i64_i64", details::createFunctionWrapper(staticCastExpression<int64_t, int64_t>)},
	    {"staticCast_i64_ui8", details::createFunctionWrapper(staticCastExpression<int64_t, uint8_t>)},
	    {"staticCast_i64_ui16", details::createFunctionWrapper(staticCastExpression<int64_t, uint16_t>)},
	    {"staticCast_i64_ui32", details::createFunctionWrapper(staticCastExpression<int64_t, uint32_t>)},
	    {"staticCast_i64_ui64", details::createFunctionWrapper(staticCastExpression<int64_t, uint64_t>)},
	    // ui8 casts
	    {"staticCast_ui8_i8", details::createFunctionWrapper(staticCastExpression<uint8_t, int8_t>)},
	    {"staticCast_ui8_i16", details::createFunctionWrapper(staticCastExpression<uint8_t, int16_t>)},
	    {"staticCast_ui8_i32", details::createFunctionWrapper(staticCastExpression<uint8_t, int32_t>)},
	    {"staticCast_ui8_i64", details::createFunctionWrapper(staticCastExpression<uint8_t, int64_t>)},
	    {"staticCast_ui8_ui8", details::createFunctionWrapper(staticCastExpression<uint8_t, uint8_t>)},
	    {"staticCast_ui8_ui16", details::createFunctionWrapper(staticCastExpression<uint8_t, uint16_t>)},
	    {"staticCast_ui8_ui32", details::createFunctionWrapper(staticCastExpression<uint8_t, uint32_t>)},
	    {"staticCast_ui8_ui64", details::createFunctionWrapper(staticCastExpression<uint8_t, uint64_t>)},
	    // i16 casts
	    {"staticCast_ui16_i8", details::createFunctionWrapper(staticCastExpression<uint16_t, int8_t>)},
	    {"staticCast_ui16_i16", details::createFunctionWrapper(staticCastExpression<uint16_t, int16_t>)},
	    {"staticCast_ui16_i32", details::createFunctionWrapper(staticCastExpression<uint16_t, int32_t>)},
	    {"staticCast_ui16_i64", details::createFunctionWrapper(staticCastExpression<uint16_t, int64_t>)},
	    {"staticCast_ui16_ui8", details::createFunctionWrapper(staticCastExpression<uint16_t, uint8_t>)},
	    {"staticCast_ui16_ui16", details::createFunctionWrapper(staticCastExpression<uint16_t, uint16_t>)},
	    {"staticCast_ui16_ui32", details::createFunctionWrapper(staticCastExpression<uint16_t, uint32_t>)},
	    {"staticCast_ui16_ui64", details::createFunctionWrapper(staticCastExpression<uint16_t, uint64_t>)},
	    // ui32 casts
	    {"staticCast_ui32_i8", details::createFunctionWrapper(staticCastExpression<uint32_t, int8_t>)},
	    {"staticCast_ui32_i16", details::createFunctionWrapper(staticCastExpression<uint32_t, int16_t>)},
	    {"staticCast_ui32_i32", details::createFunctionWrapper(staticCastExpression<uint32_t, int32_t>)},
	    {"staticCast_ui32_i64", details::createFunctionWrapper(staticCastExpression<uint32_t, int64_t>)},
	    {"staticCast_ui32_ui8", details::createFunctionWrapper(staticCastExpression<uint32_t, uint8_t>)},
	    {"staticCast_ui32_ui16", details::createFunctionWrapper(staticCastExpression<uint32_t, uint16_t>)},
	    {"staticCast_ui32_ui32", details::createFunctionWrapper(staticCastExpression<uint32_t, uint32_t>)},
	    {"staticCast_ui32_ui64", details::createFunctionWrapper(staticCastExpression<uint32_t, uint64_t>)},
	    // i64 casts
	    {"staticCast_ui64_i8", details::createFunctionWrapper(staticCastExpression<uint64_t, int8_t>)},
	    {"staticCast_ui64_i16", details::createFunctionWrapper(staticCastExpression<uint64_t, int16_t>)},
	    {"staticCast_ui64_i32", details::createFunctionWrapper(staticCastExpression<uint64_t, int32_t>)},
	    {"staticCast_ui64_i64", details::createFunctionWrapper(staticCastExpression<uint64_t, int64_t>)},
	    {"staticCast_ui64_ui8", details::createFunctionWrapper(staticCastExpression<uint64_t, uint8_t>)},
	    {"staticCast_ui64_ui16", details::createFunctionWrapper(staticCastExpression<uint64_t, uint16_t>)},
	    {"staticCast_ui64_ui32", details::createFunctionWrapper(staticCastExpression<uint64_t, uint32_t>)},
	    {"staticCast_ui64_ui64", details::createFunctionWrapper(staticCastExpression<uint64_t, uint64_t>)},
	    // float casts
	    {"staticCast_f_i8", details::createFunctionWrapper(staticCastExpression<float, int8_t>)},
	    {"staticCast_f_i16", details::createFunctionWrapper(staticCastExpression<float, int16_t>)},
	    {"staticCast_f_i32", details::createFunctionWrapper(staticCastExpression<float, int32_t>)},
	    {"staticCast_f_i64", details::createFunctionWrapper(staticCastExpression<float, int64_t>)},
	    {"staticCast_f_ui8", details::createFunctionWrapper(staticCastExpression<float, uint8_t>)},
	    {"staticCast_f_ui16", details::createFunctionWrapper(staticCastExpression<float, uint16_t>)},
	    {"staticCast_f_ui32", details::createFunctionWrapper(staticCastExpression<float, uint32_t>)},
	    {"staticCast_f_ui64", details::createFunctionWrapper(staticCastExpression<float, uint64_t>)},
	    // double casts
	    {"staticCast_d_i8", details::createFunctionWrapper(staticCastExpression<double, int8_t>)},
	    {"staticCast_d_i16", details::createFunctionWrapper(staticCastExpression<double, int16_t>)},
	    {"staticCast_d_i32", details::createFunctionWrapper(staticCastExpression<double, int32_t>)},
	    {"staticCast_d_i64", details::createFunctionWrapper(staticCastExpression<double, int64_t>)},
	    {"staticCast_d_ui8", details::createFunctionWrapper(staticCastExpression<double, uint8_t>)},
	    {"staticCast_d_ui16", details::createFunctionWrapper(staticCastExpression<double, uint16_t>)},
	    {"staticCast_d_ui32", details::createFunctionWrapper(staticCastExpression<double, uint32_t>)},
	    {"staticCast_d_ui64", details::createFunctionWrapper(staticCastExpression<double, uint64_t>)},

	    {"implicitCast_i8_i8", details::createFunctionWrapper(implicitCastExpression<int8_t, int8_t>)},
	    {"implicitCast_i8_i16", details::createFunctionWrapper(implicitCastExpression<int8_t, int16_t>)},
	    {"implicitCast_i8_i32", details::createFunctionWrapper(implicitCastExpression<int8_t, int32_t>)},
	    {"implicitCast_i8_i64", details::createFunctionWrapper(implicitCastExpression<int8_t, int64_t>)},
	    {"implicitCast_i8_ui8", details::createFunctionWrapper(implicitCastExpression<int8_t, uint8_t>)},
	    {"implicitCast_i8_ui16", details::createFunctionWrapper(implicitCastExpression<int8_t, uint16_t>)},
	    {"implicitCast_i8_ui32", details::createFunctionWrapper(implicitCastExpression<int8_t, uint32_t>)},
	    {"implicitCast_i8_ui64", details::createFunctionWrapper(implicitCastExpression<int8_t, uint64_t>)},
	    {"implicitCast_i16_i8", details::createFunctionWrapper(implicitCastExpression<int16_t, int8_t>)},
	    // i16 casts
	    {"implicitCast_i16_i16", details::createFunctionWrapper(implicitCastExpression<int16_t, int16_t>)},
	    {"implicitCast_i16_i32", details::createFunctionWrapper(implicitCastExpression<int16_t, int32_t>)},
	    {"implicitCast_i16_i64", details::createFunctionWrapper(implicitCastExpression<int16_t, int64_t>)},
	    {"implicitCast_i16_ui8", details::createFunctionWrapper(implicitCastExpression<int16_t, uint8_t>)},
	    {"implicitCast_i16_ui16", details::createFunctionWrapper(implicitCastExpression<int16_t, uint16_t>)},
	    {"implicitCast_i16_ui32", details::createFunctionWrapper(implicitCastExpression<int16_t, uint32_t>)},
	    {"implicitCast_i16_ui64", details::createFunctionWrapper(implicitCastExpression<int16_t, uint64_t>)},
	    // i32 casts
	    {"implicitCast_i32_i8", details::createFunctionWrapper(implicitCastExpression<int32_t, int8_t>)},
	    {"implicitCast_i32_i16", details::createFunctionWrapper(implicitCastExpression<int32_t, int16_t>)},
	    {"implicitCast_i32_i32", details::createFunctionWrapper(implicitCastExpression<int32_t, int32_t>)},
	    {"implicitCast_i32_i64", details::createFunctionWrapper(implicitCastExpression<int32_t, int64_t>)},
	    {"implicitCast_i32_ui8", details::createFunctionWrapper(implicitCastExpression<int32_t, uint8_t>)},
	    {"implicitCast_i32_ui16", details::createFunctionWrapper(implicitCastExpression<int32_t, uint16_t>)},
	    {"implicitCast_i32_ui32", details::createFunctionWrapper(implicitCastExpression<int32_t, uint32_t>)},
	    {"implicitCast_i32_ui64", details::createFunctionWrapper(implicitCastExpression<int32_t, uint64_t>)},
	    // i64 casts
	    {"implicitCast_i64_i8", details::createFunctionWrapper(implicitCastExpression<int64_t, int8_t>)},
	    {"implicitCast_i64_i16", details::createFunctionWrapper(implicitCastExpression<int64_t, int16_t>)},
	    {"implicitCast_i64_i32", details::createFunctionWrapper(implicitCastExpression<int64_t, int32_t>)},
	    {"implicitCast_i64_i64", details::createFunctionWrapper(implicitCastExpression<int64_t, int64_t>)},
	    {"implicitCast_i64_ui8", details::createFunctionWrapper(implicitCastExpression<int64_t, uint8_t>)},
	    {"implicitCast_i64_ui16", details::createFunctionWrapper(implicitCastExpression<int64_t, uint16_t>)},
	    {"implicitCast_i64_ui32", details::createFunctionWrapper(implicitCastExpression<int64_t, uint32_t>)},
	    {"implicitCast_i64_ui64", details::createFunctionWrapper(implicitCastExpression<int64_t, uint64_t>)},
	    // ui8 casts
	    {"implicitCast_ui8_i8", details::createFunctionWrapper(implicitCastExpression<uint8_t, int8_t>)},
	    {"implicitCast_ui8_i16", details::createFunctionWrapper(implicitCastExpression<uint8_t, int16_t>)},
	    {"implicitCast_ui8_i32", details::createFunctionWrapper(implicitCastExpression<uint8_t, int32_t>)},
	    {"implicitCast_ui8_i64", details::createFunctionWrapper(implicitCastExpression<uint8_t, int64_t>)},
	    {"implicitCast_ui8_ui8", details::createFunctionWrapper(implicitCastExpression<uint8_t, uint8_t>)},
	    {"implicitCast_ui8_ui16", details::createFunctionWrapper(implicitCastExpression<uint8_t, uint16_t>)},
	    {"implicitCast_ui8_ui32", details::createFunctionWrapper(implicitCastExpression<uint8_t, uint32_t>)},
	    {"implicitCast_ui8_ui64", details::createFunctionWrapper(implicitCastExpression<uint8_t, uint64_t>)},
	    // i16 casts
	    {"implicitCast_ui16_i8", details::createFunctionWrapper(implicitCastExpression<uint16_t, int8_t>)},
	    {"implicitCast_ui16_i16", details::createFunctionWrapper(implicitCastExpression<uint16_t, int16_t>)},
	    {"implicitCast_ui16_i32", details::createFunctionWrapper(implicitCastExpression<uint16_t, int32_t>)},
	    {"implicitCast_ui16_i64", details::createFunctionWrapper(implicitCastExpression<uint16_t, int64_t>)},
	    {"implicitCast_ui16_ui8", details::createFunctionWrapper(implicitCastExpression<uint16_t, uint8_t>)},
	    {"implicitCast_ui16_ui16", details::createFunctionWrapper(implicitCastExpression<uint16_t, uint16_t>)},
	    {"implicitCast_ui16_ui32", details::createFunctionWrapper(implicitCastExpression<uint16_t, uint32_t>)},
	    {"implicitCast_ui16_ui64", details::createFunctionWrapper(implicitCastExpression<uint16_t, uint64_t>)},
	    // ui32 casts
	    {"implicitCast_ui32_i8", details::createFunctionWrapper(implicitCastExpression<uint32_t, int8_t>)},
	    {"implicitCast_ui32_i16", details::createFunctionWrapper(implicitCastExpression<uint32_t, int16_t>)},
	    {"implicitCast_ui32_i32", details::createFunctionWrapper(implicitCastExpression<uint32_t, int32_t>)},
	    {"implicitCast_ui32_i64", details::createFunctionWrapper(implicitCastExpression<uint32_t, int64_t>)},
	    {"implicitCast_ui32_ui8", details::createFunctionWrapper(implicitCastExpression<uint32_t, uint8_t>)},
	    {"implicitCast_ui32_ui16", details::createFunctionWrapper(implicitCastExpression<uint32_t, uint16_t>)},
	    {"implicitCast_ui32_ui32", details::createFunctionWrapper(implicitCastExpression<uint32_t, uint32_t>)},
	    {"implicitCast_ui32_ui64", details::createFunctionWrapper(implicitCastExpression<uint32_t, uint64_t>)},
	    // i64 casts
	    {"implicitCast_ui64_i8", details::createFunctionWrapper(implicitCastExpression<uint64_t, int8_t>)},
	    {"implicitCast_ui64_i16", details::createFunctionWrapper(implicitCastExpression<uint64_t, int16_t>)},
	    {"implicitCast_ui64_i32", details::createFunctionWrapper(implicitCastExpression<uint64_t, int32_t>)},
	    {"implicitCast_ui64_i64", details::createFunctionWrapper(implicitCastExpression<uint64_t, int64_t>)},
	    {"implicitCast_ui64_ui8", details::createFunctionWrapper(implicitCastExpression<uint64_t, uint8_t>)},
	    {"implicitCast_ui64_ui16", details::createFunctionWrapper(implicitCastExpression<uint64_t, uint16_t>)},
	    {"implicitCast_ui64_ui32", details::createFunctionWrapper(implicitCastExpression<uint64_t, uint32_t>)},
	    {"implicitCast_ui64_ui64", details::createFunctionWrapper(implicitCastExpression<uint64_t, uint64_t>)},
	    // float casts
	    {"implicitCast_f_i8", details::createFunctionWrapper(implicitCastExpression<float, int8_t>)},
	    {"implicitCast_f_i16", details::createFunctionWrapper(implicitCastExpression<float, int16_t>)},
	    {"implicitCast_f_i32", details::createFunctionWrapper(implicitCastExpression<float, int32_t>)},
	    {"implicitCast_f_i64", details::createFunctionWrapper(implicitCastExpression<float, int64_t>)},
	    {"implicitCast_f_ui8", details::createFunctionWrapper(implicitCastExpression<float, uint8_t>)},
	    {"implicitCast_f_ui16", details::createFunctionWrapper(implicitCastExpression<float, uint16_t>)},
	    {"implicitCast_f_ui32", details::createFunctionWrapper(implicitCastExpression<float, uint32_t>)},
	    {"implicitCast_f_ui64", details::createFunctionWrapper(implicitCastExpression<float, uint64_t>)},
	    // double casts
	    {"implicitCast_d_i8", details::createFunctionWrapper(implicitCastExpression<double, int8_t>)},
	    {"implicitCast_d_i16", details::createFunctionWrapper(implicitCastExpression<double, int16_t>)},
	    {"implicitCast_d_i32", details::createFunctionWrapper(implicitCastExpression<double, int32_t>)},
	    {"implicitCast_d_i64", details::createFunctionWrapper(implicitCastExpression<double, int64_t>)},
	    {"implicitCast_d_ui8", details::createFunctionWrapper(implicitCastExpression<double, uint8_t>)},
	    {"implicitCast_d_ui16", details::createFunctionWrapper(implicitCastExpression<double, uint16_t>)},
	    {"implicitCast_d_ui32", details::createFunctionWrapper(implicitCastExpression<double, uint32_t>)},
	    {"implicitCast_d_ui64", details::createFunctionWrapper(implicitCastExpression<double, uint64_t>)},
	};
	runTraceTests("cast-tests", tests);
}

void store_missing_downcast(val<unsigned int*> v) {
	*v = (val<long>) -1;
}

// Regression (issue #95): a native C++ ternary selecting between two
// pre-existing val<int32_t> lvalues (as opposed to fresh literals) hit both
// arms via the same copy-construction call site. The tracer's tag-based
// control-flow-merge detection treated the second arm's copy as a revisit of
// the first arm's already-recorded copy (same tag, since both arms reach the
// identical call site) and silently dropped it instead of recording it,
// so the STORE below always used the "true" arm's value regardless of the
// branch actually taken ("double jump" miscompilation).
void ternary_double_jump_gh_95(val<int32_t*> x, val<int32_t*> y) {
	val<int32_t> a {*x};
	val<int32_t> b {*y};
	*x = (val<int32_t>) (a > b ? a : b);
}

TEST_CASE("Regressions") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"store_mising_downcast-gh_#90", details::createFunctionWrapper(store_missing_downcast)},
	    {"ternary_double_jump-gh_#95", details::createFunctionWrapper(ternary_double_jump_gh_95)}};
	runTraceTests("regressions", tests);
}

TEST_CASE("Select Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"selectInt32True", details::createFunctionWrapper(selectInt32True)},
	    {"selectInt64True", details::createFunctionWrapper(selectInt64True)},
	    {"selectUInt32", details::createFunctionWrapper(selectUInt32)},
	    {"selectUInt64", details::createFunctionWrapper(selectUInt64)},
	    {"selectFloat", details::createFunctionWrapper(selectFloat)},
	    {"selectDouble", details::createFunctionWrapper(selectDouble)},
	    {"selectBool", details::createFunctionWrapper(selectBool)},
	    {"selectInt8", details::createFunctionWrapper(selectInt8)},
	    {"selectInt16", details::createFunctionWrapper(selectInt16)},
	    {"selectInLoop", details::createFunctionWrapper(selectInLoop)},
	    {"selectBasedOnComparison", details::createFunctionWrapper(selectBasedOnComparison)},
	    {"nestedSelect", details::createFunctionWrapper(nestedSelect)},
	    {"selectPointer", details::createFunctionWrapper(selectPointer)},
	    {"selectPointerAndDeref", details::createFunctionWrapper(selectPointerAndDeref)},
	};
	runTraceTests("expression-tests", tests);
}

TEST_CASE("Function Ptr Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"fnPtrIsNull", details::createFunctionWrapper(fnPtrIsNull)},
	    {"fnPtrNotNull", details::createFunctionWrapper(fnPtrNotNull)},
	    {"fnPtrEquals", details::createFunctionWrapper(fnPtrEquals)},
	    {"fnPtrNotEquals", details::createFunctionWrapper(fnPtrNotEquals)},
	    {"callThroughFnPtr", details::createFunctionWrapper(callThroughFnPtr)},
	    {"callVoidFnPtr", details::createFunctionWrapper(callVoidFnPtr)},
	    {"fnPtrToVoidPtr", details::createFunctionWrapper(fnPtrToVoidPtr)},
	    {"fnPtrAsTypedArg", details::createFunctionWrapper(fnPtrAsTypedArg)},
	    {"fnPtrCopyAndCall", details::createFunctionWrapper(fnPtrCopyAndCall)},
	    {"fnPtrAssignAndCall", details::createFunctionWrapper(fnPtrAssignAndCall)},
	    {"selectFnPtr", details::createFunctionWrapper(selectFnPtr)},
	    {"fnPtrInLoop", details::createFunctionWrapper(fnPtrInLoop)},
	    {"fnPtrNullBranch", details::createFunctionWrapper(fnPtrNullBranch)},
	    {"fnPtrFromLambda", details::createFunctionWrapper(fnPtrFromLambda)},
	    {"fnPtrRoundtripVoidPtr", details::createFunctionWrapper(fnPtrRoundtripVoidPtr)},
	    {"fnPtrInlineConst", details::createFunctionWrapper(fnPtrInlineConst)},
	    {"fnPtrInlineConstUnary", details::createFunctionWrapper(fnPtrInlineConstUnary)},
	};
	runTraceTests("function-ptr-tests", tests);
}

TEST_CASE("Path Explosion Trace Test") {
	// Stress fixtures for the symbolic-execution path-explosion behavior;
	// see nautilus/test/common/PathExplosionFunctions.hpp for the full
	// taxonomy and the expected path counts per fixture.
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"pathExplosion_baseline_oneCall", details::createFunctionWrapper(pathExplosion_baseline_oneCall)},
	    {"pathExplosion_baseline_threeCallsNoBranch",
	     details::createFunctionWrapper(pathExplosion_baseline_threeCallsNoBranch)},
	    {"pathExplosion_independentIfs_4", details::createFunctionWrapper(pathExplosion_independentIfs_4)},
	    {"pathExplosion_postCallBranch_1", details::createFunctionWrapper(pathExplosion_postCallBranch_1)},
	    {"pathExplosion_postCallBranch_2", details::createFunctionWrapper(pathExplosion_postCallBranch_2)},
	    {"pathExplosion_postCallBranch_3", details::createFunctionWrapper(pathExplosion_postCallBranch_3)},
	    {"pathExplosion_constraintBlind_dead", details::createFunctionWrapper(pathExplosion_constraintBlind_dead)},
	};
	runTraceTests("path-explosion-tests", tests);
}

// Golden dumps of the region metadata (docs/region.md) at every stage of the pipeline:
// the region markers in the trace, and the block- and operation-level regions the IR
// carries after conversion and after the passes that collapse a region's seams.
//
// The dumps carry each region's name (and, in the IR, its id) but not its source
// location: runTraceTests turns those off precisely so these files stay identical across
// checkouts and compilers. Which line a region() sits on is pinned by RegionTest.cpp.
TEST_CASE("Region Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"regionNamed", details::createFunctionWrapper(regionNamed)},
	    {"regionUnnamed", details::createFunctionWrapper(regionUnnamed)},
	    {"regionNested", details::createFunctionWrapper(regionNested)},
	    {"regionBranch", details::createFunctionWrapper(regionBranch)},
	};
	runTraceTests("region-tests", tests);
}

TEST_CASE("Nautilus Function Call Trace Test") {
	auto tests = std::vector<std::tuple<std::string, std::function<void()>>> {
	    {"nautilusFunction", details::createFunctionWrapper(nautilusFunction)},
	    {"nautilusFunction2", details::createFunctionWrapper(nautilusFunction2)},
	    {"nautilusFunctionVoid", details::createFunctionWrapper(nautilusFunctionVoid)},
	    {"nautilusFunctionMultipleResults", details::createFunctionWrapper(nautilusFunctionMultipleResults)},
	    {"nautilusFunctionNested", details::createFunctionWrapper(nautilusFunctionNested)},
	    {"nautilusFunctionConditional", details::createFunctionWrapper(nautilusFunctionConditional)},
	    {"nautilusFunctionLoop", details::createFunctionWrapper(nautilusFunctionLoop)},
	    {"nautilusFunctionMultiple", details::createFunctionWrapper(nautilusFunctionMultiple)},
	    {"nautilusFunctionRecursiveStyle", details::createFunctionWrapper(nautilusFunctionRecursiveStyle)},
	    {"nautilusFunctionComplex", details::createFunctionWrapper(nautilusFunctionComplex)},
	    {"nautilusFunctionInline", details::createFunctionWrapper(nautilusFunctionInline)},
	    {"nautilusFunctionInlineLambda", details::createFunctionWrapper(nautilusFunctionInlineLambda)},
	    {"nautilusFunctionInlineMember", details::createFunctionWrapper(nautilusFunctionInlineMember)},
	    {"nautilusFunctionMultipleInline", details::createFunctionWrapper(nautilusFunctionMultipleInline)},
	    {"nautilusFunctionGetFuncPtr", details::createFunctionWrapper(nautilusFunctionGetFuncPtr)},
	    {"nautilusFunctionInt8", details::createFunctionWrapper(nautilusFunctionInt8)},
	    {"nautilusFunctionUInt8", details::createFunctionWrapper(nautilusFunctionUInt8)},
	    {"nautilusFunctionInt16", details::createFunctionWrapper(nautilusFunctionInt16)},
	    {"nautilusFunctionUInt16", details::createFunctionWrapper(nautilusFunctionUInt16)},
	    {"nautilusFunctionUInt32", details::createFunctionWrapper(nautilusFunctionUInt32)},
	    {"nautilusFunctionInt64", details::createFunctionWrapper(nautilusFunctionInt64)},
	    {"nautilusFunctionUInt64", details::createFunctionWrapper(nautilusFunctionUInt64)},
	    {"nautilusFunctionFloat", details::createFunctionWrapper(nautilusFunctionFloat)},
	    {"nautilusFunctionDouble", details::createFunctionWrapper(nautilusFunctionDouble)},
	    {"nautilusFunctionBool", details::createFunctionWrapper(nautilusFunctionBool)},
	    {"nautilusFunctionPtr", details::createFunctionWrapper(nautilusFunctionPtr)},
	    {"nautilusFunctionPtrWrite", details::createFunctionWrapper(nautilusFunctionPtrWrite)},
	    {"nautilusFunctionEnum", details::createFunctionWrapper(nautilusFunctionEnum)},
	};
	runTraceTests("nautilus-function-call-tests", tests);
}
} // namespace nautilus::engine

// The tracing statistics (docs/plans/nautilus-0.4/10-observability.md §3, M2.0).
namespace nautilus::engine {

namespace {

val<int32_t*> pointerPlusZero(val<int32_t*> p) {
	return p + 0;
}

/// The statistics of tracing @p function with the direct NIR tracer or the 0.3 tracer.
tracing::TracingStatistics statisticsOf(std::function<void()> function, bool direct) {
	common::Arena arena;
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", std::move(function));
	return direct ? tracing::nirtrace::NirTracer::Trace(functions, engine::Options {}, arena).statistics
	              : tracing::TraceContext::Trace(functions, engine::Options {}, arena)->statistics;
}

} // namespace

TEST_CASE("Tracing statistics: straight-line code is one pass", "[tracing][statistics]") {
	const bool direct = GENERATE(true, false);
	CAPTURE(direct);
	auto stats = statisticsOf(details::createFunctionWrapper(int8AddExpression), direct);
	CHECK(stats.iterations == 1);
	CHECK(stats.scopes == 1);
	CHECK(stats.maxScopeIterations == 1);
	CHECK(stats.replayedOperations == 0);
	CHECK(stats.pausedOperations == 0);
	CHECK(stats.snapshots > 0);
	CHECK(stats.operations > 0);
	CHECK(stats.rerunMs == 0);
	CHECK(stats.firstRunMs > 0);
}

TEST_CASE("Tracing statistics: independent branches are replayed", "[tracing][statistics]") {
	const bool direct = GENERATE(true, false);
	CAPTURE(direct);
	auto stats = statisticsOf(details::createFunctionWrapper(chainedIf10), direct);
	// Ten independent ifs need eleven passes of the 0.3 tracer: one per path, which replays what leads to it. The NIR
	// tracer goes on after a merge and takes the other side of all ten in its second pass.
	CHECK(stats.iterations == (direct ? 2 : 11));
	CHECK(stats.maxScopeIterations == (direct ? 2 : 11));
	CHECK(stats.replayedOperations > 0);
	CHECK(stats.rerunMs > 0);
	// the split covers the re-run time and no more
	CHECK(stats.rerunFollowMs + stats.rerunRecordMs + stats.rerunPausedMs <= stats.rerunMs * 1.001 + 1e-6);
	CHECK(stats.rerunFollowMs > 0);
}

TEST_CASE("The 0.3 tracer rejects the NIR tracer's hooks", "[tracing]") {
	common::Arena arena;
	auto attempt = [&](std::function<void()> hook) {
		std::list<compiler::CompilableFunction> functions;
		functions.emplace_back("execute", std::move(hook));
		return tracing::TraceContext::Trace(functions, engine::Options {}, arena);
	};
	CHECK_THROWS_AS(attempt([] { tracing::traceExtOp(256, 0, {}); }), NotImplementedException);
	CHECK_THROWS_AS(attempt([] { tracing::traceData({}, 1); }), NotImplementedException);
	CHECK_THROWS_AS(attempt([] { tracing::traceBinding("state", 8, 8); }), NotImplementedException);
}

TEST_CASE("Tracing statistics: copies by kind", "[tracing][statistics]") {
	const bool direct = GENERATE(true, false);
	CAPTURE(direct);
	auto assignments = statisticsOf(details::createFunctionWrapper(assignAdd), direct);
	CHECK(assignments.copiesAssign > 0);
	auto pointers = statisticsOf(details::createFunctionWrapper(pointerPlusZero), direct);
	CHECK(pointers.copiesExplicit == 1);
	CHECK(pointers.copiesConstruct == 0);
	CHECK(pointers.copies() == pointers.copiesExplicit + pointers.copiesConstruct);
}

} // namespace nautilus::engine

// The conversion against the native result: the trace of a function becomes pre-SSA NIR, the conversion makes SSA NIR,
// and the reference evaluator runs it on sample inputs; the function itself, run natively, is the oracle.
namespace nautilus::engine {

namespace {

template <class T>
uint64_t rawBitsOf(T v) {
	if constexpr (std::is_same_v<T, bool>) {
		return v ? 1 : 0;
	} else if constexpr (std::is_same_v<T, float> || std::is_same_v<T, double>) {
		return nir::test::Evaluator::bitsOf(v);
	} else if constexpr (std::is_pointer_v<T>) {
		return reinterpret_cast<uintptr_t>(v);
	} else {
		return static_cast<uint64_t>(static_cast<std::make_unsigned_t<T>>(v));
	}
}

template <class R, class... A>
void checkConversion(const std::string& name, val<R> (*fn)(val<A>...), const std::vector<std::tuple<A...>>& inputs) {
	// both front ends: the direct NIR tracer (the default pipeline) and the 0.3 trace mapped to NIR
	for (const bool direct : {true, false}) {
		DYNAMIC_SECTION(name << (direct ? " (NIR tracer)" : " (0.3 tracer)")) {
			common::Arena arena;
			const auto wrapper = details::createFunctionWrapper(fn);
			nir::Module preSSA;
			if (direct) {
				preSSA = traceDirect(wrapper, arena);
			} else {
				std::list<compiler::CompilableFunction> functions;
				functions.emplace_back("execute", wrapper);
				preSSA =
				    tracing::nirtrace::toPreSSA(*tracing::TraceContext::Trace(functions, engine::Options {}, arena));
			}
			auto ssa = conversion::convert(preSSA);
			REQUIRE(invalidNir(ssa) == "");

			engine::Options nativeOptions;
			nativeOptions.setOption("engine.compilation", false);
			NautilusEngine nativeEngine(nativeOptions);
			auto native = nativeEngine.registerFunction(fn);

			nir::test::Evaluator evaluator(ssa);
			for (const auto& input : inputs) {
				std::array<uint64_t, sizeof...(A)> args =
				    std::apply([](auto... v) { return std::array<uint64_t, sizeof...(A)> {rawBitsOf(v)...}; }, input);
				uint64_t got = evaluator.call("execute", args);
				R expected = std::apply([&](auto... v) { return native(v...); }, input);
				CAPTURE(name, args);
				CHECK(got == rawBitsOf(expected));
			}
		}
	}
}

const std::vector<std::tuple<int32_t>> ints1 {{-7}, {0}, {1}, {2}, {5}, {10}, {42}, {100}};
const std::vector<std::tuple<int32_t>> smallInts {{0}, {1}, {2}, {3}, {7}, {10}};
// functions that never finish or divide by zero on 0 (collatz(0) loops; shortCircuitEvaluation evaluates both sides)
const std::vector<std::tuple<int32_t>> positiveInts {{1}, {2}, {3}, {7}, {10}, {42}};
const std::vector<std::tuple<int32_t, int32_t>> ints2 {{0, 0}, {1, 2}, {5, 3}, {10, 10}, {-4, 9}, {42, 7}, {100, 1}};

} // namespace

TEST_CASE("The SSA NIR of a traced function computes what the function computes", "[tracing][conversion]") {
	nautilus::log::options::setLogAddresses(false);
	checkConversion("assignment1", assignment1, ints1);
	checkConversion("assignment2", assignment2, ints1);
	checkConversion("assignment3", assignment3, ints1);
	checkConversion("assignment4", assignment4, ints1);
	checkConversion("assignment5", assignment5, ints1);
	checkConversion("int8AddExpression", int8AddExpression,
	                std::vector<std::tuple<int8_t>> {{-128}, {-1}, {0}, {1}, {125}, {127}});
	checkConversion("int16AddExpression", int16AddExpression,
	                std::vector<std::tuple<int16_t>> {{-32768}, {-1}, {0}, {32767}});
	checkConversion("int32AddExpression", int32AddExpression, ints1);
	checkConversion("int64AddExpression", int64AddExpression,
	                std::vector<std::tuple<int64_t>> {{-1}, {0}, {1ll << 40}, {INT64_MAX - 3}});
	checkConversion("floatAddExpression", floatAddExpression,
	                std::vector<std::tuple<float>> {{-1.5f}, {0.0f}, {2.25f}, {1e10f}});
	checkConversion("doubleAddExpression", doubleAddExpression,
	                std::vector<std::tuple<double>> {{-1.5}, {0.0}, {2.25}, {1e300}});
	checkConversion("ifThenCondition", ifThenCondition, ints1);
	checkConversion("ifThenElseCondition", ifThenElseCondition, ints1);
	checkConversion("nestedIfThenElseCondition", nestedIfThenElseCondition, ints2);
	checkConversion("nestedIfNoElseCondition", nestedIfNoElseCondition, ints2);
	checkConversion("orCondition", orCondition, ints1);
	checkConversion("andCondition", andCondition, ints2);
	checkConversion("andFunction", andFunction, ints1);
	checkConversion("nestedIf", nestedIf, ints1);
	checkConversion("ifElseIfElse", ifElseIfElse, ints1);
	checkConversion("logicalAnd", logicalAnd, ints1);
	checkConversion("logicalOr", logicalOr, ints1);
	checkConversion("ifNotEqual", ifNotEqual, ints1);
	checkConversion("multipleConditions", multipleConditions, ints1);
	checkConversion("ifElseIfOnly", ifElseIfOnly, ints1);
	checkConversion("compoundAssignment", compoundAssignment, ints1);
	checkConversion("multipleElse", multipleElse, ints1);
	checkConversion("ifWithTernary", ifWithTernary, ints1);
	checkConversion("complexLogicalExpressions", complexLogicalExpressions, ints1);
	checkConversion("shortCircuitEvaluation", shortCircuitEvaluation, positiveInts);
	checkConversion("compoundStatements", compoundStatements, ints1);
	checkConversion("varyingComplexity", varyingComplexity, ints1);
	checkConversion("logicalXOR", logicalXOR, ints1);
	checkConversion("nestedIfElseDifferentLevels", nestedIfElseDifferentLevels, ints1);
	checkConversion("forBreak", forBreak, smallInts);
	checkConversion("whileBreak", whileBreak, smallInts);
	checkConversion("whileContinue", whileContinue, smallInts);
	checkConversion("ifInsideLoop", ifInsideLoop, smallInts);
	checkConversion("sumLoop", sumLoop, smallInts);
	checkConversion("nestedSumLoop", nestedSumLoop, smallInts);
	checkConversion("sumOfNumbers", sumOfNumbers, smallInts);
	checkConversion("factorial", factorial, smallInts);
	checkConversion("reverseNumber", reverseNumber, ints1);
	checkConversion("fibonacci", fibonacci, smallInts);
	checkConversion("gcd", gcd, std::vector<std::tuple<int32_t, int32_t>> {{12, 18}, {7, 13}, {100, 75}, {9, 3}});
	checkConversion("decimalToBinary", decimalToBinary, smallInts);
	checkConversion("isPrime", isPrime, std::vector<std::tuple<int32_t>> {{1}, {2}, {7}, {9}, {13}, {25}});
	checkConversion("collatz", collatz, positiveInts);
	checkConversion("digitSum", digitSum, ints1);
	checkConversion("sumOfSquares", sumOfSquares, smallInts);
	checkConversion("countDigits", countDigits, ints1);
	checkConversion("boolNot", boolNot, std::vector<std::tuple<bool>> {{false}, {true}});
	checkConversion("boolAnd", boolAnd,
	                std::vector<std::tuple<bool, bool>> {{false, false}, {true, false}, {true, true}});
	checkConversion("boolOr", boolOr,
	                std::vector<std::tuple<bool, bool>> {{false, false}, {true, false}, {false, true}});
	checkConversion("boolIfElse", boolIfElse,
	                std::vector<std::tuple<bool, bool>> {{false, false}, {true, false}, {true, true}});
	checkConversion("selectInt32True", selectInt32True,
	                std::vector<std::tuple<bool, int32_t, int32_t>> {{true, 1, 2}, {false, 1, 2}});
	checkConversion("selectBasedOnComparison", selectBasedOnComparison, ints2);
	checkConversion("nestedSelect", nestedSelect, ints1);
	checkConversion("selectInLoop", selectInLoop, smallInts);
	checkConversion("implicitCast_i8_i64", implicitCastExpression<int8_t, int64_t>,
	                std::vector<std::tuple<int8_t>> {{-128}, {-1}, {0}, {127}});
	checkConversion("staticCast_ui8_i32", staticCastExpression<uint8_t, int32_t>,
	                std::vector<std::tuple<uint8_t>> {{0}, {1}, {200}, {255}});
	checkConversion("staticCast_i32_ui8", staticCastExpression<int32_t, uint8_t>, ints1);
	checkConversion("staticCast_i32_f64", staticCastExpression<int32_t, double>, ints1);
	// out-of-range values are left out: C++ leaves them undefined, NIR saturates them (D11)
	checkConversion("staticCast_f64_i32", staticCastExpression<double, int32_t>,
	                std::vector<std::tuple<double>> {{-1.9}, {0.0}, {3.99}});
	checkConversion("staticCast_f32_f64", staticCastExpression<float, double>,
	                std::vector<std::tuple<float>> {{-1.5f}, {0.25f}});
	checkConversion("staticCast_i64_bool", staticCastExpression<int64_t, bool>,
	                std::vector<std::tuple<int64_t>> {{0}, {1}, {-5}});
}

} // namespace nautilus::engine
