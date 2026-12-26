#include "ExecutionTest.hpp"
#include <atomic>
#include <bit>
#include <catch2/catch_test_macros.hpp>
#include <cstdint>
#include <functional>
#include <list>
#include <nautilus/CompilableFunction.hpp>
#include <nautilus/Engine.hpp>
#include <nautilus/common/ExceptionTransport.hpp>
#include <nautilus/compiler/DumpHandler.hpp>
#include <nautilus/compiler/backends/CompilationBackend.hpp>
#include <nautilus/compiler/ir/IRGraph.hpp>
#include <nautilus/compiler/ir/blocks/BasicBlock.hpp>
#include <nautilus/compiler/ir/operations/FunctionOperation.hpp>
#include <nautilus/compiler/ir/operations/IndirectCallOperation.hpp>
#include <nautilus/compiler/ir/passes/ExceptionRegionPreparationPass.hpp>
#include <nautilus/compiler/ir/passes/IRPassManager.hpp>
#include <nautilus/conversion/Conversion.hpp>
#include <nautilus/function.hpp>
#include <nautilus/nautilus_function.hpp>
#include <nautilus/nir/Printer.hpp>
#include <nautilus/nir/Verifier.hpp>
#include <nautilus/region.hpp>
#include <nautilus/tracing/TraceContext.hpp>
#include <nautilus/tracing/TracingUtil.hpp>
#include <nautilus/tracing/nir/NirTracer.hpp>
#include <nautilus/tracing/phases/TraceToIRConversionPhase.hpp>
#include <nautilus/val_std.hpp>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace nautilus { namespace {

// Every test in this file exercises the exception-handling trace/IR path,
// which is only compiled when tracing is enabled. Guard the whole file body so
// a TRACING=OFF build does not link against tracing symbols it lacks.
#ifdef ENABLE_TRACING

thread_local uint32_t destructorCalls = 0;
thread_local int32_t destructorValues[4] = {};

struct ExceptionResult {
	int32_t value = 0;
	~ExceptionResult() noexcept {
		destructorValues[destructorCalls++] = value;
	}
};

void writeResult(ExceptionResult* result, int32_t value) noexcept {
	result->value = value;
}

void throwWhileWriting(ExceptionResult*, int32_t) {
	throw std::runtime_error("invoke failed");
}

void throwWithoutStruct() {
	throw std::runtime_error("invoke failed without cleanup");
}

#ifdef ENABLE_MLIR_BACKEND
val<int32_t> invokeNoexceptWithStruct() {
	val<ExceptionResult> result;
	invoke(writeResult, &result, val<int32_t> {42});
	return result.get(&ExceptionResult::value);
}
#endif // ENABLE_MLIR_BACKEND

val<int32_t> invokeThrowingWithStruct() {
	val<ExceptionResult> result;
	invoke(throwWhileWriting, &result, val<int32_t> {42});
	return result.get(&ExceptionResult::value);
}

val<int32_t> invokeThrowingWithTwoStructs() {
	val<ExceptionResult> first;
	invoke(writeResult, &first, val<int32_t> {1});
	val<ExceptionResult> second;
	invoke(writeResult, &second, val<int32_t> {2});
	invoke(throwWhileWriting, &second, val<int32_t> {42});
	return 0;
}

val<int32_t> invokeThrowingWithoutStruct() {
	invoke(throwWithoutStruct);
	return 42;
}

void throwIfTrue(int32_t flag) {
	if (flag != 0) {
		throw std::runtime_error("conditional throw");
	}
}

// Conditionally throws, so the same registered function object can be called
// twice -- once throwing, once not -- to check the executable is reusable
// after an exception. `result` is cleaned up on both paths: the exceptional
// one via the landing pad, the normal one via the traced destructor call at
// its natural scope exit.
val<int32_t> invokeMaybeThrowingWithStruct(val<int32_t> shouldThrow) {
	val<ExceptionResult> result;
	invoke(writeResult, &result, val<int32_t> {7});
	invoke(throwIfTrue, shouldThrow);
	return result.get(&ExceptionResult::value);
}

// A throwing invoke inside a loop while a val<Struct> declared before the loop
// is live (#477). Inside the loop the struct's address reaches the call as a
// loop-carried block argument whose only consumer is the call's destructor
// list; the IR passes must keep that operand pointing at a live value.
val<int32_t> invokeThrowingInLoopWithOuterStruct(val<int32_t> iterations) {
	val<ExceptionResult> result;
	invoke(writeResult, &result, val<int32_t> {5});
	for (val<int32_t> i = 0; i < iterations; i = i + 1) {
		invoke(throwIfTrue, val<int32_t>(i == 3));
	}
	return result.get(&ExceptionResult::value);
}

// Move-constructs a val<Struct> while a sibling val<Struct> is already live,
// then throws. Regression coverage for the move constructor's destructor
// bookkeeping: val<T>'s move ctor must not remove-then-re-append the moved
// value's landing-pad registration (same address, same destructor, so the
// existing registration from the original -- pre-move -- construction already
// covers it), or the destructor of the moved-into object would run out of
// its correct reverse-construction-order position relative to a sibling
// that's still alive. `first` moves into `movedInto` while `second` stays
// where it was constructed; the throw must still run `second` before the
// moved value, matching the order they were originally constructed in.
val<int32_t> invokeThrowingAfterMove() {
	val<ExceptionResult> first;
	invoke(writeResult, &first, val<int32_t> {1});
	val<ExceptionResult> second;
	invoke(writeResult, &second, val<int32_t> {2});
	val<ExceptionResult> movedInto = std::move(first);
	invoke(throwWhileWriting, &movedInto, val<int32_t> {99});
	return 0;
}

// Move-assigns a val<Struct> and lets the destination leave scope normally
// before a later throw (#484). Move assignment stores into the destination's
// existing pointer slot, so the cleanup registered for `source` must be handed
// over to `destination`; otherwise it outlives `destination`'s normal
// destruction and the throw destructs the moved value a second time.
val<int32_t> invokeThrowingAfterMoveAssignedScope() {
	{
		val<ExceptionResult> destination;
		invoke(writeResult, &destination, val<int32_t> {1});
		val<ExceptionResult> source;
		invoke(writeResult, &source, val<int32_t> {2});
		destination = std::move(source);
	}
	invoke(throwWithoutStruct);
	return 0;
}

