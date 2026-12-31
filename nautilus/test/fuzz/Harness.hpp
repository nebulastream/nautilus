#pragma once

#include "Ast.hpp"
#include "ByteReader.hpp"
#include "EvalNative.hpp"
#include "EvalNautilus.hpp"
#include "Reproducer.hpp"
#include "Types.hpp"
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <functional>
#include <map>
#include <nautilus/CompilationStatistics.hpp>
#include <nautilus/Engine.hpp>
#include <nautilus/ModuleImage.hpp>
#include <nautilus/exceptions/ArithmeticException.hpp>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <unistd.h>
#include <utility>
#include <variant>
#include <vector>

#ifdef NAUTILUS_FUZZ_WITH_AOT
#include "LinkAheadOfTime.hpp"
#endif
#ifdef NAUTILUS_FUZZ_WITH_CACHE
#include <filesystem>
#include <nautilus/CompilationStatistics.hpp>
#include <nautilus/cache/plugin.hpp>
#endif

#ifdef ENABLE_TBC_JIT
namespace nautilus::compiler::tbc::jit {
// Defined in libnautilus; gates the "tbc-jit" differential peer on actual
// runtime availability (see testing::availableBackends).
bool jitRuntimeAvailable();
} // namespace nautilus::compiler::tbc::jit
#endif

