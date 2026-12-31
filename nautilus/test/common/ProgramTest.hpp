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
//   image         compiled, saved with saveModule and loaded on another engine: the body runs on what was loaded, and
//                 saving that again gives the same bytes
//   artifact      (builds with native payloads: mlir on Linux) the same with saveArtifact, loaded on mlir: if the
//                 artifact has a payload, the body runs on its native code, which was linked and not compiled
//   aot           (the same builds) aot::emit makes an object, the system's linker a shared library of it, and the
//                 body runs on what dlopen finds in that
//   llvm-ir       (does not run the body; with ENABLE_LLVM_IR_TEST) the LLVM IR is the one in
//                 data/<category>/llvm-ir/<name>.ll if there is such a file, and with mlir.enableIntrinsics=false the
//                 one in <name>.no-intrinsics.ll
//
// Several functions that share their checks run on the same stages with forEachStage.
//
// See nautilus/test/README.md for which kind of test to write when.

#include "ExecutionTest.hpp"
#include "LlvmIr.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/Module.hpp"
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
	/// Runs from a saved image, and from an artifact where the build has native payloads. Off for what an image cannot
	/// hold. The stages use the first backend that the program runs on, and `artifact` and `aot` need "mlir" among
	/// them.
	bool image = true;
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

/// What the stages `image` and `artifact` run: @p compiled saved, and loaded on @p loader. Checks that the image is
/// canonical and that the payload of an artifact is used.
engine::CompiledModule reloadSaved(const engine::CompiledModule& compiled, engine::NautilusEngine& loader,
                                   bool artifact);

/// Installs a namer that knows every address, for the stage `aot`: the program calls functions of this process, static
/// ones and lambdas among them, and the library that the stage makes is loaded into it.
void nameEveryAddress(engine::NautilusEngine& engine);

/// The function "execute" of @p compiled, whose engine names every address, compiled ahead of time and linked: from an
/// object, or with @p asSource from C++. Null if
/// something in the module cannot be compiled ahead of time; which rule that is, is checked. The library stays loaded
/// as long as @p library exists.
void* linkAheadOfTime(const engine::CompiledModule& compiled, bool asSource, std::shared_ptr<void>& library);

/// The function on the reference evaluator.
class EvaluatedProgram {
public:
	explicit EvaluatedProgram(const std::function<void()>& wrapper, const engine::Options& options = {});
	~EvaluatedProgram();
	uint64_t call(std::span<const uint64_t> arguments);

private:
	struct State;
	std::unique_ptr<State> state_;
};

/// Adds the function of a program to a module, as "execute". The stages know nothing else of its type, so that they are
/// compiled once and not for every signature.
using AddProgram = std::function<void(engine::NautilusModule&)>;

/// The module with the function in the interpreter.
engine::CompiledModule interpretProgram(const AddProgram& add);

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

	/// "interpreter", "evaluator", the name of a backend, "image", "artifact" or "aot" (which run code of "mlir"), or
	/// "aot-source".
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

namespace details {

template <typename R, typename... Args>
std::type_identity<ProgramFunction<engine::details::raw_return_type_t<R>(Args...)>>
    programFunctionOf(std::function<R(val<Args>...)>);

/// ProgramFunction<...> of a function, a function pointer or a std::function on vals.
template <typename F>
using ProgramFunctionOf = typename decltype(programFunctionOf(std::function {std::declval<F>()}))::type;

} // namespace details

/// Where functions run: the interpreter, the reference evaluator or a backend. It is a class like the engine, not a
/// template, so a body that takes a Stage& is compiled once for all of them.
class Stage {
public:
	/// On @p engine, that of a backend or the interpreter, which has to outlive the stage.
	Stage(std::string name, engine::NautilusEngine& engine) : name_(std::move(name)), engine_(&engine) {
	}
	/// On the reference evaluator, traced with the options of @p tweak.
	explicit Stage(OptionsTweak tweak = {}) : name_("evaluator"), tweak_(std::move(tweak)) {
	}
	/// From a saved module: compiled on @p engine, saved as an image or as an artifact, and loaded on @p loader.
	Stage(std::string name, engine::NautilusEngine& engine, engine::NautilusEngine& loader, bool artifact)
	    : name_(std::move(name)), engine_(&engine), loader_(&loader), artifact_(artifact) {
	}
	/// Compiled ahead of time; @p engine traces.
	static Stage aheadOfTime(engine::NautilusEngine& engine, bool asSource) {
		Stage stage(asSource ? "aot-source" : "aot", engine);
		stage.aheadOfTime_ = true;
		stage.asSource_ = asSource;
		return stage;
	}

	/// "interpreter", "evaluator", the name of a backend, "image", "artifact", "aot" or "aot-source".
	const std::string& name() const {
		return name_;
	}