// Move-assigns a val<Struct> while a sibling constructed after the source is
// still live, then throws. The handed-over cleanup must keep the source's
// original position: `sibling` is destroyed before the moved value.
val<int32_t> invokeThrowingAfterMoveAssign() {
	val<ExceptionResult> destination;
	invoke(writeResult, &destination, val<int32_t> {1});
	val<ExceptionResult> source;
	invoke(writeResult, &source, val<int32_t> {2});
	val<ExceptionResult> sibling;
	invoke(writeResult, &sibling, val<int32_t> {3});
	destination = std::move(source);
	invoke(throwWhileWriting, &destination, val<int32_t> {99});
	return 0;
}

// ---------------------------------------------------------------------------
// Nested Nautilus function calls: the caller's live val<Struct> destructors
// must be carried across the nested-call boundary so they run if the nested
// function throws.
// ---------------------------------------------------------------------------
thread_local int nestedDtorCalls = 0;

struct NestedCleanup {
	int v = 0;
	~NestedCleanup() noexcept {
		nestedDtorCalls++;
	}
};

void nestedWriteResult(NestedCleanup* result, int32_t value) noexcept {
	result->v = value;
}

void nestedThrowRuntime() {
	throw std::runtime_error("nested");
}

val<int32_t> nestedInner() {
	invoke(nestedThrowRuntime);
	return 0;
}
static auto nestedInnerFn = NautilusFunction {"nestedInner", nestedInner};

val<int32_t> nestedOuter(val<int32_t> outer_arg) {
	val<NestedCleanup> outer;
	invoke(nestedWriteResult, &outer, val<int32_t> {1});
	nestedInnerFn();
	return outer_arg;
}

val<int64_t> nestedNoexceptInner(val<int64_t> x) noexcept {
	return x + 1;
}
static auto nestedNoexceptInnerFn = NautilusFunction {"nestedNoexceptInner", nestedNoexceptInner};

val<int32_t> nestedNoexceptOuter(val<int32_t> outer_arg) {
	val<NestedCleanup> outer;
	invoke(nestedWriteResult, &outer, val<int32_t> {1});
	[[maybe_unused]] auto r = nestedNoexceptInnerFn(val<int64_t> {outer_arg});
	return outer_arg;
}

// Three-level chain from #481: `landingPadMiddle` owns a landing pad (a live
// struct plus its own throwing invoke) and calls a fully noexcept function.
// `landingPadOuter` has nothing to clean up, so it reaches `landingPadMiddle`
// through a plain call, and the MLIR inliner moves the middle function's
// landing pad into it -- the personality attribute has to follow.
val<int32_t> landingPadInner() noexcept {
	val<NestedCleanup> value;
	invoke(nestedWriteResult, &value, val<int32_t> {3});
	return value.get(&NestedCleanup::v);
}
static auto landingPadInnerFn = NautilusFunction {"landingPadInner", landingPadInner};

void nestedThrowWhileWriting(NestedCleanup* result, int32_t value) {
	result->v = value;
	throw std::runtime_error("nested landing pad");
}

val<int32_t> landingPadMiddle() {
	val<NestedCleanup> value;
	const auto innerResult = landingPadInnerFn();
	invoke(nestedThrowWhileWriting, &value, val<int32_t> {2});
	return innerResult;
}
static auto landingPadMiddleFn = NautilusFunction {"landingPadMiddle", landingPadMiddle};

val<int32_t> landingPadOuter() {
	return landingPadMiddleFn();
}

// Four-level chain A -> B -> C -> D of nested Nautilus functions in which D
// always throws. Bit `level` of `CleanupMask` gives that level a live struct
// across its call into the next level (or, for D, across its throwing
// invoke), so that level -- and only that level -- needs a landing pad.
// Calls from a level without cleanup lower to plain calls, so the MLIR
// inliner can merge landing pads from deeper levels into it.
template <uint32_t CleanupMask, int Level>
val<int32_t> cleanupChainLevel();

template <uint32_t CleanupMask, int Level>
inline auto cleanupChainFn = NautilusFunction {
    "cleanupChain" + std::to_string(CleanupMask) + "_" + std::to_string(Level), cleanupChainLevel<CleanupMask, Level>};

template <uint32_t CleanupMask, int Level>
val<int32_t> cleanupChainLevel() {
	constexpr bool hasCleanup = (CleanupMask & (1u << Level)) != 0;
	if constexpr (Level == 3) {
		if constexpr (hasCleanup) {
			val<NestedCleanup> value;
			invoke(nestedThrowWhileWriting, &value, val<int32_t> {Level});
		} else {
			invoke(nestedThrowRuntime);
		}
		return 0;
	} else if constexpr (hasCleanup) {
		val<NestedCleanup> value;
		invoke(nestedWriteResult, &value, val<int32_t> {Level});
		return cleanupChainFn<CleanupMask, Level + 1>();
	} else {
		return cleanupChainFn<CleanupMask, Level + 1>();
	}
}

// ---------------------------------------------------------------------------
// Control flow around throwing calls and live structs. Destructions are
// recorded in order so a test can check both how many ran and which ones.
// ---------------------------------------------------------------------------
constexpr int MAX_RECORDED_DESTRUCTIONS = 64;
thread_local int scopeDtorCalls = 0;
thread_local int32_t scopeDtorValues[MAX_RECORDED_DESTRUCTIONS] = {};

struct ScopeCleanup {
	int32_t value = 0;
	~ScopeCleanup() noexcept {
		if (scopeDtorCalls < MAX_RECORDED_DESTRUCTIONS) {
			scopeDtorValues[scopeDtorCalls] = value;
		}
		scopeDtorCalls++;
	}
};

struct CustomError {
	int32_t code;
};

void scopeWrite(ScopeCleanup* cleanup, int32_t value) noexcept {
	cleanup->value = value;
}

void scopeThrowIf(int32_t flag) {
	if (flag != 0) {
		throw std::runtime_error("scope throw");
	}
}

void throwCustomError(int32_t code) {
	throw CustomError {code};
}

void throwInt(int32_t code) {
	throw code;
}

int32_t returnOrThrow(int32_t flag) {
	if (flag != 0) {
		throw std::runtime_error("return or throw");
	}
	return 10;
}

// Two throwing call sites with different live sets: `a` alone at the first,
// `b` and `a` at the second.
val<int32_t> twoThrowSites(val<int32_t> which) {
	val<ScopeCleanup> a;
	invoke(scopeWrite, &a, val<int32_t> {1});
	invoke(scopeThrowIf, val<int32_t>(which == 1));
	val<ScopeCleanup> b;
	invoke(scopeWrite, &b, val<int32_t> {2});
	invoke(scopeThrowIf, val<int32_t>(which == 2));
	return 0;
}

