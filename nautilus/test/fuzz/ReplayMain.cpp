#include "Harness.hpp"
#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <vector>

// A libFuzzer-free driver for the same differential check. Useful where the
// libFuzzer runtime is unavailable (non-Clang toolchains, CI smoke jobs) and
// for replaying a saved crash input.
//
// Usage:
//   nautilus-fuzz-replay <path> [<path> ...]   replay specific input(s); a
//                                              directory replays every regular
//                                              file in it (e.g. corpus/)
//   nautilus-fuzz-replay                       run a built-in deterministic
//                                              corpus of N pseudo-random inputs
//                                              (N = NAUTILUS_FUZZ_ITERATIONS env
//                                              var if set, else 2000)
//   nautilus-fuzz-replay --survey [N [SEED]]   run N inputs without aborting and
//                                              print findings bucketed by
//                                              signature (see Harness.hpp); another
//                                              SEED gives other inputs
//
// Any mismatch aborts with a full report (see Harness.hpp), so this also works
// as a self-checking smoke test: exit 0 means every generated program agreed
// across all backends and the interpreter. Like the libFuzzer driver, a small,
// fixed set of pre-existing, already-diagnosed findings is tolerated (see
// isKnownFinding in Harness.hpp and README.md "Known findings";
// NAUTILUS_FUZZ_STRICT=1 turns that off); anything else aborts immediately.

