#pragma once

// PROGRAM_TEST: one test of one traced function, run everywhere the function can run.
//
//   val<int32_t> addFive(val<int32_t> x) {
//   	return x + 5;
//   }
//   PROGRAM_TEST("expression-tests/addFive", addFive) {
//   	REQUIRE(f(1) == 6);
//   	REQUIRE(f(-5) == 0);
//   }
//
// The body is an ordinary Catch2 test case with one name in scope: `f`, the function, callable with plain C++ values.
// It runs once per stage, each a section of its own (`-c <stage>` selects one):
//
//   interpreter   the function as plain C++, without tracing
//   nir           (does not run the body) the trace verifies, the SSA NIR of it verifies, and the trace is the one in
//                 data/<category>/nir/<name>.nir if there is such a file
//   evaluator     the SSA NIR in the reference evaluator (NirEval.hpp), which follows the specification literally
//   mlir, cpp, tbc, tbc-jit, asmjit
//                 compiled by each backend that is built, with the IR verified after every pass and every dump written
//   llvm-ir       (does not run the body; with ENABLE_LLVM_IR_TEST) the LLVM IR is the one in
//                 data/<category>/llvm-ir/<name>.ll if there is such a file, and with mlir.enableIntrinsics=false the
//                 one in <name>.no-intrinsics.ll
//
// See nautilus/test/README.md for which kind of test to write when.

#include "ExecutionTest.hpp"
#include "LlvmIr.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/config.hpp"
#include <array>
#include <bit>
#include <catch2/catch_all.hpp>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <initializer_list>
#include <memory>
#include <span>
#include <string>
#include <tuple>
#include <type_traits>
#include <utility>
#include <vector>

// The programs of a plugin have their reference files in plugins/<name>/test/data (nautilus_add_test).
#ifndef NAUTILUS_PROGRAM_DATA
#define NAUTILUS_PROGRAM_DATA TEST_DATA_FOLDER
#endif

namespace nautilus::testing {

/// What a program deviates in from the defaults, for PROGRAM_TEST_WITH.
struct ProgramOptions {
	/// Runs as plain C++. Off for behaviour that only compiled code defines (a division by zero that throws).
	bool interpreter = true;
	/// Runs in the reference evaluator. Off for what the evaluator does not model.
	bool evaluator = true;
	/// Backends that the program does not run on, by the name of their stage. Say why.
	std::vector<std::string> notOn = {};
	/// Compares the trace with its reference dump, which not every program has. `Required` for the dumps of a family of
	/// programs (checkProgram), `No` where the trace depends on the target.
	enum class Dump { IfPresent, Required, No } referenceDump = Dump::IfPresent;
	/// Further engine options of the backends.
	OptionsTweak tweak = {};
	/// Where the reference files are.
	std::string dataFolder = NAUTILUS_PROGRAM_DATA;
};

namespace details {

template <typename T>
uint64_t toBits(T value) {
	if constexpr (std::is_same_v<T, bool>) {
		return value ? 1 : 0;
	} else if constexpr (std::is_same_v<T, float>) {
		return std::bit_cast<uint32_t>(value);
	} else if constexpr (std::is_same_v<T, double>) {
		return std::bit_cast<uint64_t>(value);
	} else if constexpr (std::is_pointer_v<T>) {
		return reinterpret_cast<uintptr_t>(value);
	} else if constexpr (std::is_enum_v<T>) {
		return toBits(static_cast<std::underlying_type_t<T>>(value));
	} else {
		return static_cast<uint64_t>(static_cast<std::make_unsigned_t<T>>(value));
	}
}

template <typename T>
T fromBits(uint64_t bits) {
	if constexpr (std::is_same_v<T, bool>) {
		return bits != 0;
	} else if constexpr (std::is_same_v<T, float>) {
		return std::bit_cast<float>(static_cast<uint32_t>(bits));
	} else if constexpr (std::is_same_v<T, double>) {
		return std::bit_cast<double>(bits);
	} else if constexpr (std::is_pointer_v<T>) {
		return reinterpret_cast<T>(static_cast<uintptr_t>(bits));
	} else if constexpr (!std::is_void_v<T>) {
		return static_cast<T>(bits);
	}
}

/// The function on the reference evaluator.
class EvaluatedProgram {
public:
	explicit EvaluatedProgram(const std::function<void()>& wrapper);
	~EvaluatedProgram();
	uint64_t call(std::span<const uint64_t> arguments);

private:
	struct State;
	std::unique_ptr<State> state_;
};

/// What runProgram knows of the types of a program. The rest is not a template, which keeps the tests fast to compile.
struct ProgramStages {
	std::string name;
	const ProgramOptions& options;
	/// Traces the function.
	std::function<void()> wrapper;
	/// Runs the body on an engine: that of a backend, or the interpreter.
	std::function<void(engine::NautilusEngine&, const std::string& stage)> onEngine;
	/// Runs the body on the reference evaluator.
	std::function<void(EvaluatedProgram&)> onEvaluator;
	/// Compiles the function; returns the file with the LLVM IR of it.
	std::function<std::string(engine::NautilusEngine&)> llvmIr;
};

/// Runs every stage, each in a section.
void runStages(const ProgramStages& stages);

} // namespace details

/// The `f` of a PROGRAM_TEST.
template <typename Signature>
class ProgramFunction;

template <typename R, typename... Args>
class ProgramFunction<R(Args...)> {
public:
	using Call = std::function<R(Args...)>;
	/// The arguments of one call.
	using Input = std::tuple<Args...>;