// A struct declared inside the loop body: earlier iterations destroy theirs
// normally, the throwing iteration through the landing pad.
val<int32_t> structInLoopBody(val<int32_t> iterations, val<int32_t> throwAt) {
	for (val<int32_t> i = 0; i < iterations; i = i + 1) {
		val<ScopeCleanup> value;
		invoke(scopeWrite, &value, i);
		invoke(scopeThrowIf, val<int32_t>(i == throwAt));
	}
	return iterations;
}

// The struct is already destroyed when the call throws, so the landing pad
// must not destroy it a second time.
val<int32_t> structOutOfScopeBeforeThrow() {
	{
		val<ScopeCleanup> value;
		invoke(scopeWrite, &value, val<int32_t> {1});
	}
	invoke(scopeThrowIf, val<int32_t> {1});
	return 0;
}

// The struct is live on one branch only.
val<int32_t> structOnOneBranch(val<int32_t> withStruct) {
	if (withStruct == 1) {
		val<ScopeCleanup> value;
		invoke(scopeWrite, &value, val<int32_t> {1});
		invoke(scopeThrowIf, val<int32_t> {1});
	} else {
		invoke(scopeThrowIf, val<int32_t> {1});
	}
	return 0;
}

// A potentially-throwing call whose result is used while a struct is live.
val<int32_t> throwingCallWithResult(val<int32_t> shouldThrow) {
	val<ScopeCleanup> value;
	invoke(scopeWrite, &value, val<int32_t> {1});
	auto result = invoke(returnOrThrow, shouldThrow);
	return result + 1;
}

val<int32_t> throwCustomErrorWithStruct(val<int32_t> code) {
	val<ScopeCleanup> value;
	invoke(scopeWrite, &value, val<int32_t> {1});
	invoke(throwCustomError, code);
	return 0;
}

val<int32_t> throwIntWithoutStruct(val<int32_t> code) {
	invoke(throwInt, code);
	return 0;
}

// Nested callee with a live struct of its own, throwing once `x` exceeds 5.
val<int32_t> throwingCallee(val<int32_t> x) {
	val<ScopeCleanup> value;
	invoke(scopeWrite, &value, x);
	invoke(scopeThrowIf, val<int32_t>(x > 5));
	return x;
}
static auto throwingCalleeFn = NautilusFunction {"throwingCallee", throwingCallee};

// Calls the throwing callee in a loop while a struct declared before the loop
// is live.
val<int32_t> nestedCallInLoop(val<int32_t> iterations) {
	val<ScopeCleanup> outer;
	invoke(scopeWrite, &outer, val<int32_t> {100});
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < iterations; i = i + 1) {
		sum = sum + throwingCalleeFn(i);
	}
	return sum;
}

// Calls the throwing callee in a loop while a struct declared in the loop
// body is live.
val<int32_t> nestedCallInLoopWithBodyStruct(val<int32_t> iterations) {
	val<int32_t> sum = 0;
	for (val<int32_t> i = 0; i < iterations; i = i + 1) {
		val<ScopeCleanup> value;
		invoke(scopeWrite, &value, i + 200);
		sum = sum + throwingCalleeFn(i);
	}
	return sum;
}

engine::NautilusEngine makeInterpreterEngine() {
	engine::Options options;
	options.setOption("engine.Compilation", false);
	return engine::NautilusEngine {options};
}

// These engines mirror the backends they target, which are only built when
// both their backend option and ENABLE_TRACING are on. Guard them identically
// so a TRACING=OFF / backend-off build doesn't trip -Werror=unused-function.
#ifdef ENABLE_MLIR_BACKEND
engine::NautilusEngine makeMlirEngine() {
	engine::Options options;
	options.setOption("engine.Compilation", true);
	options.setOption("engine.backend", std::string("mlir"));
	options.setOption("engine.compilationStrategy", std::string("legacy"));
	options.setOption("mlir.enableMultithreading", false);
	return engine::NautilusEngine {options};
}
#endif // ENABLE_MLIR_BACKEND

#ifdef ENABLE_C_BACKEND
engine::NautilusEngine makeCppEngine() {
	engine::Options options;
	options.setOption("engine.Compilation", true);
	options.setOption("engine.backend", std::string("cpp"));
	options.setOption("engine.compilationStrategy", std::string("legacy"));
	return engine::NautilusEngine {options};
}
#endif // ENABLE_C_BACKEND

#ifdef ENABLE_TBC_BACKEND
engine::NautilusEngine makeTbcEngine() {
	engine::Options options;
	options.setOption("engine.Compilation", true);
	options.setOption("engine.backend", std::string("tbc"));
	options.setOption("tbc.mode", std::string("interp"));
	options.setOption("engine.compilationStrategy", std::string("legacy"));
	return engine::NautilusEngine {options};
}

#ifdef ENABLE_TBC_JIT
// tbc's copy-and-patch JIT. Stitched code carries no unwind info, so it routes
// exceptions through VMContext::pendingException and the entry shim rethrows --
// a different mechanism from the interpreter's, and therefore worth its own
// peer here rather than trusting the interpreter's result to cover it.
engine::NautilusEngine makeTbcJitEngine() {
	engine::Options options;
	options.setOption("engine.Compilation", true);
	options.setOption("engine.backend", std::string("tbc"));
	options.setOption("tbc.mode", std::string("jit"));
	options.setOption("engine.compilationStrategy", std::string("legacy"));
	return engine::NautilusEngine {options};
}
#endif // ENABLE_TBC_JIT
#endif // ENABLE_TBC_BACKEND

#if defined(ENABLE_ASMJIT_BACKEND)
engine::NautilusEngine makeAsmJitEngine() {
	engine::Options options;
	options.setOption("engine.Compilation", true);
	options.setOption("engine.backend", std::string("asmjit"));
	options.setOption("engine.compilationStrategy", std::string("legacy"));
	return engine::NautilusEngine {options};
}
#endif // ENABLE_ASMJIT_BACKEND

// ---------------------------------------------------------------------------
// Cross-backend execution tests (spec §9.5)
// ---------------------------------------------------------------------------

struct BackendSpec {
	/// Section name. May be a pseudo-backend such as "tbc-jit", which is a
	/// backend plus an option rather than a registry entry.
	std::string name;
	engine::NautilusEngine (*makeEngine)();
	/// CompilationBackendRegistry key, for the tests that drive a backend
	/// directly instead of going through an engine. Differs from `name` for
	/// pseudo-backends.
	std::string registryName;
	/// Options those same tests must pass to compile() to select the mode
	/// `name` stands for (empty for a plain backend).
	void (*compileOptions)(engine::Options&) = nullptr;
};