namespace {

// Deterministic xorshift so the built-in corpus is fully reproducible.
uint64_t rngState = 0x9e3779b97f4a7c15ull;
uint64_t nextRand() {
	rngState ^= rngState << 13;
	rngState ^= rngState >> 7;
	rngState ^= rngState << 17;
	return rngState;
}

std::vector<uint8_t> readFile(const char* path) {
	std::ifstream in(path, std::ios::binary);
	return std::vector<uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

/// Little-endian byte patterns of the same boundary/edge-case constants
/// enumerated in fuzz/dictionary (issue #359): this libFuzzer-free driver's
/// built-in corpus has no `-dict` equivalent, so `randomBuffer()` below
/// splices a few of these directly into its otherwise-uniform-random bytes
/// -- reproducing, deterministically, the same "make INT_MIN/-1/NaN/+-0.0/
/// power-of-two constants reachable instead of only-by-chance" effect the
/// dictionary gives `nautilus-fuzz`'s coverage-guided mutator. Computed
/// once; see fuzz/dictionary's header comment for why these bytes are
/// stable (plain `std::numeric_limits<T>` memcpy'd little-endian, exactly
/// `ByteReader::consume<T>()`'s layout).
const std::vector<std::vector<uint8_t>>& boundaryPatterns() {
	static const std::vector<std::vector<uint8_t>> patterns = [] {
		std::vector<std::vector<uint8_t>> pats;
		auto add = [&](auto v) {
			using T = decltype(v);
			std::vector<uint8_t> p(sizeof(T));
			std::memcpy(p.data(), &v, sizeof(T));
			pats.push_back(std::move(p));
		};
		add(std::numeric_limits<int8_t>::min());
		add(std::numeric_limits<int8_t>::max());
		add(int8_t(-1));
		add(std::numeric_limits<int16_t>::min());
		add(std::numeric_limits<int16_t>::max());
		add(std::numeric_limits<int32_t>::min());
		add(std::numeric_limits<int32_t>::max());
		add(std::numeric_limits<int64_t>::min());
		add(std::numeric_limits<int64_t>::max());
		add(std::numeric_limits<uint32_t>::max());
		add(std::numeric_limits<uint64_t>::max());
		add(0.0f);
		add(-0.0f);
		add(std::numeric_limits<float>::quiet_NaN());
		add(std::numeric_limits<float>::infinity());
		add(0.0);
		add(-0.0);
		add(std::numeric_limits<double>::quiet_NaN());
		add(std::numeric_limits<double>::infinity());
		return pats;
	}();
	return patterns;
}

std::vector<uint8_t> randomBuffer() {
	// 256, not the original 96/128/160: on top of the type-select byte, the
	// signature-shape-select byte (Harness.hpp's NUM_SIGNATURE_SHAPES menu --
	// param count, mixed-type params, narrow/void returns), the Cast
	// target-type byte, and Loop/LoopIndex/LoopAcc kind-selection, the memory
	// domain (Load/Store/PtrToInt/Ptr-comparisons, each drawing a
	// pointer-domain subexpression) now consumes its own kind-selection
	// bytes, and after AST generation every input additionally pays for
	// BUFFER_ELEMS*sizeof(T) bytes of initial buffer contents (up to 8*8=64
	// bytes for i64/f64) on top of the shape's own arg count (1-3 T-typed
	// args, depending on shape). A larger buffer keeps tree richness -- and
	// the odds of generating a nontrivial Load/Store/pointer comparison --
	// comparable to before.
	const size_t len = nextRand() % 256;
	std::vector<uint8_t> buf(len);
	for (size_t i = 0; i < len; ++i) {
		buf[i] = static_cast<uint8_t>(nextRand());
	}
	// ~1 in 4 inputs additionally get 1-3 boundary-constant byte patterns
	// spliced in at random offsets (overwriting, not resizing, so this never
	// changes the byte budget the rest of generation sees) -- see
	// boundaryPatterns() above. Purely a bias on which bytes land where a
	// Kind::Const leaf (or anything else) happens to read them from; still
	// fully deterministic (same nextRand() stream as everything else here).
	if (!buf.empty() && nextRand() % 4 == 0) {
		const auto& patterns = boundaryPatterns();
		const int injections = 1 + static_cast<int>(nextRand() % 3);
		for (int k = 0; k < injections; ++k) {
			const auto& pattern = patterns[nextRand() % patterns.size()];
			const size_t offset = nextRand() % buf.size();
			for (size_t i = 0; i < pattern.size() && offset + i < buf.size(); ++i) {
				buf[offset + i] = pattern[i];
			}
		}
	}
	return buf;
}

// Known findings are tolerated by every driver through
// nautilus::fuzz::isKnownFinding (Harness.hpp), which lists the open entries;
// `--survey` still buckets each occurrence by
// backend/type/exception text so they stay individually visible. The entries
// below have since been fixed and removed from that list -- the smoke corpus
// now actively guards against their recurrence.
//
// Finding "Key $N does not exists in frame." is no longer tolerated: a
// Frame<K,V> (compiler/Frame.hpp) lookup miss for an SSA value merged across
// two Kind::If arms nested inside a Kind::Call argument. It no longer
// reproduces -- not in the smoke corpus, a 2000-input survey, or a strict
// coverage-guided session -- and its shape is pinned on every backend by
// ifMergedValueAsCallArg/twoIfMergedValuesAsCallArgs in
// RunctimeCallFunctions.hpp.
//
// Finding "Invalid trace. This is maybe caused by a constant loop." is no
// longer tolerated (issue #381): Tag identity is a raw
// __builtin_return_address chain (TagRecorder.cpp) that depends only on the
// *sequence of call sites* used to reach a traced operation -- not on which
// logical operation it is, so it cannot distinguish two logically-unrelated
// operations reached through an identical call-stack shape. The root cause
// was not in the core tracer, though: `evalNautilusCall`'s own
// argument-evaluation loop (EvalNautilus.hpp) used a plain `int` counter --
//   for (int i = 0; i < callDesc.arity; ++i) {
//       v[i] = evalNautilusGeneric<T>(ast, n.kid[vStart + i], args, ctx);
//   }
// -- to drive repeated evalNautilusGeneric()/invoke() calls through one
// shared, non-inlined call site, e.g. for a Kind::Call node's own arguments
// (themselves potentially nested Kind::Call nodes targeting different
// callees, or same-shaped sibling Kind::Const leaves). Nautilus's only
// sanctioned trace-time-unrolled-loop constructs are `val<T>` (a real runtime
// loop) and `static_val<T>`/`static_iterable` (trace-time unrolled, folding
// the loop counter into the tracer's Snapshot hash on every step precisely to
// keep repeated call sites distinguishable -- see docs/loops.md and
// docs/static-val.md); a plain `int` counter here fell outside that contract.
// Fixed by switching the loop counter to `static_val<int>`, matching every
// other trace-time-unrolled loop already in this evaluator (e.g. the
// StaticLoop handling a few cases up); the smoke corpus now actively guards
// against its recurrence.
//
// Finding "Invalid trace: no Return operation was recorded." is no longer
// tolerated either (issue #382): TraceContext::traceAssignment's generic
// tag-collision handling treated *any* tag match as a genuine control-flow
// re-entry, but Tag identity is purely a call-stack return-address chain
// (TagRecorder.cpp) plus the alive-variable footprint -- it says nothing
// about which variable is being assigned. Two structurally-identical
// sibling call arguments (e.g. `sum3(0, x, 0)`, both literal-zero) evaluated
// by the same argument-evaluation loop reach the identical tag while
// assigning *different* targets (two different array slots), which was
// wrongly folded into a bogus control-flow merge -- discarding every
// operation traced afterwards, including the call and the return. Fixed in
// TraceContext.cpp by comparing the target ref against the operation
// already recorded at that tag: a mismatch means the collision is
// coincidental, not a real revisit, so the assignment is now recorded
// normally instead of merged, mirroring how traceCopy already reconciles
// instead of merging when a repeated call site's source legitimately
// differs (issue #95/#384). The smoke corpus now actively guards against
// its recurrence.
//
// Finding 5 ("verification of MLIR module failed!") is no longer tolerated: it
// was a default-constructed `val<bool>` carrying an `i32` trace stamp (its
// initial `false` was seeded via an `int` literal, `traceConstant(0)`), which
// reached MLIRLoweringProvider's `cf.cond_br` as a non-`i1` operand and made
// MLIR's own verifier reject the module. Fixed in val_bool.hpp (issue #377) by
// stamping the default state `Type::b`; the smoke corpus now actively guards
// against its recurrence.
//
// Finding 4 ("std::get: wrong index for variant") is no longer tolerated
// either: traceConstant/traceCopy's globalTagMap-collision branch (added for
// issue #95) folds a primary operation plus a same-tagged reconciliation
// ASSIGN into a single call, but TraceContext::follow() only ever
// consumed one recorded operation per call when replaying that call site on
// a later symbolic-execution iteration -- desynchronizing the replay cursor
// from the recorded operation stream as soon as it stepped over such a pair,
// corrupting every operation after it in the block. Fixed in
// TraceContext.cpp (issue #384) by having follow() recognize the
// reconciliation ASSIGN by its shared tag and transparently skip it; the
// smoke corpus now actively guards against its recurrence.

// Default corpus size for the PR-gate smoke run. Overridable via
// NAUTILUS_FUZZ_ITERATIONS so the same deterministic driver can also serve a
// much larger, e.g. weekly, sweep without a source change.
constexpr int DEFAULT_ITERATIONS = 2000;

int iterationCount() {
	const char* env = std::getenv("NAUTILUS_FUZZ_ITERATIONS");
	if (env == nullptr) {
		return DEFAULT_ITERATIONS;
	}
	const int parsed = std::atoi(env);
	return parsed > 0 ? parsed : DEFAULT_ITERATIONS;
}

// How often the optimizations under test fired; a 0 means that the peer for it tested nothing.
void printOptimizationCounts() {
	std::printf("optimizations applied:");
	for (const auto& [name, count] : nautilus::fuzz::optimizationCounts()) {
		std::printf(" %s=%lld", name.c_str(), static_cast<long long>(count));
	}
	std::printf("\n");
}

int builtinCorpus() {
	const int iterations = iterationCount();
	int toleratedFindings = 0;
	for (int it = 0; it < iterations; ++it) {
		const std::vector<uint8_t> buf = randomBuffer();
		for (const auto& finding : nautilus::fuzz::checkOne(buf.data(), buf.size())) {
			if (!nautilus::fuzz::isKnownFinding(finding)) {
				nautilus::fuzz::printFinding(finding);
				nautilus::fuzz::attachReproducer(finding.backend, finding.config, nautilus::fuzz::signature(finding),
				                                 finding.program);
				std::abort();
			}
			++toleratedFindings;
		}
		nautilus::fuzz::discardReproducer();
		if ((it + 1) % 200 == 0) {
			std::printf("  ... %d/%d inputs agreed across all backends\n", it + 1, iterations);
		}
	}
	std::printf("OK: %d generated programs agreed across all backends + interpreter", iterations);
	if (nautilus::fuzz::edgeArithmeticMode()) {
		// the interpreter and the 0.3 peers are left out of this mode (Harness.hpp, activeConfigs)
		std::printf(" [edge arithmetic: the interpreter and the 0.3 peers left out; %llu programs threw "
		            "ArithmeticException on every peer, as the oracle expects]",
		            static_cast<unsigned long long>(nautilus::fuzz::oracleThrowCount()));
	}
	if (toleratedFindings > 0) {
		std::printf(" (%d known findings tolerated, see README.md \"Known findings\")", toleratedFindings);
	}
	std::printf("\n");
	printOptimizationCounts();
	return 0;
}

// Survey mode: run many inputs WITHOUT aborting, bucketing findings by
// (backend, config, type, shape, has-runtime-parameter) and keeping one example
// per bucket. Used to see whether distinct bug classes exist (e.g. a mismatch
// involving a runtime parameter would point to a codegen bug rather than
// constant folding; the type breaks out e.g. an i8-only bug from an f64-only
// one; the config permutation breaks out an option-gated miscompile -- one that
// only appears under a non-default IR-pass toggle -- from a plain backend bug
// that reproduces under every config).
// Each bucket's first input is also saved to fuzz-finding-<n>.bin in the
// working directory so it can be replayed (`nautilus-fuzz-replay <file>`)
// and minimized -- essential when a finding depends on the runtime buffer
// address (Kind::PtrToInt) and is therefore not reproducible from the
// printed program text alone.
int survey(int iterations) {
	std::map<std::string, nautilus::fuzz::Finding> buckets;
	std::map<std::string, int> counts;
	int totalFindings = 0;
	int savedInputs = 0;

	for (int it = 0; it < iterations; ++it) {
		const std::vector<uint8_t> buf = randomBuffer();
		for (const auto& f : nautilus::fuzz::checkOne(buf.data(), buf.size())) {
			++totalFindings;
			const std::string key = nautilus::fuzz::signature(f) +
			                        (f.exception ? "" : (f.hasParam ? "|has-param" : "|all-const")) +
			                        (nautilus::fuzz::isKnownFinding(f) ? "|known" : "");
			counts[key]++;
			if (!buckets.count(key)) {
				buckets.emplace(key, f);
				char name[64];
				std::snprintf(name, sizeof(name), "fuzz-finding-%d.bin", savedInputs++);
				std::ofstream out(name, std::ios::binary);
				out.write(reinterpret_cast<const char*>(buf.data()), static_cast<std::streamsize>(buf.size()));
				std::printf("  [%s] input saved to %s\n", key.c_str(), name);
			}
		}
		if ((it + 1) % 500 == 0) {
			std::printf("  ... surveyed %d/%d inputs, %d findings so far\n", it + 1, iterations, totalFindings);
		}
	}

	std::printf("\n===== SURVEY SUMMARY (%d inputs, %d total findings) =====\n", iterations, totalFindings);
	std::printf("distinct buckets: %zu\n", buckets.size());
	for (const auto& [key, example] : buckets) {
		std::printf("\n[%s]  x%d\n  example: %s\n", key.c_str(), counts[key], example.program.c_str());
		if (!example.exception) {
			std::printf("  args ");
			for (size_t i = 0; i < example.args.size(); ++i) {
				std::printf("%sp%zu=%s", i == 0 ? "" : " ", i, example.args[i].c_str());
			}
			std::printf("  expected=%s got=%s\n", example.expected.c_str(), example.got.c_str());
		} else {
			std::printf("  exception: %s\n", example.what.c_str());
		}
	}
	printOptimizationCounts();
	return 0;
}

// Expands the command-line paths into the list of inputs to replay: a regular
// file is replayed as-is, a directory contributes its regular files in sorted
// order (so a corpus replay is deterministic). A path that does not exist is an
// error rather than an empty input -- replaying a mistyped crash file must not
// report "OK".
bool collectInputs(int argc, char** argv, std::vector<std::filesystem::path>& inputs) {
	namespace fs = std::filesystem;
	for (int i = 1; i < argc; ++i) {
		const fs::path path(argv[i]);
		std::error_code ec;
		if (fs::is_directory(path, ec)) {
			std::vector<fs::path> files;
			for (const auto& entry : fs::directory_iterator(path)) {
				if (entry.is_regular_file()) {
					files.push_back(entry.path());
				}
			}
			std::sort(files.begin(), files.end());
			inputs.insert(inputs.end(), files.begin(), files.end());
		} else if (fs::is_regular_file(path, ec)) {
			inputs.push_back(path);
		} else {
			std::fprintf(stderr, "error: %s is neither a file nor a directory\n", argv[i]);
			return false;
		}
	}
	return true;
}

} // namespace

int main(int argc, char** argv) {
	// Survey mode: nautilus-fuzz-replay --survey [N [SEED]]
	if (argc > 1 && std::strcmp(argv[1], "--survey") == 0) {
		const int n = (argc > 2) ? std::atoi(argv[2]) : 5000;
		if (argc > 3) {
			// (never 0, the fixed point of xorshift)
			rngState ^= std::strtoull(argv[3], nullptr, 10) << 1;
			nextRand();
		}
		return survey(n);
	}
	if (argc > 1) {
		std::vector<std::filesystem::path> inputs;
		if (!collectInputs(argc, argv, inputs)) {
			return 2;
		}
		for (const auto& input : inputs) {
			std::printf("replaying %s\n", input.string().c_str());
			const std::vector<uint8_t> buf = readFile(input.string().c_str());
			nautilus::fuzz::runOne(buf.data(), buf.size());
		}
		std::printf("OK: %zu input(s) agreed across all backends + interpreter\n", inputs.size());
		printOptimizationCounts();
		return 0;
	}
	return builtinCorpus();
}