	ProgramFunction(std::string stage, Call call, Call interpreter)
	    : stage_(std::move(stage)), call_(std::move(call)), interpreter_(std::move(interpreter)) {
	}

	R operator()(Args... args) const {
		return call_(args...);
	}

	/// "interpreter", "evaluator" or the name of a backend.
	const std::string& stage() const {
		return stage_;
	}

	/// Checks that the results for @p inputs are those of the function as plain C++. For what has no interesting
	/// expected values, or too many: `f.matchesInterpreter({0, 1, -7, 100})`, `f.matchesInterpreter({{1, 2}, {3, 4}})`.
	void matchesInterpreter(const std::vector<Input>& inputs) const {
		for (const auto& input : inputs) {
			const R expected = std::apply(interpreter_, input);
			const R actual = std::apply(call_, input);
			CAPTURE(input);
			// by bits, so that a NaN is equal to itself and 0.0 is not -0.0
			CHECK((actual == expected || details::toBits(actual) == details::toBits(expected)));
		}
	}

private:
	std::string stage_;
	Call call_, interpreter_;
};

/// Inputs for ProgramFunction::matchesInterpreter.
inline const std::vector<std::tuple<int32_t>> someInts {-7, 0, 1, 2, 5, 10, 42, 100};
inline const std::vector<std::tuple<int32_t>> smallInts {0, 1, 2, 3, 7, 10};
inline const std::vector<std::tuple<int32_t>> positiveInts {1, 2, 3, 7, 10, 42};
inline const std::vector<std::tuple<int32_t, int32_t>> someIntPairs {{0, 0},  {1, 2},  {5, 3},  {10, 10},
                                                                     {-4, 9}, {42, 7}, {100, 1}};

/// A program as the tests that run all of them see it.
struct RegisteredProgram {
	std::string name; ///< "<category>/<name>"
	/// Runs the body on an engine.
	std::function<void(engine::NautilusEngine&)> run;
};

/// Every PROGRAM_TEST of this binary.
std::vector<RegisteredProgram>& registeredPrograms();

namespace details {

template <typename R, typename... Args>
std::type_identity<ProgramFunction<engine::details::raw_return_type_t<R>(Args...)>>
    programFunctionOf(std::function<R(val<Args>...)>);

/// ProgramFunction<...> of a function, a function pointer or a std::function on vals.
template <typename F>
using ProgramFunctionOf = typename decltype(programFunctionOf(std::function {std::declval<F>()}))::type;

template <typename R, typename... Args, typename F, typename Body>
void runProgram(std::type_identity<ProgramFunction<R(Args...)>>, const std::string& name, const ProgramOptions& options,
                const F& function, const Body& body) {
	auto interpreterEngine = makeEngine("interpreter");
	auto interpreted = interpreterEngine.registerFunction(function);
	const std::function<R(Args...)> interpreter = [&](Args... args) -> R {
		return interpreted(args...);
	};
	ProgramStages stages {
	    .name = name, .options = options, .wrapper = {}, .onEngine = {}, .onEvaluator = {}, .llvmIr = {}};
	stages.onEngine = [&](engine::NautilusEngine& engine, const std::string& stage) {
		auto compiled = engine.registerFunction(function);
		ProgramFunction<R(Args...)> f(stage, [&](Args... args) -> R { return compiled(args...); }, interpreter);
		body(f);
	};
#ifdef ENABLE_TRACING
	stages.wrapper = engine::details::createFunctionWrapper(function);
	stages.onEvaluator = [&](EvaluatedProgram& program) {
		const auto call = [&](Args... args) -> R {
			const std::array<uint64_t, sizeof...(Args)> bits {toBits(args)...};
			return fromBits<R>(program.call(bits));
		};
		ProgramFunction<R(Args...)> f("evaluator", call, interpreter);
		body(f);
	};
	stages.llvmIr = [&](engine::NautilusEngine& engine) {
		return std::string(
		    engine.registerFunction(function).getExecutable()->getGeneratedFile("after_llvm_generation"));
	};
#endif
	runStages(stages);
}

struct ProgramRegistration {
	template <typename R, typename... Args, typename F>
	ProgramRegistration(std::string name, F function, void (*body)(ProgramFunction<R(Args...)>&)) {
		registeredPrograms().push_back({std::move(name), [function, body](engine::NautilusEngine& engine) {
			                                auto compiled = engine.registerFunction(function);
			                                const auto call = [&](Args... args) -> R {
				                                return compiled(args...);
			                                };
			                                ProgramFunction<R(Args...)> f("engine", call, call);
			                                body(f);
		                                }});
	}
};

} // namespace details

/// A program as a section of a test case, for a family of them that a template makes:
///
///   checkProgram("cast-tests/staticCast_i8_i16", staticCastExpression<int8_t, int16_t>,
///                [](auto& f) { REQUIRE(f(-1) == -1); });
template <typename F, typename Body>
void checkProgram(const std::string& name, const F& function, const Body& body, const ProgramOptions& options = {}) {
	DYNAMIC_SECTION(name) {
		details::runProgram(std::type_identity<details::ProgramFunctionOf<F>> {}, name, options, function, body);
	}
}

/// Runs the bodies of all programs of @p category on every backend, with further engine options: whatever the options
/// change, the programs compute the same.
void checkProgramsWith(const std::string& category, const OptionsTweak& tweak);

/// Runs the bodies of all programs of @p category on @p engine, for one that is not that of a single backend.
void checkProgramsOn(const std::string& category, engine::NautilusEngine& engine);

} // namespace nautilus::testing