std::vector<BackendSpec> exceptionBackends() {
	std::vector<BackendSpec> backends;
#ifdef ENABLE_MLIR_BACKEND
	backends.push_back({"mlir", makeMlirEngine, "mlir"});
#endif
#ifdef ENABLE_C_BACKEND
	backends.push_back({"cpp", makeCppEngine, "cpp"});
#endif
#ifdef ENABLE_TBC_BACKEND
	backends.push_back(
	    {"tbc", makeTbcEngine, "tbc", [](engine::Options& o) { o.setOption("tbc.mode", std::string("interp")); }});
#ifdef ENABLE_TBC_JIT
	// Gated on runtime availability the same way testing::availableBackends is:
	// tbc.mode=jit is strict and throws where stitched code cannot run.
	if (compiler::tbc::jit::jitRuntimeAvailable()) {
		backends.push_back({"tbc-jit", makeTbcJitEngine, "tbc",
		                    [](engine::Options& o) { o.setOption("tbc.mode", std::string("jit")); }});
	}
#endif
#endif
#if defined(ENABLE_ASMJIT_BACKEND)
	backends.push_back({"asmjit", makeAsmJitEngine, "asmjit"});
#endif
	return backends;
}

TEST_CASE("invokes unwind live val<Struct> destructors across backends") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(invokeThrowingWithStruct);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 1);
		}
	}
}

TEST_CASE("invokes in a loop unwind a struct declared before the loop across backends") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			engine::Options options;
			options.setOption("engine.Compilation", true);
			options.setOption("engine.backend", backend.registryName);
			options.setOption("engine.compilationStrategy", std::string("legacy"));
			options.setOption("ir.verifyAfterEachPass", true);
			options.setOption("ir.failOnVerifyError", true);
			if (backend.compileOptions != nullptr) {
				backend.compileOptions(options);
			}
			engine::NautilusEngine engine {options};
			auto function = engine.registerFunction(invokeThrowingInLoopWithOuterStruct);

			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(10), std::runtime_error);
			REQUIRE(destructorCalls == 1);
			REQUIRE(destructorValues[0] == 5);

			destructorCalls = 0;
			REQUIRE(function(2) == 5);
			REQUIRE(destructorCalls == 1);
		}
	}
}

#ifdef ENABLE_MLIR_BACKEND
TEST_CASE("noexcept MLIR invokes retain the direct call path") {
	auto engine = makeMlirEngine();
	auto function = engine.registerFunction(invokeNoexceptWithStruct);
	destructorCalls = 0;
	REQUIRE(function() == 42);
	REQUIRE(destructorCalls == 1);
}
#endif // ENABLE_MLIR_BACKEND

TEST_CASE("exceptional cleanups run in reverse construction order across backends") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(invokeThrowingWithTwoStructs);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 2);
			REQUIRE(destructorValues[0] == 2);
			REQUIRE(destructorValues[1] == 1);
		}
	}
}

// No generated code is involved: this fails if an object of the library brings its own typeinfo of std::exception
// (see the -fno-exceptions of the files built without RTTI in backends/mlir/CMakeLists.txt).
TEST_CASE("the library does not replace the typeinfo of the standard exceptions") {
	std::string caught;
	try {
		throw std::runtime_error("host");
	} catch (const std::exception& e) {
		caught = e.what();
	} catch (...) {
		caught = "not a std::exception";
	}
	REQUIRE(caught == "host");
}

TEST_CASE("interpreter invokes use native C++ exception unwinding") {
	auto engine = makeInterpreterEngine();
	auto function = engine.registerFunction(invokeThrowingWithStruct);
	destructorCalls = 0;
	REQUIRE_THROWS_AS(function(), std::runtime_error);
	REQUIRE(destructorCalls == 1);
}

TEST_CASE("throwing invokes without live structs retain exception handling") {
	common::Arena arena;
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", [] { (void) invokeThrowingWithoutStruct(); });
	auto module = tracing::TraceContext::Trace(functions, engine::Options {}, arena);
	auto* trace = module->getFunction("execute");

	auto exceptionCalls = size_t {0};
	for (const auto* block : trace->getBlocks()) {
		for (const auto* operation : block->operations) {
			if (operation->op == tracing::Op::CALL_WITH_EXCEPTION_HANDLING) {
				const auto* call = std::get<tracing::FunctionCall*>(operation->input[0]);
				REQUIRE(call->destructors.empty());
				++exceptionCalls;
			}
		}
	}
	REQUIRE(exceptionCalls == 1);

#ifdef ENABLE_MLIR_BACKEND
	auto engine = makeMlirEngine();
	auto function = engine.registerFunction(invokeThrowingWithoutStruct);
	REQUIRE_THROWS_AS(function(), std::runtime_error);
#endif
}

TEST_CASE("indirect invokes carry live struct destructors through trace and IR") {
	common::Arena arena;
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", [] {
		val<ExceptionResult> result;
		auto& fnPtrRef =
		    tracing::traceConstant(Type::ptr, tracing::createConstLiteral(reinterpret_cast<void*>(&throwWhileWriting)));
		std::vector<tracing::TypedValueRef> arguments;
		tracing::traceIndirectCallWithExceptionHandling(
		    fnPtrRef, Type::v, arguments, {},
		    reinterpret_cast<void*>(&compiler::captureThrowingCall<void, ExceptionResult*, int32_t>));
	});
	auto module = tracing::TraceContext::Trace(functions, engine::Options {}, arena);
	auto* trace = module->getFunction("execute");

	auto indirectEhCalls = size_t {0};
	for (const auto* block : trace->getBlocks()) {
		for (const auto* operation : block->operations) {
			if (operation->op == tracing::Op::INDIRECT_CALL_WITH_EXCEPTION_HANDLING) {
				const auto* call = std::get<tracing::IndirectFunctionCall*>(operation->input[0]);
				REQUIRE(call->destructors.size() == 1);
				++indirectEhCalls;
			}
		}
	}
	REQUIRE(indirectEhCalls == 1);

	auto ir = tracing::TraceToIRConversionPhase().apply(std::move(module));
	auto irIndirectEhCalls = size_t {0};
	for (const auto* functionOperation : ir->getFunctionOperations()) {
		for (const auto* block : functionOperation->getBasicBlocks()) {
			for (const auto* operation : block->getOperations()) {
				if (const auto* indirect = compiler::ir::dyn_cast<compiler::ir::IndirectCallOperation>(operation)) {
					REQUIRE(indirect->requiresExceptionHandling());
					REQUIRE(indirect->getDestructors().size() == 1);
					++irIndirectEhCalls;
				}
			}
		}
	}
	REQUIRE(irIndirectEhCalls == 1);
}