	/// Compiles a function; the result is the `f` of a PROGRAM_TEST.
	template <typename F>
	details::ProgramFunctionOf<F> registerFunction(F function) {
		return registerAs(std::type_identity<details::ProgramFunctionOf<F>> {}, std::move(function));
	}

private:
	template <typename R, typename... Args, typename F>
	ProgramFunction<R(Args...)> registerAs(std::type_identity<ProgramFunction<R(Args...)>>, F function) {
		const details::AddProgram add = [function](engine::NautilusModule& module) {
			module.registerFunction("execute", function);
		};
		const auto interpreter = [add](Args... args) -> R {
			return details::interpretProgram(add).template getFunction<R(Args...)>("execute")(args...);
		};
#ifdef ENABLE_TRACING
		if (engine_ == nullptr) {
			engine::Options options;
			if (tweak_) {
				tweak_(options);
			}
			auto program =
			    std::make_shared<details::EvaluatedProgram>(engine::details::createFunctionWrapper(function), options);
			return {name_,
			        [program](Args... args) -> R {
				        const std::array<uint64_t, sizeof...(Args)> bits {details::toBits(args)...};
				        return details::fromBits<R>(program->call(bits));
			        },
			        interpreter};
		}
		if (aheadOfTime_) {
			auto traced = compile(add);
			std::shared_ptr<void> library;
			if (void* address = details::linkAheadOfTime(traced, asSource_, library)) {
				// as the header declares it, with an enum as its integer: GCC does not extend a narrow scoped enum
				auto* call = reinterpret_cast<R (*)(compiler::generated_code_argument_t<Args>...)>(address);
				return {name_,
				        [library, call](Args... args) -> R {
					        return call(static_cast<compiler::generated_code_argument_t<Args>>(args)...);
				        },
				        interpreter};
			}
			auto call = std::make_shared<engine::ModuleFunction<R(Args...)>>(traced.getFunction<R(Args...)>("execute"));
			return {name_, [call](Args... args) -> R { return (*call)(args...); }, interpreter};
		}
#endif
		// (a copy of a function handle resolves the function again)
		auto call = std::make_shared<engine::ModuleFunction<R(Args...)>>(
		    compile(add).template getFunction<R(Args...)>("execute"));
		return {name_, [call](Args... args) -> R { return (*call)(args...); }, interpreter};
	}

	/// The module with the function on the engine of this stage, saved and loaded if the stage does that.
	engine::CompiledModule compile(const details::AddProgram& add) const;

	std::string name_;
	OptionsTweak tweak_;
	engine::NautilusEngine* engine_ = nullptr;
	/// Set for the stages that run a saved module.
	[[maybe_unused]] engine::NautilusEngine* loader_ = nullptr;
	[[maybe_unused]] bool artifact_ = false;
	[[maybe_unused]] bool aheadOfTime_ = false;
	[[maybe_unused]] bool asSource_ = false;
};

/// Runs `body(stage)` on the stages of a PROGRAM_TEST that run code. For several functions that share their checks,
/// such as the instances of a template for every type:
///
///   forEachStage([](Stage& stage) {
///   	auto f = stage.registerFunction(add<int8_t>);
///   	auto g = stage.registerFunction(add<int16_t>);
///   	...
///   });
void forEachStage(const std::function<void(Stage&)>& body, const ProgramOptions& options = {});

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

/// What runProgram knows of the types of a program. The rest is not a template, which keeps the tests fast to compile.
struct ProgramStages {
	std::string name;
	const ProgramOptions& options;
	/// Runs the body on a stage.
	std::function<void(Stage&)> onStage;
	/// Traces the function.
	std::function<void()> wrapper = {};
	/// Adds the function to a module.
	AddProgram add = {};
};

/// Runs every stage, each in a section.
void runStages(const ProgramStages& stages);
/// The same in a section with the name of the program.
void runStagesInSection(const ProgramStages& stages);

/// The stages of a program; they refer to the arguments.
template <typename F, typename Body>
ProgramStages stagesOf(const std::string& name, const ProgramOptions& options, const F& function, const Body& body) {
	ProgramStages stages {.name = name, .options = options, .onStage = [&function, &body](Stage& stage) {
		                      auto f = stage.registerFunction(function);
		                      body(f);
	                      }};
#ifdef ENABLE_TRACING
	stages.wrapper = engine::details::createFunctionWrapper(function);
	stages.add = [&function](engine::NautilusModule& module) {
		module.registerFunction("execute", function);
	};
#endif
	return stages;
}

template <typename F, typename Body>
void runProgram(const std::string& name, const ProgramOptions& options, const F& function, const Body& body) {
	runStages(stagesOf(name, options, function, body));
}

struct ProgramRegistration {
	template <typename F>
	ProgramRegistration(std::string name, F function, void (*body)(ProgramFunctionOf<F>&)) {
		registeredPrograms().push_back({std::move(name), [function, body](engine::NautilusEngine& engine) {
			                                auto f = Stage("engine", engine).registerFunction(function);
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
	details::runStagesInSection(details::stagesOf(name, options, function, body));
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
		::nautilus::testing::details::runProgram(                                                                      \
		    NAME, ::nautilus::testing::ProgramOptions NAUTILUS_UNPARENTHESIZE OPTIONS, __VA_ARGS__, &ID);              \
	}                                                                                                                  \
	static void ID([[maybe_unused]] ID##Function& f)
#define NAUTILUS_PROGRAM_TEST_WITH_ID(ID, NAME, OPTIONS, ...) NAUTILUS_PROGRAM_TEST(ID, NAME, OPTIONS, __VA_ARGS__)

/// PROGRAM_TEST("<category>/<name>", <function>) { body using f }. The function comes last, so that it can contain
/// commas (`cast<int32_t, float>`).
#define PROGRAM_TEST(NAME, ...) PROGRAM_TEST_WITH(NAME, ({}), __VA_ARGS__)
/// The same with a ProgramOptions expression in parentheses: PROGRAM_TEST_WITH("a/b", ({.evaluator = false}), fn) {...}
#define PROGRAM_TEST_WITH(NAME, OPTIONS, ...)                                                                          \
	NAUTILUS_PROGRAM_TEST_WITH_ID(INTERNAL_CATCH_UNIQUE_NAME(programTest), NAME, OPTIONS, __VA_ARGS__)