#define NAUTILUS_UNPARENTHESIZE(...) __VA_ARGS__
// (OPTIONS stays in parentheses until here, as it may contain commas)
#define NAUTILUS_PROGRAM_TEST(ID, NAME, OPTIONS, ...)                                                                  \
	using ID##Function = ::nautilus::testing::details::ProgramFunctionOf<decltype(__VA_ARGS__)>;                       \
	static void ID(ID##Function& f);                                                                                   \
	static const ::nautilus::testing::details::ProgramRegistration ID##Registration(NAME, __VA_ARGS__, &ID);           \
	TEST_CASE(NAME, "[program]") {                                                                                     \
		::nautilus::testing::details::runProgram(std::type_identity<ID##Function> {}, NAME,                            \
		                                         ::nautilus::testing::ProgramOptions NAUTILUS_UNPARENTHESIZE OPTIONS,  \
		                                         __VA_ARGS__, &ID);                                                    \
	}                                                                                                                  \
	static void ID([[maybe_unused]] ID##Function& f)
#define NAUTILUS_PROGRAM_TEST_WITH_ID(ID, NAME, OPTIONS, ...) NAUTILUS_PROGRAM_TEST(ID, NAME, OPTIONS, __VA_ARGS__)

/// PROGRAM_TEST("<category>/<name>", <function>) { body using f }. The function comes last, so that it can contain
/// commas (`cast<int32_t, float>`).
#define PROGRAM_TEST(NAME, ...) PROGRAM_TEST_WITH(NAME, ({}), __VA_ARGS__)
/// The same with a ProgramOptions expression in parentheses: PROGRAM_TEST_WITH("a/b", ({.evaluator = false}), fn) {...}
#define PROGRAM_TEST_WITH(NAME, OPTIONS, ...)                                                                          \
	NAUTILUS_PROGRAM_TEST_WITH_ID(INTERNAL_CATCH_UNIQUE_NAME(programTest), NAME, OPTIONS, __VA_ARGS__)