// ---------------------------------------------------------------------------
// More cross-backend execution tests, using the exceptionBackends() helper
// defined above.
// ---------------------------------------------------------------------------

thread_local int32_t postInvokeCounter = 0;

void markPostInvoke() noexcept {
	++postInvokeCounter;
}

val<int32_t> invokeThrowingThenMark() {
	val<ExceptionResult> result;
	invoke(throwWhileWriting, &result, val<int32_t> {42});
	invoke(markPostInvoke);
	return 0;
}

val<int32_t> invokeVoidThrowing() {
	invoke(throwWithoutStruct);
	return 42;
}

TEST_CASE("no-struct throwing call propagates across backends") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(invokeThrowingWithoutStruct);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 0);
		}
	}
}

TEST_CASE("operations after a throwing call are not executed") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(invokeThrowingThenMark);
			postInvokeCounter = 0;
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 1);
			REQUIRE(postInvokeCounter == 0);
		}
	}
}

TEST_CASE("void-returning throw propagates across backends") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(invokeVoidThrowing);
			REQUIRE_THROWS_AS(function(), std::runtime_error);
		}
	}
}

// ---------------------------------------------------------------------------
// Indirect-call execution tests (deferred from Task 5)
// ---------------------------------------------------------------------------

/// A traced function that calls `throwWhileWriting` indirectly while a struct is live.
void indirectThrow() {
	{
		val<ExceptionResult> result;
		auto& fnPtrRef =
		    tracing::traceConstant(Type::ptr, tracing::createConstLiteral(reinterpret_cast<void*>(&throwWhileWriting)));
		std::vector<tracing::TypedValueRef> arguments;
		tracing::traceIndirectCallWithExceptionHandling(
		    fnPtrRef, Type::v, arguments, {},
		    reinterpret_cast<void*>(&compiler::captureThrowingCall<void, ExceptionResult*, int32_t>));
	}
	tracing::traceReturnOperation(Type::v, tracing::TypedValueRef {});
}

std::shared_ptr<compiler::ir::IRGraph> traceIndirectThrowIR() {
	common::Arena arena;
	std::list<compiler::CompilableFunction> functions;
	functions.emplace_back("execute", indirectThrow);
	auto module = tracing::TraceContext::Trace(functions, engine::Options {}, arena);
	auto ir = tracing::TraceToIRConversionPhase().apply(std::shared_ptr<tracing::TraceModule>(std::move(module)));
	engine::Options passOpts;
	compiler::ir::IRPassManager passManager(passOpts);
	passManager.addPass(std::make_unique<compiler::ir::ExceptionRegionPreparationPass>());
	passManager.run(*ir);
	return ir;
}

// The two trace-level tests above for the front end of the default pipeline. In pre-SSA NIR a call that may throw has
// the list of the live objects to destroy, in SSA NIR it unwinds to a landing pad that destroys them.
TEST_CASE("the NIR of a throwing call carries its cleanup") {
	const auto trace = [](std::function<void()> body) {
		common::Arena arena;
		std::list<compiler::CompilableFunction> functions;
		functions.emplace_back("execute", std::move(body));
		auto module = std::move(tracing::nirtrace::NirTracer::Trace(functions, engine::Options {}, arena).module);
		REQUIRE(nir::verify(module).empty());
		return module;
	};
	// the unwind entry of the only call of `module` that may throw
	const auto unwindOf = [](const nir::Module& module) {
		std::vector<uint32_t> entries;
		for (const auto& inst : module.insts) {
			if (inst.op == static_cast<uint16_t>(nir::Op::Call) ||
			    inst.op == static_cast<uint16_t>(nir::Op::CallIndirect)) {
				const auto entry = module.extra[inst.c + 1 + module.extra[inst.c]];
				if (entry != nir::NO_UNWIND) {
					entries.push_back(entry);
				}
			}
		}
		REQUIRE(entries.size() == 1);
		return entries.front();
	};
	const auto landingPads = [](const nir::Module& module) {
		size_t pads = 0;
		for (const auto& block : module.blocks) {
			pads += (block.flags & nir::BLOCK_LANDING_PAD) != 0 ? 1 : 0;
		}
		return pads;
	};

	SECTION("nothing to destroy") {
		const auto module = trace(engine::details::createFunctionWrapper(invokeThrowingWithoutStruct));
		INFO(nir::print(module));
		const auto cleanup = unwindOf(module);
		CHECK((cleanup == nir::NO_CLEANUP || module.extra[cleanup] == 0));
		const auto ssa = conversion::convert(module);
		REQUIRE(nir::verify(ssa).empty());
		CHECK(unwindOf(ssa) == nir::NO_CLEANUP);
		CHECK(landingPads(ssa) == 0);
	}
	SECTION("a live struct") {
		const auto module = trace(engine::details::createFunctionWrapper(invokeThrowingWithStruct));
		INFO(nir::print(module));
		CHECK(module.extra[unwindOf(module)] == 1);
		const auto ssa = conversion::convert(module);
		REQUIRE(nir::verify(ssa).empty());
		CHECK((ssa.blocks[unwindOf(ssa)].flags & nir::BLOCK_LANDING_PAD) != 0);
		CHECK(landingPads(ssa) == 1);
	}
	SECTION("an indirect call with a live struct") {
		const auto module = trace(indirectThrow);
		INFO(nir::print(module));
		CHECK(module.extra[unwindOf(module)] == 1);
		const auto ssa = conversion::convert(module);
		REQUIRE(nir::verify(ssa).empty());
		CHECK((ssa.blocks[unwindOf(ssa)].flags & nir::BLOCK_LANDING_PAD) != 0);
		CHECK(landingPads(ssa) == 1);
	}
}