namespace nautilus::fuzz {

/// Layers extra options on top of a config's backend defaults (empty == plain
/// defaults). Mirrors testing::OptionsTweak in test/common/ExecutionTest.hpp.
using OptionsTweak = std::function<void(engine::Options&)>;

/// One (backend, option-permutation) differential peer. Every generated
/// program is compiled once per Config; because the differential oracle is
/// optimization-level-independent (the *result* must never depend on which
/// passes ran or how a value was lowered), any two Configs -- and the native
/// oracle -- must agree. `label` names the permutation so a finding records
/// *which* configuration disagreed, not just the backend; `tweak` layers the
/// permutation's options over the backend defaults.
struct Config {
	std::string backend;
	std::string label;
	OptionsTweak tweak;
	/// The engine promotes its modules to tier 1 in the background (policy `eager`, one worker): the kernel is run
	/// before and after the promotion is installed, so the result is checked on both sides of the swap.
	bool promotes = false;
};

/// The differential config matrix: for every backend compiled into this build
/// (mirroring testing::availableBackends()), a curated menu of option
/// permutations. The interpreter is always present as an extra peer.
///
/// The differential oracle is optimization-level-independent, so each
/// permutation is a free extra peer: the same program under two option sets
/// must agree, and both must match the native oracle -- a disagreement is a
/// miscompile a single default build would never surface. This is a
/// deliberately BOUNDED, curated menu of high-value toggles -- NOT a cartesian
/// product (see fuzz/README.md "Config sweep"). Each compiling backend runs its
/// plain defaults plus a small set of permutations that each exercise a distinct
/// lowering/optimization path; a pass author soaking a not-yet-default pass adds
/// it to nirPasses (see the README).
inline std::vector<Config> configs() {
	std::vector<Config> result;

	// The interpreter runs uncompiled (engine.Compilation=false), so the IR
	// optimization pipeline never runs for it -- pass tweaks would be exact
	// no-op rebuilds. It contributes a single differential peer.
	result.push_back({"interpreter", "default", {}});

	// Appends one compiling backend's permutation menu: plain defaults, the optional passes and the tracing modes, plus
	// any backend-specific `extra` permutations.
	// The optional passes of the NIR pipeline, all off by default: inlining of the internal functions
	// (OutlinedFunctions in EvalNautilus.hpp), loop-invariant code motion, strength reduction and the loop vectorizer.
	const OptionsTweak nirPasses = [](engine::Options& o) {
		o.setOption("ir.inline", true);
		o.setOption("ir.enableLICM", true);
		o.setOption("ir.enableStrengthReduction", true);
		o.setOption("simd.vectorize", true);
	};
	auto addCompiling = [&result, &nirPasses](const std::string& backend, std::vector<Config> extra = {}) {
		result.push_back({backend, "default", {}});
		// Every backend compiles what the optional NIR passes make of the program; tbc, the cheapest one, also runs
		// them one by one (nir-inline, nir-licm, nir-strength-reduction), which names the pass at fault. This is the
		// soak of a pass before its default flips: a new pass goes into nirPasses.
		result.push_back({backend, "nir-passes", nirPasses});
		// Every scope of an explicit construct (If/Loop/While nodes the program writes with nautilus/control_flow.hpp)
		// starts over once, so the rollback of what it recorded optimistically is exercised by every construct.
		result.push_back({backend, "force-construct-restarts",
		                  [](engine::Options& o) { o.setOption("tracing.forceConstructRestarts", true); }});
		// One branch per pass, as before tracing.continueAfterMerge: the recording may not depend on how many branches
		// a pass explores.
		result.push_back({backend, "one-branch-per-pass",
		                  [](engine::Options& o) { o.setOption("tracing.continueAfterMerge", false); }});
		// Not swept: tracing.unwindPausedPasses (R4). The tail of a finished pass is not run, and the evaluators of
		// this fuzzer keep host-side stacks (loop frames) that the tail pops; the first run of this peer failed on
		// exactly that (NAUT-T004 for a frame left behind). R4 is for traced code without such bookkeeping, see
		// docs/tracing.md.
		if (extensionMode()) {
			// The operations of plugin types: by the calls of their native fallbacks alone, and with every instruction
			// kept as recorded, which finds an operation that claims a trait it does not have.
			const auto fallbacks = [](engine::Options& o) {
				o.setOption("mlir.enableIntrinsics", false);
				o.setOption("asmjit.enableIntrinsics", false);
				o.setOption("ir.expandExtensions", false);
			};
			result.push_back({backend, "extension-fallbacks", fallbacks});
			result.push_back(
			    {backend, "no-extension-traits", [](engine::Options& o) { o.setOption("ir.extensionTraits", false); }});
		}
		for (auto& c : extra) {
			result.push_back(std::move(c));
		}
	};

#ifdef ENABLE_MLIR_BACKEND
	// MLIR-specific: intrinsic lowering off exercises the non-intrinsic path.
	addCompiling("mlir",
	             {{"mlir", "no-intrinsics", [](engine::Options& o) { o.setOption("mlir.enableIntrinsics", false); }}});
#endif
#ifdef ENABLE_C_BACKEND
	addCompiling("cpp");
#endif
#ifdef ENABLE_TBC_BACKEND
	addCompiling("tbc", {{"tbc", "nir-inline", [](engine::Options& o) { o.setOption("ir.inline", true); }},
	                     {"tbc", "nir-licm", [](engine::Options& o) { o.setOption("ir.enableLICM", true); }},
	                     {"tbc", "nir-strength-reduction",
	                      [](engine::Options& o) { o.setOption("ir.enableStrengthReduction", true); }},
	                     // (tbc has no vectors: the vector loop as scalar code)
	                     {"tbc", "nir-vectorize", [](engine::Options& o) {
		                      o.setOption("simd.vectorize", true);
		                      o.setOption("simd.isa", std::string("scalar"));
	                      }}});
#endif
#ifdef ENABLE_TBC_JIT
	// tbc's copy-and-patch JIT (tbc.mode=jit, strict). It shares tbc's
	// lowering, so the permutations each exercise a different
	// bytecode shape and therefore a different stencil population.
	if (compiler::tbc::jit::jitRuntimeAvailable()) {
		addCompiling("tbc-jit");
	}
#endif
#ifdef ENABLE_ASMJIT_BACKEND
	// AsmJit-specific: each default-ON instruction-selection optimization
	// flipped OFF, so the optimized lowering is differentially tested against
	// the plain one.
	std::vector<Config> asmjitPeers;
	for (const auto& [label, option] : {
	         std::pair {"no-lazy-narrowing", "asmjit.enableLazyNarrowing"},
	         std::pair {"no-address-fusion", "asmjit.enableAddressFusion"},
	         std::pair {"no-inlining", "asmjit.enableInlining"},
	         std::pair {"no-loop-rotation", "asmjit.enableLoopRotation"},
	         std::pair {"no-invariant-hoisting", "asmjit.enableInvariantHoisting"},
	         std::pair {"no-tail-duplication", "asmjit.enableTailDuplication"},
	         std::pair {"no-branch-threading", "asmjit.enableBranchThreading"},
	         std::pair {"no-bmi2", "asmjit.enableBmi2"},
	         std::pair {"no-load-folding", "asmjit.enableLoadFolding"},
	         std::pair {"no-counter-widening", "asmjit.enableCounterWidening"},
	         std::pair {"no-constant-division", "asmjit.enableConstantDivision"},
	         std::pair {"no-if-conversion", "asmjit.enableIfConversion"},
	         std::pair {"no-branch-fusion", "asmjit.enableBranchFusion"},
	         std::pair {"no-const-folding", "asmjit.enableConstFolding"},
	         std::pair {"no-select-cmov", "asmjit.enableSelectCmov"},
	         std::pair {"no-post-ra-peephole", "asmjit.enablePostRAPeephole"},
	     }) {
		asmjitPeers.push_back({"asmjit", label, [option](engine::Options& o) { o.setOption(option, false); }});
	}
	// (the vectors that `nir-vectorize` does not use)
#if defined(__aarch64__) || defined(_M_ARM64)
	const std::string isa = "neon";
#else
	const std::string isa = "avx2";
#endif
	asmjitPeers.push_back({"asmjit", "nir-vectorize-" + isa, [isa](engine::Options& o) {
		                       o.setOption("simd.vectorize", true);
		                       o.setOption("simd.isa", isa);
	                       }});
	addCompiling("asmjit", std::move(asmjitPeers));
#endif
#if defined(ENABLE_TBC_BACKEND) &&                                                                                     \
    (defined(ENABLE_MLIR_BACKEND) || defined(ENABLE_ASMJIT_BACKEND) || defined(ENABLE_C_BACKEND))
	// Promotion forced (11-tiered-compilation.md §6): tier 0 is tbc, tier 1 the best other backend, queued eagerly on
	// one worker. The kernel runs on tier 0, then again once tier 1 is installed.
	result.push_back({"tiered", "default", {}, true});
	result.push_back({"tiered", "nir-passes", nirPasses, true});
#endif
	// Triage aid: NAUTILUS_FUZZ_BACKENDS=<comma-list> restricts the peers
	// (e.g. "interpreter,tbc,tbc-jit" to bisect a finding to one backend).
	if (const char* filter = std::getenv("NAUTILUS_FUZZ_BACKENDS")) {
		const std::string list = std::string(",") + filter + ",";
		std::erase_if(result,
		              [&](const Config& config) { return list.find("," + config.backend + ",") == std::string::npos; });
	}
	return result;
}

inline engine::Options makeOptions(const std::string& backend, const OptionsTweak& tweak = {}) {
	engine::Options options;
	if (backend == "interpreter") {
		options.setOption("engine.Compilation", false);
	} else if (backend == "tbc-jit") {
		options.setOption("engine.backend", std::string("tbc"));
		options.setOption("tbc.mode", std::string("jit"));
	} else if (backend == "tiered") {
#if defined(ENABLE_MLIR_BACKEND)
		options.setOption("engine.tier1.backend", std::string("mlir"));
#elif defined(ENABLE_ASMJIT_BACKEND)
		options.setOption("engine.tier1.backend", std::string("asmjit"));
#else
		options.setOption("engine.tier1.backend", std::string("cpp"));
#endif
		options.setOption("engine.tier0.backend", std::string("tbc"));
		options.setOption("engine.tiered.promotion", std::string("eager"));
		options.setOption("engine.tiered.promotionThreads", 1);
	} else {
		options.setOption("engine.backend", backend);
		options.setOption("tbc.mode", std::string("interp")); // "tbc-jit" is the other mode
	}
	// Triage aid: NAUTILUS_FUZZ_DUMP=1 dumps every compilation stage to the
	// console while replaying a saved finding, so the IR a mismatching
	// backend actually saw can be inspected without editing the harness.
	if (std::getenv("NAUTILUS_FUZZ_DUMP") != nullptr) {
		options.setOption("dump.all", true);
		options.setOption("dump.console", true);
	}
	// V7 corpus gate: NAUTILUS_IR_VERIFY=1 makes the fuzz-replay smoke corpus
	// double as an IR-verifier sweep (mirrors testing::applyIrVerifyEnvHook
	// in test/common/ExecutionTest.hpp, which the fuzz harness doesn't use).
	const char* verify = std::getenv("NAUTILUS_IR_VERIFY");
	if (verify != nullptr && std::string(verify) == "1") {
		options.setOption("ir.verifyAfterEachPass", true);
	}
	// The config's option permutation wins over the backend defaults and env
	// hooks above (matches testing::makeEngine's tweak-last ordering).
	if (tweak) {
		tweak(options);
	}
	return options;
}

inline engine::NautilusEngine makeEngine(const std::string& backend, const OptionsTweak& tweak = {}) {
	return engine::NautilusEngine(makeOptions(backend, tweak));
}

/// What the native oracle threw for the input being checked, if anything; every peer then has to throw the same.
enum class OracleThrow {
	Nothing,
	Arithmetic, // `ArithmeticException`, in the edge-arithmetic mode only (Types.hpp)
	Callee      // `CalleeException`, from Kind::CallMayThrow
};

/// Set by oracleResult, read by runAgainstOracle.
inline OracleThrow& oracleThrow() {
	static thread_local OracleThrow thrown = OracleThrow::Nothing;
	return thrown;
}
inline bool oracleThrew() {
	return oracleThrow() != OracleThrow::Nothing;
}
/// The type of that exception as the playground prints it (tools/playground/runner/tool.cpp), or null.
inline const char* oracleThrowName() {
	switch (oracleThrow()) {
	case OracleThrow::Arithmetic:
		return "ArithmeticException";
	case OracleThrow::Callee:
		return "nautilus::fuzz::CalleeException";
	default:
		return nullptr;
	}
}

/// The number of inputs for which the oracle threw, so that a driver can report that the mode reaches them.
inline uint64_t& oracleThrowCount() {
	static uint64_t count = 0;
	return count;
}

/// Runs the native oracle. An exception ends it: the value returned is then T(), and oracleThrow() says which one it
/// was. What the program had stored by then is in the buffer, and the harness compares it.
template <typename Eval>
auto oracleResult(Eval&& eval) -> decltype(eval()) {
	oracleThrow() = OracleThrow::Nothing;
	try {
		return eval();
	} catch (const OracleArithmeticException&) {
		oracleThrow() = OracleThrow::Arithmetic;
	} catch (const CalleeException&) {
		oracleThrow() = OracleThrow::Callee;
	}
	++oracleThrowCount();
	return {};
}

/// Runs a kernel with @p run and checks the result with @p check. Where the oracle threw, the kernel has to throw the
/// same instead of returning, with the same stores done: a kernel that returns is reported through the exception path
/// of the caller, like one that throws something else, or where the oracle has a value.
template <typename Run, typename Check>
void runAgainstOracle(Run&& run, Check&& check) {
	if (!oracleThrew()) {
		run();
		check();
		return;
	}
	try {
		run();
	} catch (const ArithmeticException&) {
		if (oracleThrow() != OracleThrow::Arithmetic) {
			throw;
		}
		check();
		return;
	} catch (const CalleeException&) {
		if (oracleThrow() != OracleThrow::Callee) {
			throw;
		}
		check();
		return;
	}
	throw std::runtime_error(std::string("the oracle throws ") + oracleThrowName() + ", the kernel returned a value");
}

/// runAgainstOracle, and for a config that promotes once more after the promotion, so a miscompile of tier 1 or a
/// result that changes across the swap is a finding.
template <typename Run, typename Check>
void runAcrossSwap(const Config& config, engine::NautilusEngine& engine, Run&& run, Check&& check) {
	runAgainstOracle(run, check);
	if (config.promotes) {
		engine.waitForPromotions();
		runAgainstOracle(run, check);
	}
}

/// configs() computed once per process. The matrix only depends on the build
/// and on NAUTILUS_FUZZ_BACKENDS, neither of which changes mid-run, so there
/// is no reason to re-read the environment and rebuild the option closures for
/// every one of the (many) inputs a long libFuzzer session executes.
/// How often each optimization that a peer can switch fired, by the name of its statistics counter, summed over the
/// kernels compiled: the drivers report it, because
/// a peer for a pass that never finds anything to change is no test.
inline std::map<std::string, int64_t>& optimizationCounts() {
	static std::map<std::string, int64_t> counts;
	return counts;
}

template <typename Compiled>
void countOptimizations(const Config& config, const Compiled& compiled) {
	if (config.promotes) {
		return;
	}
	const auto statistics = compiled.getStatistics();
	if (statistics == nullptr) {
		return; // interpreted
	}
	for (const auto& [key, value] : *statistics) {
		const bool counted =
		    key.starts_with("asmjit.lowering.") || (key.starts_with("irPasses.") && key.ends_with(".changes"));
		if (const auto* count = std::get_if<int64_t>(&value); counted && count != nullptr) {
			optimizationCounts()[key] += *count;
		}
	}
}

inline const std::vector<Config>& activeConfigs() {
	static const std::vector<Config> cached = [] {
		auto all = configs();
		if (edgeArithmeticMode()) {
			// D10/D11 hold on the backends. The interpreter runs the C++ operators on the host.
			std::erase_if(all, [](const Config& c) { return c.backend == "interpreter"; });
		}
		return all;
	}();
	return cached;
}

/// A single backend disagreeing with the native oracle (or throwing). All
/// value fields are pre-formatted strings (built where the concrete type T
/// is still known, inside the checkOne* functions below) so this struct
/// itself stays type-agnostic across all ten generated domains and every
/// signature shape.
struct Finding {
	std::string backend;
	std::string config; // option-permutation label that disagreed (see configs()), e.g. "no-ir-passes"
	std::string typeName;
	std::string shape; // which signature shape generated this kernel, see below
	std::string program;
	std::vector<std::string> args;
	std::vector<std::string> memory; // shared buffer's initial contents (see Kind::PtrBase, Ast.hpp)
	std::string expected = "";
	std::string got = "";
	bool exception = false;
	std::string what; // exception message, when exception == true
	bool hasParam = false;
};

/// Stable one-line bucket key for a finding, used to deduplicate crash inputs
/// (run-fuzz.sh triage, the weekly workflow's issue titles, --survey). It
/// carries only what identifies the bug class -- never the program text, the
/// arguments, or a buffer address -- and normalizes the parts of an exception
/// message that vary run to run: everything from the first newline on is
/// dropped (RuntimeException appends a stack trace) and every run of digits
/// collapses to `N` (SSA ids such as "Key $123", register numbers, sizes).
inline std::string signature(const Finding& f) {
	std::string key = f.backend + "|" + f.config + "|" + f.typeName + "|" + f.shape + "|";
	if (!f.exception) {
		return key + "mismatch";
	}
	key += "exception: ";
	const std::string firstLine = f.what.substr(0, f.what.find('\n'));
	bool inDigits = false;
	for (char c : firstLine) {
		if (c >= '0' && c <= '9') {
			if (!inDigits) {
				key += 'N';
			}
			inDigits = true;
			continue;
		}
		inDigits = false;
		key += c;
	}
	return key;
}

inline void printMemory(const std::vector<std::string>& memory) {
	std::fprintf(stderr, "memory   : [");
	for (size_t i = 0; i < memory.size(); ++i) {
		std::fprintf(stderr, "%s%s", i == 0 ? "" : ", ", memory[i].c_str());
	}
	std::fprintf(stderr, "]\n");
}

inline void printArgs(const std::vector<std::string>& args) {
	std::fprintf(stderr, "args     : ");
	for (size_t i = 0; i < args.size(); ++i) {
		std::fprintf(stderr, "%sp%zu=%s", i == 0 ? "" : " ", i, args[i].c_str());
	}
	std::fprintf(stderr, "\n");
}

inline void printFinding(const Finding& f) {
	if (f.exception) {
		std::fprintf(stderr, "\n==== Nautilus differential fuzzer: EXCEPTION ====\n");
		std::fprintf(stderr, "backend  : %s\n", f.backend.c_str());
		std::fprintf(stderr, "config   : %s\n", f.config.c_str());
		std::fprintf(stderr, "type     : %s\n", f.typeName.c_str());
		std::fprintf(stderr, "shape    : %s\n", f.shape.c_str());
		std::fprintf(stderr, "program  : %s\n", f.program.c_str());
		printMemory(f.memory);
		std::fprintf(stderr, "what()   : %s\n", f.what.c_str());
		std::fprintf(stderr, "signature: %s\n", signature(f).c_str());
		std::fprintf(stderr, "=================================================\n");
	} else {
		std::fprintf(stderr, "\n==== Nautilus differential fuzzer: MISMATCH ====\n");
		std::fprintf(stderr, "backend  : %s\n", f.backend.c_str());
		std::fprintf(stderr, "config   : %s\n", f.config.c_str());
		std::fprintf(stderr, "type     : %s\n", f.typeName.c_str());
		std::fprintf(stderr, "shape    : %s\n", f.shape.c_str());
		std::fprintf(stderr, "program  : %s\n", f.program.c_str());
		printArgs(f.args);
		printMemory(f.memory);
		std::fprintf(stderr, "expected : %s (native oracle)\n", f.expected.c_str());
		std::fprintf(stderr, "got      : %s\n", f.got.c_str());
		std::fprintf(stderr, "signature: %s\n", signature(f).c_str());
		std::fprintf(stderr, "================================================\n");
	}
	std::fflush(stderr);
}

/// What a kernel left behind: its result and the buffer. Both are compared, so that a store the program does not read
/// again is checked too.
template <typename R, typename T, size_t M>
std::string formatOutcome(R result, const std::array<T, M>& memory) {
	return formatValue<R>(result) + ", memory " + formatArray<T, M>(memory);
}

inline bool astHasParam(const Ast& ast) {
	for (const Node& n : ast.nodes) {
		if (n.kind == Kind::Param) {
			return true;
		}
	}
	return false;
}

/**
 * @brief The kernel-boundary signature space (issue #355).
 *
 * Every generated program's *internal* AST evaluation is always monomorphic
 * in one type T (unchanged from before -- see Ast.hpp/EvalNative.hpp/
 * EvalNautilus.hpp). What varies here is the shape of the `registerFunction`
 * signature the AST is compiled into: how many T-valued parameters
 * Kind::Param may reference (the AST's logical arity, `generate`'s
 * `numParams`), whether the kernel's *declared* parameter list matches that
 * arity 1:1 in type, and what the kernel returns.
 *
 * `registerFunction` needs a compile-time-known std::function, so rather
 * than synthesizing arbitrary signatures at runtime this enumerates a small,
 * bounded menu of concrete shapes and dispatches to them -- one instantiation
 * per (shape, T) pair:
 *
 *   - arity{1,2,3,4}: N T-typed parameters, T-typed return (N in the menu
 *     below). arity3 is the harness's original fixed shape.
 *   - mixed: 3 T-typed logical parameters, but the kernel's first *declared*
 *     parameter is a secondary type S cross-domain from T (int when T is
 *     float, double when T is int -- see MixedSecondaryType), converted to T
 *     immediately at the boundary before joining the AST's T-only argument
 *     domain. Exercises the register-class interleaving between float and
 *     integer parameters at the kernel entry, never reached when every
 *     parameter is uniformly T.
 *   - narrowReturn: 3 T-typed parameters, but the kernel returns a fixed
 *     narrow integer type (int8_t) instead of T -- the AST still evaluates
 *     in T, with the result cast down at the return boundary. Exercises the
 *     narrow-integer-return extension/truncation ABI.
 *   - voidReturn: 3 T-typed parameters, `void` return. The AST's result has
 *     no return-value ABI to compare, so it (and, on the traced side,
 *     whatever Store side effects the AST itself performed) is instead
 *     diffed via the shared buffer's final contents: the computed root value
 *     is explicitly written to the buffer's first slot on both the native
 *     and traced side before the buffer is compared elementwise.
 *
 * All conversions across a type boundary (mixed's incoming parameter,
 * narrowReturn's outgoing return) go through Types.hpp's convertClamped /
 * EvalNautilus.hpp's convertClampedTraced -- the same NaN/out-of-range-safe
 * recipe already used for Kind::Cast, applied once more at the ABI boundary
 * instead of inside the AST -- so every boundary conversion stays
 * well-defined for all input bytes and native/traced parity is guaranteed by
 * construction, not by convention.
 */
inline constexpr uint32_t NUM_SIGNATURE_SHAPES = 7;

template <typename T, int N>
struct ArityTraits;

template <typename T>
struct ArityTraits<T, 1> {
	using Signature = val<T>(val<T*>, val<T>);
};
template <typename T>
struct ArityTraits<T, 2> {
	using Signature = val<T>(val<T*>, val<T>, val<T>);
};
template <typename T>
struct ArityTraits<T, 3> {
	using Signature = val<T>(val<T*>, val<T>, val<T>, val<T>);
};
template <typename T>
struct ArityTraits<T, 4> {
	using Signature = val<T>(val<T*>, val<T>, val<T>, val<T>, val<T>);
};

template <typename T, int N>
using ArityKernelSignature = typename ArityTraits<T, N>::Signature;

/// The raw C++ signature of the arity kernel: `T(T*, T...)` with N values.
template <typename T, int N>
struct ArityRaw;
template <typename T>
struct ArityRaw<T, 1> {
	using Signature = T(T*, T);
};
template <typename T>
struct ArityRaw<T, 2> {
	using Signature = T(T*, T, T);
};
template <typename T>
struct ArityRaw<T, 3> {
	using Signature = T(T*, T, T, T);
};
template <typename T>
struct ArityRaw<T, 4> {
	using Signature = T(T*, T, T, T, T);
};

/// The save/load mode (NAUTILUS_FUZZ_SAVE_LOAD=1, plan M5.5): besides the kernel itself, every config compiles the same
/// kernel as a module, saves it, loads the image on a fresh engine of the same config and runs the loaded code against
/// the same oracle. Off by default: it compiles every kernel twice.
inline bool saveLoadMode() {
	static const bool on = std::getenv("NAUTILUS_FUZZ_SAVE_LOAD") != nullptr;
	return on;
}

#ifdef NAUTILUS_FUZZ_WITH_CACHE
/// The cache mode (NAUTILUS_FUZZ_CACHE=1, plan M5.7): every config also compiles the kernel through the cache plugin,
/// again on the same engine (L0), on a fresh engine under the same key (L1) and under another key (L2 where the
/// backend has native payloads), and runs each result against the oracle.
inline bool cacheMode() {
	static const bool on = std::getenv("NAUTILUS_FUZZ_CACHE") != nullptr;
	return on;
}

/// A new directory for the entries of one kernel: a hit is one of this kernel.
class CacheDirectory {
public:
	CacheDirectory() {
		path_ = (std::filesystem::canonical(std::filesystem::temp_directory_path()) / "nautilus-fuzz-XXXXXX").string();
		if (::mkdtemp(path_.data()) == nullptr) {
			throw std::runtime_error("mkdtemp failed");
		}
	}
	~CacheDirectory() {
		std::error_code ignored;
		std::filesystem::remove_all(path_, ignored);
	}
	CacheDirectory(const CacheDirectory&) = delete;
	CacheDirectory& operator=(const CacheDirectory&) = delete;
	[[nodiscard]] const std::string& path() const {
		return path_;
	}

private:
	std::string path_;
};

/// Compiles @p kernel four times as described at `cacheMode`. @p run runs a compiled module and reports a
/// wrong result under the name of the level. Throws if a storable kernel was not found again.
template <typename Kernel, typename Run>
void checkCaches(const Config& cfg, const Kernel& kernel, const Run& run) {
	const CacheDirectory directory;
	auto options = makeOptions(cfg.backend, cfg.tweak);
	options.setOption("engine.cache.directory", directory.path());
	options.setOption("engine.pointers.buildId", true);
	const auto text = [](const engine::CompiledModule& module, const char* name) -> std::string {
		const auto statistics = module.getStatistics();
		const auto* value = statistics == nullptr ? nullptr : statistics->find(name);
		const auto* string = value == nullptr ? nullptr : std::get_if<std::string>(value);
		return string == nullptr ? "" : *string;
	};
	const auto compile = [&](engine::NautilusEngine& engine, const char* key) {
		auto module = engine.createModule();
		module.setOption("engine.cache.key", std::string(key));
		module.registerFunction("execute", kernel);
		return module.compile();
	};
	const auto expect = [&](const engine::CompiledModule& module, const std::string& level) {
		if (const auto got = text(module, "cache.level"); got != level) {
			throw std::runtime_error("the cache gave '" + got + "' instead of '" + level + "' (l0 " +
			                         text(module, "cache.l0") + ", l1 " + text(module, "cache.l1") + ", l2 " +
			                         text(module, "cache.l2") + ")");
		}
	};
	bool storable = false;
	{
		engine::NautilusEngine engine(cache::createCompiler(options), options);
		auto first = compile(engine, "a");
		run(first, "cache-cold");
		storable = text(first, "cache.payloadIneligible").empty();
		auto second = compile(engine, "");
		expect(second, "L0");
		run(second, "cache-l0");
	}
	if (!storable) {
		return;
	}
	engine::NautilusEngine engine(cache::createCompiler(options), options);
	auto warm = compile(engine, "a");
	expect(warm, "L1");
	run(warm, "cache-l1");
	if (cfg.backend == "mlir") {
		engine::NautilusEngine other(cache::createCompiler(options), options);
		auto structural = compile(other, "b");
#if defined(__linux__) && (defined(__x86_64__) || defined(__aarch64__))
		expect(structural, "L2");
#endif
		run(structural, "cache-l2");
	}
}
#endif
/// The save/load mode's half of a check: compiles @p kernel as a module, saves it, loads the image on a fresh engine of
/// the same config and runs the loaded code. @p Signature is the raw signature of the kernel, @p run receives the
/// loaded function, and @p label, the label a finding of the caller carries, names the mode from here on. Does nothing
/// outside of the mode, for peers without an image (the interpreter) and for the promoting peers,
/// whose tiers are peers of their own.
template <typename Signature, typename Kernel, typename Run, typename Check>
void runReloaded(const Config& config, engine::NautilusEngine& engine, const Kernel& kernel, std::string& label,
                 Run&& run, Check&& check) {
	if (!saveLoadMode() || config.backend == "interpreter" || config.promotes) {
		return;
	}
	label += "+save-load";
	auto module = engine.createModule();
	module.registerFunction("execute", kernel);
	const auto image = saveModule(module.compile());
	auto fresh = makeEngine(config.backend, config.tweak);
	auto loaded = loadModule(fresh, image);
	auto fn = loaded.template getFunction<Signature>("execute");
	runAgainstOracle([&] { run(fn); }, check);
}

#ifdef NAUTILUS_FUZZ_WITH_AOT
/// The ahead-of-time mode (NAUTILUS_FUZZ_AOT=1, docs/plans/nautilus-0.4/21-aot.md §6.1): the kernel of every config of
/// `mlir` is also emitted as an object, and that of every config of `cpp` as C++ source; the system compiler links it,
/// and the result runs against the same oracle.
inline bool aotMode() {
	static const bool on = std::getenv("NAUTILUS_FUZZ_AOT") != nullptr;
	return on;
}
#endif

/// The ahead-of-time mode's part of a check, with the parameters of `runReloaded`. Does nothing outside of the mode,
/// for the other backends, and for a kernel that depends on this process or on an intrinsic without a link name.
template <typename Signature, typename Kernel, typename Run, typename Check>
void runLinked([[maybe_unused]] const Config& config, [[maybe_unused]] const Kernel& kernel,
               [[maybe_unused]] const std::string& configLabel, [[maybe_unused]] std::string& label,
               [[maybe_unused]] Run&& run, [[maybe_unused]] Check&& check) {
#ifdef NAUTILUS_FUZZ_WITH_AOT
	if (!aotMode() || (config.backend != "mlir" && config.backend != "cpp") || config.promotes) {
		return;
	}
	label = configLabel + "+aot";
	auto engine = makeEngine(config.backend, config.tweak);
	testing::nameEveryAddress(engine);
	auto module = engine.createModule();
	module.registerFunction("execute", kernel);
	aot::Emitted emitted;
	try {
		aot::EmitOptions options;
		options.output = config.backend == "cpp" ? aot::EmitOptions::Output::Source : aot::EmitOptions::Output::Object;
		emitted = aot::emit(module.compile(), options);
	} catch (const aot::EmitError& e) {
		for (const auto& diagnostic : e.diagnostics()) {
			if (diagnostic.code != "NAUT-A003" && diagnostic.code != "NAUT-A005") {
				throw;
			}
		}
		return;
	}
	const testing::LinkedModule linked(emitted);
	auto* fn = reinterpret_cast<Signature*>(linked.function("execute"));
	runAgainstOracle([&] { run(fn); }, check);
#endif
}

/// Cross-domain secondary type for the "mixed" shape: a float T pairs with a
/// 32-bit int, an integer T pairs with a double -- always the *other*
/// register class from T, so the mixed parameter genuinely exercises
/// int/float interleaving at the kernel boundary rather than just a
/// different width within the same class.
template <typename T>
using MixedSecondaryType = std::conditional_t<std::is_floating_point_v<T>, int32_t, double>;

template <typename T>
using MixedKernelSignature = val<T>(val<T*>, val<MixedSecondaryType<T>>, val<T>, val<T>);

/// Fixed narrow return type for the narrowReturn shape (see the module
/// comment above); deliberately independent of T; used in the same historical
/// direction (narrow int return) that already produced Call/IndirectCall
/// ABI bugs for `Call` (see README.md "Known findings").
using NarrowReturnType = int8_t;

template <typename T>
using NarrowReturnKernelSignature = val<NarrowReturnType>(val<T*>, val<T>, val<T>, val<T>);

template <typename T>
using VoidReturnKernelSignature = void(val<T*>, val<T>, val<T>, val<T>);

/// arity{1,2,3,4}: N T-typed parameters, T-typed return -- the generalization
/// of the harness's original fixed 3-parameter shape to a small bounded menu
/// of arities (param-count coverage: 1, 2, 3, and >=4 register/stack-passed
/// arguments).
template <typename T, int N>
std::vector<Finding> checkOneArity(ByteReader& reader, bool extended) {
	static_assert(N >= 1 && N <= 4, "arity shape menu only covers N in [1, 4]");
	const Ast ast = generate<T>(reader, static_cast<uint32_t>(N), extended);
	detail::OutlinedFunctions<T> outlined(ast, N);
	const bool hasParam = astHasParam(ast);

	std::array<T, N> args {};
	for (int i = 0; i < N; ++i) {
		args[i] = reader.consume<T>();
	}

	std::array<T, BUFFER_ELEMS> initialMemory {};
	for (int i = 0; i < BUFFER_ELEMS; ++i) {
		initialMemory[i] = reader.consume<T>();
	}
	std::array<T, BUFFER_ELEMS> memory = initialMemory;

	const T expected = oracleResult([&] { return evalNative<T>(ast, args, memory); });
	const std::array<T, BUFFER_ELEMS> expectedMemory = memory;
	const std::string program = toString<T>(ast);
	std::vector<std::string> argStrs;
	argStrs.reserve(N);
	for (T a : args) {
		argStrs.push_back(formatValue<T>(a));
	}
	std::vector<std::string> memoryStrs;
	memoryStrs.reserve(BUFFER_ELEMS);
	for (T v : initialMemory) {
		memoryStrs.push_back(formatValue<T>(v));
	}
	const std::string shapeName = "arity" + std::to_string(N);

	std::vector<Finding> findings;
	for (const auto& cfg : activeConfigs()) {
		std::string label = cfg.label;
		try {
			auto engine = makeEngine(cfg.backend, cfg.tweak);
			std::function<ArityKernelSignature<T, N>> kernel = [&ast, &outlined](val<T*> mem, auto... a) {
				TracedArgs<T, static_cast<std::size_t>(N)> traced {a...};
				return evalNautilus<T>(ast, mem, traced, &outlined);
			};
			captureReproducer(cfg, kernel, initialMemory, std::tuple_cat(args), expected, oracleThrowName());
			auto compiled = engine.registerFunction(kernel);
			countOptimizations(cfg, compiled);
			T got {};
			const auto run = [&](const auto& fn) {
				memory = initialMemory;
				got = [&]<std::size_t... Is>(std::index_sequence<Is...>) {
					return fn(memory.data(), args[Is]...);
				}(std::make_index_sequence<static_cast<std::size_t>(N)> {});
			};
			const auto check = [&] {
				if (!valuesEqual<T>(got, expected) || !arraysEqual<T, BUFFER_ELEMS>(memory, expectedMemory)) {
					findings.push_back({cfg.backend, label, typeSuffix<T>(), shapeName, program, argStrs, memoryStrs,
					                    formatOutcome(expected, expectedMemory), formatOutcome(got, memory), false, "",
					                    hasParam});
				}
			};
			runAcrossSwap(cfg, engine, [&] { run(compiled); }, check);
			runReloaded<typename ArityRaw<T, N>::Signature>(cfg, engine, kernel, label, run, check);
			runLinked<typename ArityRaw<T, N>::Signature>(cfg, kernel, cfg.label, label, run, check);
#ifdef NAUTILUS_FUZZ_WITH_CACHE
			if (cacheMode() && !oracleThrew() && cfg.backend != "interpreter" && !cfg.promotes) {
				checkCaches(cfg, kernel, [&](engine::CompiledModule& module, const std::string& level) {
					auto fn = module.template getFunction<typename ArityRaw<T, N>::Signature>("execute");
					memory = initialMemory;
					const T cached = [&]<std::size_t... Is>(std::index_sequence<Is...>) {
						return fn(memory.data(), args[Is]...);
					}(std::make_index_sequence<static_cast<std::size_t>(N)> {});
					if (!valuesEqual<T>(cached, expected)) {
						findings.push_back({cfg.backend, cfg.label + "+" + level, typeSuffix<T>(), shapeName, program,
						                    argStrs, memoryStrs, formatValue<T>(expected), formatValue<T>(cached),
						                    false, "", hasParam});
					}
				});
			}
#endif
		} catch (const std::exception& e) {
			findings.push_back({cfg.backend, label, typeSuffix<T>(), shapeName, program, argStrs, memoryStrs, "", "",
			                    true, e.what(), hasParam});
		}
	}
	return findings;
}

/// mixed: 3 logical T parameters, but the kernel's first declared parameter
/// is MixedSecondaryType<T> and gets converted to T immediately at the
/// boundary (both natively and traced) before joining the AST's T-only
/// argument domain -- see the module comment above.
template <typename T>
std::vector<Finding> checkOneMixed(ByteReader& reader, bool extended) {
	using S = MixedSecondaryType<T>;
	constexpr int N = 3;
	const Ast ast = generate<T>(reader, N, extended);
	detail::OutlinedFunctions<T> outlined(ast, N);
	const bool hasParam = astHasParam(ast);

	const S secondaryRaw = reader.consume<S>();
	const T arg1 = reader.consume<T>();
	const T arg2 = reader.consume<T>();
	std::array<T, N> args {convertClamped<S, T>(secondaryRaw), arg1, arg2};

	std::array<T, BUFFER_ELEMS> initialMemory {};
	for (int i = 0; i < BUFFER_ELEMS; ++i) {
		initialMemory[i] = reader.consume<T>();
	}
	std::array<T, BUFFER_ELEMS> memory = initialMemory;

	const T expected = oracleResult([&] { return evalNative<T>(ast, args, memory); });
	const std::array<T, BUFFER_ELEMS> expectedMemory = memory;
	const std::string program = toString<T>(ast);
	const std::vector<std::string> argStrs {formatValue<S>(secondaryRaw), formatValue<T>(arg1), formatValue<T>(arg2)};
	std::vector<std::string> memoryStrs;
	memoryStrs.reserve(BUFFER_ELEMS);
	for (T v : initialMemory) {
		memoryStrs.push_back(formatValue<T>(v));
	}

	std::vector<Finding> findings;
	for (const auto& cfg : activeConfigs()) {
		std::string label = cfg.label;
		try {
			auto engine = makeEngine(cfg.backend, cfg.tweak);
			std::function<MixedKernelSignature<T>> kernel = [&ast, &outlined](val<T*> mem, val<S> p0, val<T> p1,
			                                                                  val<T> p2) {
				TracedArgs<T, N> traced {convertClampedTraced<S, T>(p0), p1, p2};
				return evalNautilus<T>(ast, mem, traced, &outlined);
			};
			captureReproducer(cfg, kernel, initialMemory, std::tuple(secondaryRaw, arg1, arg2), expected,
			                  oracleThrowName());
			auto compiled = engine.registerFunction(kernel);
			countOptimizations(cfg, compiled);
			T got {};
			const auto run = [&](const auto& fn) {
				memory = initialMemory;
				got = fn(memory.data(), secondaryRaw, arg1, arg2);
			};
			const auto check = [&] {
				if (!valuesEqual<T>(got, expected) || !arraysEqual<T, BUFFER_ELEMS>(memory, expectedMemory)) {
					findings.push_back({cfg.backend, label, typeSuffix<T>(), "mixed", program, argStrs, memoryStrs,
					                    formatOutcome(expected, expectedMemory), formatOutcome(got, memory), false, "",
					                    hasParam});
				}
			};
			runAcrossSwap(cfg, engine, [&] { run(compiled); }, check);
			runReloaded<T(T*, S, T, T)>(cfg, engine, kernel, label, run, check);
			runLinked<T(T*, S, T, T)>(cfg, kernel, cfg.label, label, run, check);
		} catch (const std::exception& e) {
			findings.push_back({cfg.backend, label, typeSuffix<T>(), "mixed", program, argStrs, memoryStrs, "", "",
			                    true, e.what(), hasParam});
		}
	}
	return findings;
}

/// narrowReturn: 3 T-typed parameters; the kernel returns NarrowReturnType
/// instead of T. The AST still evaluates in T -- only the final result is
/// cast down at the return boundary, on both the native and traced side.
template <typename T>
std::vector<Finding> checkOneNarrowReturn(ByteReader& reader, bool extended) {
	constexpr int N = 3;
	const Ast ast = generate<T>(reader, N, extended);
	detail::OutlinedFunctions<T> outlined(ast, N);
	const bool hasParam = astHasParam(ast);

	std::array<T, N> args {};
	for (int i = 0; i < N; ++i) {
		args[i] = reader.consume<T>();
	}

	std::array<T, BUFFER_ELEMS> initialMemory {};
	for (int i = 0; i < BUFFER_ELEMS; ++i) {
		initialMemory[i] = reader.consume<T>();
	}
	std::array<T, BUFFER_ELEMS> memory = initialMemory;

	const T rawExpected = oracleResult([&] { return evalNative<T>(ast, args, memory); });
	const NarrowReturnType expected = convertClamped<T, NarrowReturnType>(rawExpected);
	const std::array<T, BUFFER_ELEMS> expectedMemory = memory;
	const std::string program = toString<T>(ast);
	std::vector<std::string> argStrs;
	argStrs.reserve(N);
	for (T a : args) {
		argStrs.push_back(formatValue<T>(a));
	}
	std::vector<std::string> memoryStrs;
	memoryStrs.reserve(BUFFER_ELEMS);
	for (T v : initialMemory) {
		memoryStrs.push_back(formatValue<T>(v));
	}

	std::vector<Finding> findings;
	for (const auto& cfg : activeConfigs()) {
		std::string label = cfg.label;
		try {
			auto engine = makeEngine(cfg.backend, cfg.tweak);
			std::function<NarrowReturnKernelSignature<T>> kernel = [&ast, &outlined](val<T*> mem, val<T> a, val<T> b,
			                                                                         val<T> c) {
				TracedArgs<T, N> traced {a, b, c};
				TracedValue<T> result = evalNautilus<T>(ast, mem, traced, &outlined);
				return convertClampedTraced<T, NarrowReturnType>(result);
			};
			captureReproducer(cfg, kernel, initialMemory, std::tuple_cat(args), expected, oracleThrowName());
			auto compiled = engine.registerFunction(kernel);
			countOptimizations(cfg, compiled);
			NarrowReturnType got {};
			const auto run = [&](const auto& fn) {
				memory = initialMemory;
				got = fn(memory.data(), args[0], args[1], args[2]);
			};
			const auto check = [&] {
				if (!valuesEqual<NarrowReturnType>(got, expected) ||
				    !arraysEqual<T, BUFFER_ELEMS>(memory, expectedMemory)) {
					findings.push_back({cfg.backend, label, typeSuffix<T>(), "narrowReturn", program, argStrs,
					                    memoryStrs, formatOutcome(expected, expectedMemory), formatOutcome(got, memory),
					                    false, "", hasParam});
				}
			};
			runAcrossSwap(cfg, engine, [&] { run(compiled); }, check);
			runReloaded<NarrowReturnType(T*, T, T, T)>(cfg, engine, kernel, label, run, check);
			runLinked<NarrowReturnType(T*, T, T, T)>(cfg, kernel, cfg.label, label, run, check);
		} catch (const std::exception& e) {
			findings.push_back({cfg.backend, label, typeSuffix<T>(), "narrowReturn", program, argStrs, memoryStrs, "",
			                    "", true, e.what(), hasParam});
		}
	}
	return findings;
}

/// voidReturn: 3 T-typed parameters, `void` return -- a Store-only kernel.
/// The AST's computed root value has no return-value ABI to exercise, so it
/// is explicitly written to the buffer's first slot on both the native and
/// traced side (in addition to whatever Store side effects the AST itself
/// performs), and the whole buffer is diffed elementwise instead of a scalar
/// return.
template <typename T>
std::vector<Finding> checkOneVoidReturn(ByteReader& reader, bool extended) {
	constexpr int N = 3;
	const Ast ast = generate<T>(reader, N, extended);
	detail::OutlinedFunctions<T> outlined(ast, N);
	const bool hasParam = astHasParam(ast);

	std::array<T, N> args {};
	for (int i = 0; i < N; ++i) {
		args[i] = reader.consume<T>();
	}

	std::array<T, BUFFER_ELEMS> initialMemory {};
	for (int i = 0; i < BUFFER_ELEMS; ++i) {
		initialMemory[i] = reader.consume<T>();
	}
	std::array<T, BUFFER_ELEMS> memory = initialMemory;

	const T rootValue = oracleResult([&] { return evalNative<T>(ast, args, memory); });
	if (!oracleThrew()) {
		memory[0] = rootValue;
	}
	const std::array<T, BUFFER_ELEMS> expectedMemory = memory;

	const std::string program = toString<T>(ast);
	std::vector<std::string> argStrs;
	argStrs.reserve(N);
	for (T a : args) {
		argStrs.push_back(formatValue<T>(a));
	}
	std::vector<std::string> memoryStrs;
	memoryStrs.reserve(BUFFER_ELEMS);
	for (T v : initialMemory) {
		memoryStrs.push_back(formatValue<T>(v));
	}

	std::vector<Finding> findings;
	for (const auto& cfg : activeConfigs()) {
		std::string label = cfg.label;
		try {
			auto engine = makeEngine(cfg.backend, cfg.tweak);
			std::function<VoidReturnKernelSignature<T>> kernel = [&ast, &outlined](val<T*> mem, val<T> a, val<T> b,
			                                                                       val<T> c) {
				TracedArgs<T, N> traced {a, b, c};
				TracedValue<T> result = evalNautilus<T>(ast, mem, traced, &outlined);
				*mem = result;
			};
			captureReproducer(cfg, kernel, initialMemory, std::tuple_cat(args), expectedMemory, oracleThrowName());
			auto compiled = engine.registerFunction(kernel);
			countOptimizations(cfg, compiled);
			const auto run = [&](const auto& fn) {
				memory = initialMemory;
				fn(memory.data(), args[0], args[1], args[2]);
			};
			const auto check = [&] {
				if (!arraysEqual<T, BUFFER_ELEMS>(memory, expectedMemory)) {
					findings.push_back({cfg.backend, label, typeSuffix<T>(), "voidReturn", program, argStrs, memoryStrs,
					                    formatArray<T, BUFFER_ELEMS>(expectedMemory),
					                    formatArray<T, BUFFER_ELEMS>(memory), false, "", hasParam});
				}
			};
			runAcrossSwap(cfg, engine, [&] { run(compiled); }, check);
			runReloaded<void(T*, T, T, T)>(cfg, engine, kernel, label, run, check);
			runLinked<void(T*, T, T, T)>(cfg, kernel, cfg.label, label, run, check);
		} catch (const std::exception& e) {
			findings.push_back({cfg.backend, label, typeSuffix<T>(), "voidReturn", program, argStrs, memoryStrs, "", "",
			                    true, e.what(), hasParam});
		}
	}
	return findings;
}

/// Dispatch a single input, at a fixed concrete type T, to the signature
/// shape selected by `shape % NUM_SIGNATURE_SHAPES`. `reader` continues from
/// wherever the caller (checkOne) left off, so the whole pipeline -- type
/// selection, shape selection, AST generation, arg generation -- is one
/// linear, deterministic pass over a single buffer.
///
/// bool is restricted to arity{1,2,3,4}/voidReturn: "mixed"/"narrowReturn"
/// both convert across a type boundary via a real traced Cast (Types.hpp's
/// convertClamped / EvalNautilus.hpp's convertClampedTraced), and every
/// backend's Cast lowering only ever supported casts among the original ten
/// numeric types (bool never participated in Kind::Cast either -- see
/// BOOL_KINDS in Ast.hpp) -- so a bool<->double (mixed) or bool<->int8
/// (narrowReturn) boundary cast throws in tbc. Skipping these two shapes
/// for bool avoids exercising a Cast target/source the backends were never
/// built to support, the same reasoning that already excludes Kind::Cast
/// from BOOL_KINDS.
template <typename T>
std::vector<Finding> checkOneTyped(ByteReader& reader, uint32_t shape, bool extended) {
	if constexpr (std::is_same_v<T, bool>) {
		constexpr uint32_t kBoolShapeCount = 5; // arity1, arity2, arity3, arity4, voidReturn
		switch (shape % kBoolShapeCount) {
		case 0:
			return checkOneArity<T, 1>(reader, extended);
		case 1:
			return checkOneArity<T, 2>(reader, extended);
		case 2:
			return checkOneArity<T, 3>(reader, extended);
		case 3:
			return checkOneArity<T, 4>(reader, extended);
		default:
			return checkOneVoidReturn<T>(reader, extended);
		}
	} else {
		switch (shape % NUM_SIGNATURE_SHAPES) {
		case 0:
			return checkOneArity<T, 1>(reader, extended);
		case 1:
			return checkOneArity<T, 2>(reader, extended);
		case 2:
			return checkOneArity<T, 3>(reader, extended);
		case 3:
			return checkOneArity<T, 4>(reader, extended);
		case 4:
			return checkOneMixed<T>(reader, extended);
		case 5:
			return checkOneNarrowReturn<T>(reader, extended);
		default:
			return checkOneVoidReturn<T>(reader, extended);
		}
	}
}

/// Enum-domain differential check, the counterpart of checkOneTyped<T> for the generator and the evaluators of enums.
/// @p Element is the type of the buffer: the underlying type of @p E in the original grammar, @p E in the extended one.
template <typename E, typename Element>
std::vector<Finding> checkOneEnum(ByteReader& reader, bool extended) {
	using Underlying = std::underlying_type_t<E>;
	const Ast ast = generateEnumAst<E>(reader, extended);
	const bool hasParam = astHasParam(ast);

	std::array<E, ENUM_NUM_PARAMS> args {};
	for (uint32_t i = 0; i < ENUM_NUM_PARAMS; ++i) {
		args[i] = reader.consume<E>();
	}

	std::array<Element, BUFFER_ELEMS> initialMemory {};
	std::array<Underlying, BUFFER_ELEMS> initialUnderlying {}; // for the reproducer
	for (int i = 0; i < BUFFER_ELEMS; ++i) {
		initialMemory[i] = reader.consume<Element>();
		initialUnderlying[i] = static_cast<Underlying>(initialMemory[i]);
	}
	std::array<Element, BUFFER_ELEMS> memory = initialMemory;

	const E expected = oracleResult([&] { return evalNativeEnum<E, Element>(ast, args, memory); });
	const std::array<Element, BUFFER_ELEMS> expectedMemory = memory;
	const std::string program = toString<E>(ast);
	std::vector<std::string> argStrs;
	argStrs.reserve(ENUM_NUM_PARAMS);
	for (E a : args) {
		argStrs.push_back(formatValue<E>(a));
	}
	std::vector<std::string> memoryStrs;
	memoryStrs.reserve(BUFFER_ELEMS);
	for (Element v : initialMemory) {
		memoryStrs.push_back(formatValue<Element>(v));
	}

	std::vector<Finding> findings;
	for (const auto& cfg : activeConfigs()) {
		std::string label = cfg.label;
		try {
			auto engine = makeEngine(cfg.backend, cfg.tweak);
			// The kernel returns val<Underlying>, not val<E>: unlike
			// every other domain here, val<E>::raw_type (Underlying) is
			// NOT E itself (val_enum.hpp), so registerFunction's
			// interpreter path -- which any_casts the stored std::function to
			// a type built from val<raw_type> -- can't recover a function
			// that literally returns val<E>. Converting at the kernel's
			// outer boundary (the same val<enum> -> val<underlying> conversion
			// Store already uses) keeps that any_cast's type consistent.
			std::function<val<Underlying>(val<Element*>, val<E>, val<E>, val<E>)> kernel =
			    [&ast](val<Element*> mem, val<E> a, val<E> b, val<E> c) {
				    TracedArgs<E, ENUM_NUM_PARAMS> traced {a, b, c};
				    val<E> result = evalNautilusEnum<E, Element>(ast, mem, traced);
				    return static_cast<val<Underlying>>(result);
			    };
			captureReproducer(cfg, kernel, initialUnderlying, std::tuple_cat(args), expected, oracleThrowName());
			auto compiled = engine.registerFunction(kernel);
			countOptimizations(cfg, compiled);
			E got {};
			const auto run = [&](const auto& fn) {
				memory = initialMemory;
				got = static_cast<E>(fn(memory.data(), args[0], args[1], args[2]));
			};
			const auto check = [&] {
				if (!valuesEqual<E>(got, expected) || !arraysEqual<Element, BUFFER_ELEMS>(memory, expectedMemory)) {
					findings.push_back({cfg.backend, label, typeSuffix<E>(), "arity3", program, argStrs, memoryStrs,
					                    formatOutcome(expected, expectedMemory), formatOutcome(got, memory), false, "",
					                    hasParam});
				}
			};
			runAcrossSwap(cfg, engine, [&] { run(compiled); }, check);
			runReloaded<Underlying(Element*, E, E, E)>(cfg, engine, kernel, label, run, check);
			runLinked<Underlying(Element*, E, E, E)>(cfg, kernel, cfg.label, label, run, check);
		} catch (const std::exception& e) {
			findings.push_back({cfg.backend, label, typeSuffix<E>(), "arity3", program, argStrs, memoryStrs, "", "",
			                    true, e.what(), hasParam});
		}
	}
	return findings;
}

#ifdef NAUTILUS_FUZZ_GPU
/// The check of the GPU mode, which replaces the one below (plugins/gpu/test/fuzz/GpuHarness.hpp).
std::vector<Finding> checkOneGpu(const uint8_t* data, size_t size);
#endif

/// Pick one of the twelve root domains and (for every domain except enum,
/// which keeps its own fixed shape -- see checkOneEnum) one of the signature
/// shapes from the first two bytes of the buffer, then dispatch into the
/// matching check, passing the same reader along so determinism/replay is
/// preserved end to end. TypeId::Enum is handled directly (checkOneEnum, not
/// checkOneTyped<T> -- see dispatchRootType in Types.hpp for why); every
/// other domain, including bool, goes through dispatchRootType into
/// checkOneTyped<T>. A first byte of EXTENDED_GRAMMAR or more draws the program
/// from the extended grammar (Ast::extended); the inputs below it decode as they
/// did before that grammar existed.
inline std::vector<Finding> checkOne(const uint8_t* data, size_t size) {
#ifdef NAUTILUS_FUZZ_GPU
	return checkOneGpu(data, size);
#else
	ByteReader reader(data, size);
	const uint8_t first = reader.byte();
	const bool extended = first >= EXTENDED_GRAMMAR;
	const TypeId ty = ROOT_TYPES[(extended ? first - EXTENDED_GRAMMAR : first) % std::size(ROOT_TYPES)];
	if (ty == TypeId::Enum && !extended) {
		return checkOneEnum<FuzzEnum, std::underlying_type_t<FuzzEnum>>(reader, false);
	}
	const uint32_t shape = reader.byte();
	if (ty != TypeId::Enum) {
		return dispatchRootType(ty, [&]<typename T>() { return checkOneTyped<T>(reader, shape, extended); });
	}
	switch (shape % 3) { // the enum domain has one signature shape, and three enums in the extended grammar
	case 0:
		return checkOneEnum<FuzzEnum, FuzzEnum>(reader, true);
	case 1:
		return checkOneEnum<FuzzEnumU8, FuzzEnumU8>(reader, true);
	default:
		return checkOneEnum<FuzzEnumI64, FuzzEnumI64>(reader, true);
	}
#endif
}

/// Pre-existing, already-diagnosed findings that every driver tolerates so a
/// known, tracked bug does not mask new ones: without this, a long libFuzzer
/// sweep stops at the first input reaching a known bug and never gets to
/// anything else. See README.md "Known findings" for the write-up of each
/// entry, and ReplayMain.cpp for the history of the entries since removed.
/// Only exceptions are ever tolerated -- a value mismatch never is.
///
/// There are currently no open entries. To add one, match the exception's
/// message on prefix: RuntimeException
/// (nautilus/exceptions/RuntimeException.cpp) appends a full stack trace.
///
/// Setting NAUTILUS_FUZZ_STRICT=1 disables the filter, e.g. to reproduce or
/// minimize a known finding, or to check whether one has been fixed.
inline bool isKnownFinding(const Finding& f) {
	static const bool strict = [] {
		const char* env = std::getenv("NAUTILUS_FUZZ_STRICT");
		return env != nullptr && std::string(env) == "1";
	}();
	if (strict || !f.exception) {
		return false;
	}
	// No open entries; add `f.what.starts_with("<message prefix>")` checks here.
	return false;
}

/// libFuzzer behavior: abort (so the input is captured as a reproducer) on the
/// first backend that disagrees or throws, skipping known findings (see
/// isKnownFinding).
inline void runOne(const uint8_t* data, size_t size) {
	for (const Finding& finding : checkOne(data, size)) {
		if (!isKnownFinding(finding)) {
			printFinding(finding);
			attachReproducer(finding.backend, finding.config, signature(finding), finding.program);
			std::abort();
		}
	}
	discardReproducer();
}

} // namespace nautilus::fuzz