TEST_CASE("indirect throwing invokes unwind destructors across backends") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto ir = traceIndirectThrowIR();
			auto* compilationBackend =
			    compiler::CompilationBackendRegistry::getInstance()->getBackend(backend.registryName);
			// DumpHandler stores Options by reference, so the options must
			// outlive the compile() call (no temporaries here).
			engine::Options dumpOptions;
			compiler::DumpHandler dumpHandler(dumpOptions, "indirect-throw-test");
			engine::Options compileOptions;
			if (backend.compileOptions != nullptr) {
				backend.compileOptions(compileOptions);
			}
			auto executable = compilationBackend->compile(ir, dumpHandler, compileOptions, nullptr);
			auto function = executable->getInvocableMember<void>("execute");
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 1);
		}
	}
}

// ---------------------------------------------------------------------------
// Nested Nautilus function calls must carry the caller's active destructors
// so that when the nested function throws, the caller's live val<Struct>
// destructors are run.
// ---------------------------------------------------------------------------
TEST_CASE("nested Nautilus throw cleans outer live struct") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(nestedOuter);
			nestedDtorCalls = 0;
			REQUIRE_THROWS_AS(function(7), std::runtime_error);
			REQUIRE(nestedDtorCalls == 1);
		}
	}
}

TEST_CASE("noexcept nested Nautilus call stays on the direct path") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(nestedNoexceptOuter);
			nestedDtorCalls = 0;
			REQUIRE(function(42) == 42);
			REQUIRE(nestedDtorCalls == 1);
		}
	}
}

TEST_CASE("inlined nested function keeps its landing pad valid") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(landingPadOuter);
			nestedDtorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			// The inner struct's normal scope exit plus the middle
			// struct's cleanup on unwind.
			REQUIRE(nestedDtorCalls == 2);
		}
	}
}

template <uint32_t CleanupMask>
void checkCleanupChain(engine::NautilusEngine& engine) {
	DYNAMIC_SECTION("cleanup mask " << CleanupMask) {
		auto function = engine.registerFunction(cleanupChainLevel<CleanupMask, 0>);
		nestedDtorCalls = 0;
		REQUIRE_THROWS_AS(function(), std::runtime_error);
		REQUIRE(nestedDtorCalls == std::popcount(CleanupMask));
	}
}

template <uint32_t... Masks>
void checkAllCleanupChains(engine::NautilusEngine& engine, std::integer_sequence<uint32_t, Masks...>) {
	(checkCleanupChain<Masks>(engine), ...);
}

TEST_CASE("four-level nested chain unwinds every combination of landing pads") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			checkAllCleanupChains(engine, std::make_integer_sequence<uint32_t, 16> {});
		}
	}
}

#ifdef ENABLE_MLIR_BACKEND
TEST_CASE("four-level nested chain unwinds without the MLIR inliner") {
	engine::Options options;
	options.setOption("engine.Compilation", true);
	options.setOption("engine.backend", std::string("mlir"));
	options.setOption("engine.compilationStrategy", std::string("legacy"));
	options.setOption("mlir.enableMultithreading", false);
	// debug=true is the switch that skips the MLIR inliner, keeping
	// every level its own llvm.func.
	options.setOption("debug", true);
	engine::NautilusEngine engine {options};
	checkAllCleanupChains(engine, std::make_integer_sequence<uint32_t, 16> {});
}
#endif

// ---------------------------------------------------------------------------
// val<Struct> move construction must not disturb landing-pad destructor
// order relative to still-live siblings (see invokeThrowingAfterMove above).
// ---------------------------------------------------------------------------
TEST_CASE("moving a live struct preserves reverse construction order") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(invokeThrowingAfterMove);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 2);
			// `second` was constructed after `first`/`movedInto`'s storage, so
			// it must be destroyed first; `movedInto` (== first's original
			// storage) destructs second, in its original construction-order slot.
			REQUIRE(destructorValues[0] == 2);
			REQUIRE(destructorValues[1] == 1);
		}
	}
}

// ---------------------------------------------------------------------------
// val<Struct> move assignment must hand the source's landing-pad cleanup over
// to the destination (#484), see invokeThrowingAfterMoveAssign* above.
// ---------------------------------------------------------------------------
TEST_CASE("move assignment does not leave a stale cleanup") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(invokeThrowingAfterMoveAssignedScope);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			// The assignment destroys destination's old value (1); the moved
			// value (2) is destroyed once at scope exit, not again by the throw.
			REQUIRE(destructorCalls == 2);
			REQUIRE(destructorValues[0] == 1);
			REQUIRE(destructorValues[1] == 2);
		}
	}
}

TEST_CASE("move assignment preserves reverse construction order") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(invokeThrowingAfterMoveAssign);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 3);
			REQUIRE(destructorValues[0] == 1);
			REQUIRE(destructorValues[1] == 3);
			REQUIRE(destructorValues[2] == 2);
		}
	}
}

// ---------------------------------------------------------------------------
// The same compiled/registered function must remain callable after one
// invocation throws: the pending exception must not leak into (or be
// mistaken for one belonging to) the next call. Regression coverage for
// Invocable::operator()'s ExceptionFrameScope -- each call pushes and pops
// its own frame, so a throw on call N cannot affect call N+1's frame.
// ---------------------------------------------------------------------------
TEST_CASE("an executable is reusable after a call throws") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(invokeMaybeThrowingWithStruct);

			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(1), std::runtime_error);
			REQUIRE(destructorCalls == 1);

			// Same function object, called again: must run normally, not
			// inherit or rethrow anything left over from the first call.
			destructorCalls = 0;
			REQUIRE(function(0) == 7);
			REQUIRE(destructorCalls == 1);

			// And a third call confirms the second call's frame was popped
			// cleanly too, not just the first's.
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(1), std::runtime_error);
			REQUIRE(destructorCalls == 1);
		}
	}
}

// ---------------------------------------------------------------------------
// Control flow, exception types and threads. Beyond the single-tier backends this covers the interpreter, the
// default tiered engine (no backend pinned, so tier 0 runs first and tier 1
// is promoted in the background), and MLIR with the optional IR passes on.
// ---------------------------------------------------------------------------
struct EngineConfig {
	std::string name;
	std::function<engine::NautilusEngine()> makeEngine;
};

std::vector<EngineConfig> engineConfigs() {
	std::vector<EngineConfig> configs;
	for (const auto& backend : exceptionBackends()) {
		configs.push_back({backend.name, backend.makeEngine});
	}
	configs.push_back({"interpreter", makeInterpreterEngine});
	configs.push_back({"tiered", [] {
		                   engine::Options options;
		                   options.setOption("engine.Compilation", true);
		                   return engine::NautilusEngine {options};
	                   }});
#ifdef ENABLE_MLIR_BACKEND
	configs.push_back({"mlir-optional-ir-passes", [] {
		                   engine::Options options;
		                   options.setOption("engine.Compilation", true);
		                   options.setOption("engine.backend", std::string("mlir"));
		                   options.setOption("mlir.enableMultithreading", false);
		                   options.setOption("ir.enableLocalCSE", true);
		                   options.setOption("ir.enableLICM", true);
		                   options.setOption("ir.enableStrengthReduction", true);
		                   options.setOption("ir.verifyAfterEachPass", true);
		                   options.setOption("ir.failOnVerifyError", true);
		                   return engine::NautilusEngine {options};
	                   }});
#endif
	return configs;
}

template <typename Body>
void forEachEngineConfig(Body&& body) {
	for (const auto& config : engineConfigs()) {
		DYNAMIC_SECTION(config.name) {
			auto engine = config.makeEngine();
			body(engine);
		}
	}
}

TEST_CASE("throw sites with different live structs clean up only their own") {
	forEachEngineConfig([](engine::NautilusEngine& engine) {
		auto function = engine.registerFunction(twoThrowSites);

		scopeDtorCalls = 0;
		REQUIRE_THROWS_AS(function(1), std::runtime_error);
		REQUIRE(scopeDtorCalls == 1);
		REQUIRE(scopeDtorValues[0] == 1);

		scopeDtorCalls = 0;
		REQUIRE_THROWS_AS(function(2), std::runtime_error);
		REQUIRE(scopeDtorCalls == 2);
		REQUIRE(scopeDtorValues[0] == 2);
		REQUIRE(scopeDtorValues[1] == 1);

		scopeDtorCalls = 0;
		REQUIRE(function(0) == 0);
		REQUIRE(scopeDtorCalls == 2);
	});
}

TEST_CASE("a struct declared in a loop body is cleaned up on the throwing iteration") {
	forEachEngineConfig([](engine::NautilusEngine& engine) {
		auto function = engine.registerFunction(structInLoopBody);

		scopeDtorCalls = 0;
		REQUIRE_THROWS_AS(function(10, 3), std::runtime_error);
		REQUIRE(scopeDtorCalls == 4);
		for (int32_t i = 0; i < 4; ++i) {
			REQUIRE(scopeDtorValues[i] == i);
		}

		scopeDtorCalls = 0;
		REQUIRE(function(5, -1) == 5);
		REQUIRE(scopeDtorCalls == 5);
	});
}

TEST_CASE("a struct that left scope before the throw is not destroyed twice") {
	forEachEngineConfig([](engine::NautilusEngine& engine) {
		auto function = engine.registerFunction(structOutOfScopeBeforeThrow);
		scopeDtorCalls = 0;
		REQUIRE_THROWS_AS(function(), std::runtime_error);
		REQUIRE(scopeDtorCalls == 1);
	});
}

TEST_CASE("a struct live on one branch is cleaned up only on that branch") {
	forEachEngineConfig([](engine::NautilusEngine& engine) {
		auto function = engine.registerFunction(structOnOneBranch);

		scopeDtorCalls = 0;
		REQUIRE_THROWS_AS(function(1), std::runtime_error);
		REQUIRE(scopeDtorCalls == 1);

		scopeDtorCalls = 0;
		REQUIRE_THROWS_AS(function(0), std::runtime_error);
		REQUIRE(scopeDtorCalls == 0);
	});
}

TEST_CASE("a throwing call with a result unwinds or returns its value") {
	forEachEngineConfig([](engine::NautilusEngine& engine) {
		auto function = engine.registerFunction(throwingCallWithResult);

		scopeDtorCalls = 0;
		REQUIRE_THROWS_AS(function(1), std::runtime_error);
		REQUIRE(scopeDtorCalls == 1);

		scopeDtorCalls = 0;
		REQUIRE(function(0) == 11);
		REQUIRE(scopeDtorCalls == 1);
	});
}

TEST_CASE("the thrown exception's type and payload reach the caller") {
	forEachEngineConfig([](engine::NautilusEngine& engine) {
		SECTION("custom exception type") {
			auto function = engine.registerFunction(throwCustomErrorWithStruct);
			scopeDtorCalls = 0;
			int32_t code = -1;
			try {
				function(42);
			} catch (const CustomError& error) {
				code = error.code;
			}
			REQUIRE(code == 42);
			REQUIRE(scopeDtorCalls == 1);
		}
		SECTION("non-class exception type") {
			auto function = engine.registerFunction(throwIntWithoutStruct);
			int32_t thrown = -1;
			try {
				function(7);
			} catch (int32_t value) {
				thrown = value;
			}
			REQUIRE(thrown == 7);
		}
		SECTION("std::exception message") {
			auto function = engine.registerFunction(throwingCallWithResult);
			std::string message;
			try {
				function(1);
			} catch (const std::runtime_error& error) {
				message = error.what();
			}
			REQUIRE(message == "return or throw");
		}
	});
}

TEST_CASE("a nested call throwing inside a loop cleans up both frames") {
	forEachEngineConfig([](engine::NautilusEngine& engine) {
		SECTION("struct declared before the loop") {
			auto function = engine.registerFunction(nestedCallInLoop);

			scopeDtorCalls = 0;
			REQUIRE_THROWS_AS(function(10), std::runtime_error);
			// Six callee structs destroyed normally, the throwing callee's on
			// unwind, then the caller's.
			REQUIRE(scopeDtorCalls == 8);
			REQUIRE(scopeDtorValues[6] == 6);
			REQUIRE(scopeDtorValues[7] == 100);

			scopeDtorCalls = 0;
			REQUIRE(function(4) == 6);
			REQUIRE(scopeDtorCalls == 5);
		}
		SECTION("struct declared in the loop body") {
			auto function = engine.registerFunction(nestedCallInLoopWithBodyStruct);

			scopeDtorCalls = 0;
			REQUIRE_THROWS_AS(function(10), std::runtime_error);
			// Two structs per completed iteration, then the throwing callee's
			// and the throwing iteration's on unwind.
			REQUIRE(scopeDtorCalls == 14);
			REQUIRE(scopeDtorValues[12] == 6);
			REQUIRE(scopeDtorValues[13] == 206);
		}
	});
}

TEST_CASE("threads throwing concurrently each clean up their own structs") {
	forEachEngineConfig([](engine::NautilusEngine& engine) {
		auto function = engine.registerFunction(twoThrowSites);
		constexpr int threadCount = 4;
		constexpr int iterations = 200;
		std::atomic<int> correct {0};
		std::vector<std::thread> threads;
		for (int t = 0; t < threadCount; ++t) {
			threads.emplace_back([&] {
				for (int i = 0; i < iterations; ++i) {
					scopeDtorCalls = 0;
					try {
						function(2);
					} catch (const std::runtime_error&) {
						if (scopeDtorCalls == 2) {
							correct++;
						}
					}
					scopeDtorCalls = 0;
					if (function(0) == 0 && scopeDtorCalls == 2) {
						correct++;
					}
				}
			});
		}
		for (auto& thread : threads) {
			thread.join();
		}
		REQUIRE(correct.load() == threadCount * iterations * 2);
	});
}

// ---------------------------------------------------------------------------
// A region body is traced into its enclosing function, so a throwing call
// inside it must unwind the val<Struct>s the enclosing scope still holds,
// together with the ones the body itself created.
// ---------------------------------------------------------------------------
val<int32_t> regionThrowWithOuterStruct() {
	val<ExceptionResult> outer;
	invoke(writeResult, &outer, val<int32_t> {1});
	region("throwing", [&] { invoke(throwWhileWriting, &outer, val<int32_t> {42}); });
	return outer.get(&ExceptionResult::value);
}

val<int32_t> nestedRegionThrowWithStructs() {
	val<ExceptionResult> outer;
	invoke(writeResult, &outer, val<int32_t> {1});
	region("outer", [&] {
		val<ExceptionResult> inner;
		invoke(writeResult, &inner, val<int32_t> {2});
		region("inner", [&] { invoke(throwWhileWriting, &inner, val<int32_t> {42}); });
	});
	return outer.get(&ExceptionResult::value);
}

val<int32_t> regionMaybeThrowWithOuterStruct(val<int32_t> shouldThrow) {
	val<ExceptionResult> outer;
	invoke(writeResult, &outer, val<int32_t> {7});
	region("maybeThrowing", [&] {
		if (shouldThrow > 0) {
			invoke(throwIfTrue, shouldThrow);
		}
	});
	return outer.get(&ExceptionResult::value);
}

TEST_CASE("a throw inside a region unwinds the enclosing scope's live structs") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(regionThrowWithOuterStruct);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 1);
			REQUIRE(destructorValues[0] == 1);
		}
	}
}

TEST_CASE("a throw inside nested regions unwinds every enclosing scope's live structs in reverse order") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(nestedRegionThrowWithStructs);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 2);
			REQUIRE(destructorValues[0] == 2);
			REQUIRE(destructorValues[1] == 1);
		}
	}
}

TEST_CASE("a region with a conditional throw cleans the enclosing struct on both paths") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(regionMaybeThrowWithOuterStruct);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(1), std::runtime_error);
			REQUIRE(destructorCalls == 1);
			destructorCalls = 0;
			REQUIRE(function(0) == 7);
			REQUIRE(destructorCalls == 1);
		}
	}
}

// ---------------------------------------------------------------------------
// A region body can also release or re-key a destructor the enclosing scope
// registered: a move-assignment between two vals declared outside the region
// destroys the target's old value and hands the source's cleanup over to the
// target. Calls after the region must see that, or a throw there destroys the
// moved value twice (once through each slot).
// ---------------------------------------------------------------------------
val<int32_t> regionMoveAssignThenThrowInside() {
	val<ExceptionResult> a;
	invoke(writeResult, &a, val<int32_t> {1});
	val<ExceptionResult> b;
	invoke(writeResult, &b, val<int32_t> {2});
	region("moveAndThrow", [&] {
		a = std::move(b);
		invoke(throwWhileWriting, &a, val<int32_t> {42});
	});
	return a.get(&ExceptionResult::value);
}

val<int32_t> regionMoveAssignThenThrowAfter() {
	val<ExceptionResult> a;
	invoke(writeResult, &a, val<int32_t> {1});
	val<ExceptionResult> b;
	invoke(writeResult, &b, val<int32_t> {2});
	region("move", [&] { a = std::move(b); });
	invoke(throwWhileWriting, &a, val<int32_t> {42});
	return a.get(&ExceptionResult::value);
}

val<int32_t> nestedRegionMoveAssignThenThrowAfter() {
	val<ExceptionResult> a;
	invoke(writeResult, &a, val<int32_t> {1});
	val<ExceptionResult> b;
	invoke(writeResult, &b, val<int32_t> {2});
	region("outer", [&] { region("inner", [&] { a = std::move(b); }); });
	invoke(throwWhileWriting, &a, val<int32_t> {42});
	return a.get(&ExceptionResult::value);
}

val<int32_t> regionMoveAssignWithoutThrow() {
	val<ExceptionResult> a;
	invoke(writeResult, &a, val<int32_t> {1});
	val<ExceptionResult> b;
	invoke(writeResult, &b, val<int32_t> {2});
	region("move", [&] { a = std::move(b); });
	return a.get(&ExceptionResult::value);
}

TEST_CASE("a move-assignment inside a region is unwound by a throw inside the region") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(regionMoveAssignThenThrowInside);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			// a's old value is destroyed by the assignment, the moved value by the unwind.
			REQUIRE(destructorCalls == 2);
			REQUIRE(destructorValues[0] == 1);
			REQUIRE(destructorValues[1] == 2);
		}
	}
}

TEST_CASE("a move-assignment inside a region is seen by a throw after the region") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(regionMoveAssignThenThrowAfter);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 2);
			REQUIRE(destructorValues[0] == 1);
			REQUIRE(destructorValues[1] == 2);
		}
	}
}

TEST_CASE("a move-assignment inside nested regions is seen by a throw after them") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(nestedRegionMoveAssignThenThrowAfter);
			destructorCalls = 0;
			REQUIRE_THROWS_AS(function(), std::runtime_error);
			REQUIRE(destructorCalls == 2);
			REQUIRE(destructorValues[0] == 1);
			REQUIRE(destructorValues[1] == 2);
		}
	}
}

TEST_CASE("a move-assignment inside a region destroys each value once on the normal path") {
	for (const auto& backend : exceptionBackends()) {
		DYNAMIC_SECTION(backend.name) {
			auto engine = backend.makeEngine();
			auto function = engine.registerFunction(regionMoveAssignWithoutThrow);
			destructorCalls = 0;
			REQUIRE(function() == 2);
			REQUIRE(destructorCalls == 2);
			REQUIRE(destructorValues[0] == 1);
			REQUIRE(destructorValues[1] == 2);
		}
	}
}

#endif // ENABLE_TRACING

}} // namespace nautilus
