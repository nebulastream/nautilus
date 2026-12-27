// How the cost of the passes on NIR grows with their input: nautilus-pass-scaling [case-filter [repetitions]]
//
// Every case is a generator of NIR text with a size parameter and a pass to run on it. The case runs at a size and at
// 2, 4 and 8 times that size; the table has the nanoseconds per input instruction of each run and the exponent of the
// growth between the first and the last one (1.0: linear, 2.0: quadratic). The shapes are the ones that make an
// analysis per loop, per call, per edge or per value show: many loops in a row, a deep nest, many counters in one
// loop, many calls, chains of calls, many imports, many live values of an extension type.
//
// Wall time is noisy; for numbers to quote, count instructions at two sizes (see `runAction`).
//
// Exit status 1 if a case grows faster than `--limit=<exponent>` (default: no limit, the table only). `--only=<n>`
// runs every case at n times its size alone, which is what a profiler wants, and `--print` prints the modules the
// cases make, to compare two builds. `--file=<path>` prints the module of a text file after the optional passes.
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/options.hpp"
#include "nautilus/passes/Bundle.hpp"
#include "nautilus/passes/Cfg.hpp"
#include "nautilus/passes/Legalization.hpp"
#include "nautilus/passes/Passes.hpp"
#ifdef NAUTILUS_SIMD_PLUGIN
#include "vector/VectorOps.hpp"
#include "vector/VectorPasses.hpp"
#endif
#ifdef NAUTILUS_SPECIALIZATION_PLUGIN
#include "AssumptionPass.hpp"
#endif
#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

using namespace nautilus;

namespace {

std::string v(int n) {
	return "%" + std::to_string(n);
}
std::string b(int n) {
	return "^b" + std::to_string(n);
}

/// `loops` loops one after the other, each with an invariant product and an element address.
std::string loopsInARow(int loops) {
	std::string text = "nir 1.0\n\nfunc export @f : (ptr, i64) -> i64 {\n^b0(%0: ptr, %1: i64):\n";
	int value = 2;
	const auto fresh = [&] {
		return v(value++);
	};
	std::string sum = "0:i64";
	for (int l = 0; l < loops; ++l) {
		const int header = 1 + 2 * l;
		++value; // the br
		text += "  br " + b(header) + "(0:i64, " + sum + ")\n";
		const auto iv = fresh(), total = fresh(), invariant = fresh(), offset = fresh(), address = fresh(),
		           loaded = fresh(), scaled = fresh(), next = fresh(), index = fresh(), condition = fresh();
		text += b(header) + "(" + iv + ": i64, " + total + ": i64):\n";
		text += "  " + invariant + " = mul %1, " + std::to_string(l + 3) + ":i64\n";
		text += "  " + offset + " = mul " + iv + ", 8:i64\n";
		text += "  " + address + " = add %0, " + offset + "\n";
		text += "  " + loaded + " = load " + address + " : i64\n";
		text += "  " + scaled + " = mul " + loaded + ", " + invariant + "\n";
		text += "  " + next + " = add " + total + ", " + scaled + "\n";
		text += "  " + index + " = add " + iv + ", 1:i64\n";
		text += "  " + condition + " = cmp.lt.s " + index + ", %1\n";
		++value; // the condbr
		text += "  condbr " + condition + ", " + b(header) + "(" + index + ", " + next + "), " + b(header + 1) + "\n" +
		        b(header + 1) + ":\n";
		sum = next;
	}
	return text + "  ret " + sum + "\n}\n";
}

/// A nest of `depth` loops. Every level has an invariant product and an element address of its own counter.
std::string loopNest(int depth) {
	// blocks: b0, then per level k (1..depth) the header 2k-1 and the body 2k, then the latches of the levels
	// depth-1..1 (2 depth + depth - k), then the exit
	const auto header = [](int k) {
		return b(2 * k - 1);
	};
	const auto body = [](int k) {
		return b(2 * k);
	};
	const auto latch = [&](int k) {
		return b(2 * depth + depth - k);
	};
	const std::string exit = b(3 * depth);
	std::string text = "nir 1.0\n\nfunc export @f : (ptr, i64) -> i64 {\n^b0(%0: ptr, %1: i64):\n";
	int value = 2;
	const auto fresh = [&] {
		return v(value++);
	};
	++value;
	text += "  br " + header(1) + "(0:i64, 0:i64)\n";
	std::vector<std::string> counters(depth + 1);
	for (int k = 1; k <= depth; ++k) {
		const auto iv = fresh(), total = fresh(), condition = fresh();
		counters[k] = iv;
		text += header(k) + "(" + iv + ": i64, " + total + ": i64):\n";
		text += "  " + condition + " = cmp.lt.s " + iv + ", %1\n";
		++value;
		text += "  condbr " + condition + ", " + body(k) + ", " + (k == 1 ? exit : latch(k - 1)) + "(" + total + ")\n";
		const auto invariant = fresh(), offset = fresh(), address = fresh(), loaded = fresh(), scaled = fresh(),
		           next = fresh();
		text += body(k) + ":\n";
		text += "  " + invariant + " = mul %1, " + std::to_string(k + 3) + ":i64\n";
		text += "  " + offset + " = mul " + iv + ", 8:i64\n";
		text += "  " + address + " = add %0, " + offset + "\n";
		text += "  " + loaded + " = load " + address + " : i64\n";
		text += "  " + scaled + " = mul " + loaded + ", " + invariant + "\n";
		text += "  " + next + " = add " + total + ", " + scaled + "\n";
		if (k < depth) {
			++value;
			text += "  br " + header(k + 1) + "(0:i64, " + next + ")\n";
		} else {
			const auto index = fresh();
			text += "  " + index + " = add " + iv + ", 1:i64\n";
			++value;
			text += "  br " + header(k) + "(" + index + ", " + next + ")\n";
		}
	}
	for (int k = depth - 1; k >= 1; --k) {
		const auto total = fresh(), index = fresh();
		text += latch(k) + "(" + total + ": i64):\n";
		text += "  " + index + " = add " + counters[k] + ", 1:i64\n";
		++value;
		text += "  br " + header(k) + "(" + index + ", " + total + ")\n";
	}
	const auto result = fresh();
	return text + exit + "(" + result + ": i64):\n  ret " + result + "\n}\n";
}

/// One loop with `count` counters, each the index of an element address.
std::string manyCounters(int count) {
	std::string text = "nir 1.0\n\nfunc export @f : (ptr, i64) -> i64 {\n^b0(%0: ptr, %1: i64):\n  br ^b1(";
	for (int j = 0; j < count; ++j) {
		text += "0:i64, ";
	}
	text += "0:i64)\n^b1(";
	int value = 3;
	std::vector<std::string> counters;
	for (int j = 0; j < count; ++j) {
		counters.push_back(v(value++));
		text += counters.back() + ": i64, ";
	}
	std::string total = v(value++);
	text += total + ": i64):\n";
	std::vector<std::string> next;
	for (int j = 0; j < count; ++j) {
		const auto offset = v(value++), address = v(value++), loaded = v(value++), sum = v(value++), index = v(value++);
		text += "  " + offset + " = mul " + counters[j] + ", 8:i64\n";
		text += "  " + address + " = add %0, " + offset + "\n";
		text += "  " + loaded + " = load " + address + " : i64\n";
		text += "  " + sum + " = add " + total + ", " + loaded + "\n";
		text += "  " + index + " = add " + counters[j] + ", 1:i64\n";
		total = sum;
		next.push_back(index);
	}
	const auto condition = v(value++);
	text += "  " + condition + " = cmp.lt.s " + next[0] + ", %1\n  condbr " + condition + ", ^b1(";
	for (const auto& n : next) {
		text += n + ", ";
	}
	return text + total + "), ^b2\n^b2:\n  ret " + total + "\n}\n";
}

/// `functions` exported callers that call a leaf of their own 24 times each.
std::string manyCallers(int functions) {
	std::string text = "nir 1.0\n";
	for (int f = 0; f < functions; ++f) {
		text += "callee #c" + std::to_string(f) + " = internal @leaf" + std::to_string(f) + " : (i64) -> i64\n";
	}
	for (int f = 0; f < functions; ++f) {
		text += "\nfunc export @f" + std::to_string(f) + " : (i64) -> i64 {\n^b0(%0: i64):\n";
		for (int c = 1; c <= 24; ++c) {
			text += "  " + v(c) + " = call #c" + std::to_string(f) + "(" + v(c - 1) + ")\n";
		}
		text += "  ret %24\n}\nfunc @leaf" + std::to_string(f) +
		        " : (i64) -> i64 {\n^b0(%0: i64):\n  %1 = mul %0, 3:i64\n  %2 = add %1, " + std::to_string(f) +
		        ":i64\n  ret %2\n}\n";
	}
	return text;
}

/// One function that passes a value through `calls` calls of the identity, each of which is replaced by its argument.
std::string identityChain(int calls) {
	std::string text = "nir 1.0\ncallee #c0 = internal @id : (i64) -> i64\n\nfunc export @f : (i64) -> i64 {\n"
	                   "^b0(%0: i64):\n";
	for (int c = 1; c <= calls; ++c) {
		text += "  " + v(c) + " = call #c0(" + v(c - 1) + ")\n";
	}
	return text + "  ret " + v(calls) + "\n}\nfunc @id : (i64) -> i64 {\n^b0(%0: i64):\n  ret %0\n}\n";
}

/// A chain of `functions` functions, each calling the one before it twice: the callee grows until it is too large.
std::string callChain(int functions) {
	std::string text = "nir 1.0\n";
	for (int f = 0; f + 1 < functions; ++f) {
		text += "callee #c" + std::to_string(f) + " = internal @g" + std::to_string(f) + " : (i64) -> i64\n";
	}
	for (int f = 0; f < functions; ++f) {
		const std::string visibility = f + 1 == functions ? "export " : "";
		text += "\nfunc " + visibility + "@g" + std::to_string(f) + " : (i64) -> i64 {\n^b0(%0: i64):\n";
		if (f == 0) {
			text += "  %1 = add %0, 1:i64\n  ret %1\n}\n";
		} else {
			const auto callee = "#c" + std::to_string(f - 1);
			text += "  %1 = call " + callee + "(%0)\n  %2 = call " + callee + "(%1)\n  %3 = add %2, %0\n  ret %3\n}\n";
		}
	}
	return text;
}

/// An importer of `count` functions of one module, and that module.
std::string importer(int count) {
	std::string text = "nir 1.0\n";
	for (int i = 0; i < count; ++i) {
		const auto n = std::to_string(i);
		text += "import #i" + n + " = \"lib\" :: \"e" + n + "\" : (i64) -> i64\n";
	}
	for (int i = 0; i < count; ++i) {
		const auto n = std::to_string(i);
		text += "callee #c" + n + " = imported #i" + n + " : (i64) -> i64\n";
	}
	text += "\nfunc export @f : (i64) -> i64 {\n^b0(%0: i64):\n";
	for (int i = 0; i < count; ++i) {
		text += "  " + v(i + 1) + " = call #c" + std::to_string(i) + "(" + v(i) + ")\n";
	}
	return text + "  ret " + v(count) + "\n}\n";
}
std::string exporter(int count) {
	std::string text = "nir 1.0 module \"lib\"\n";
	for (int i = 0; i < count; ++i) {
		const auto n = std::to_string(i);
		text +=
		    "\nfunc export @e" + n + " : (i64) -> i64 {\n^b0(%0: i64):\n  %1 = add %0, " + n + ":i64\n  ret %1\n}\n";
	}
	return text;
}

/// The values of an extension type in the cases of the legalizers: the operations of the vector plugin, or those of
/// the type this tool registers (a 32-byte value in a stack slot, with native fallbacks).
struct Wide {
	std::string header, type, splat, add, reduce, end;
};
const Wide QUAD {"nir 1.0\n\n",        "!passbench.quad",    "passbench.quad_splat",
                 "passbench.quad_add", "passbench.quad_sum", ""};
const Wide VECTOR {"nir 1.0\nextension \"simd.splat@1\"\nextension \"simd.add@1\"\nextension "
                   "\"simd.reduce@1\"\nextension \"simd.end@1\"\n\n",
                   "!simd.vec<i64,4>",
                   "simd.splat",
                   "simd.add",
                   "simd.reduce",
                   "  simd.end\n"};

/// One block with `count` values that are all read again at its end.
std::string liveValues(const Wide& w, int count) {
	std::string text = w.header;
	text += "func export @f : (i64) -> i64 {\n^b0(%0: i64):\n  %1 = " + w.splat + " %0 : " + w.type + "\n";
	int value = 2;
	for (int i = 0; i < count; ++i, ++value) {
		text += "  " + v(value) + " = " + w.add + " " + v(value - 1) + ", %1 : " + w.type + "\n";
	}
	const int last = value - 1;
	std::string sum = "0:i64";
	for (int i = 0; i < count; ++i) {
		const auto reduced = v(value++), total = v(value++);
		text += "  " + reduced + " = " + w.reduce + " " + v(last - i) + " : i64\n";
		text += "  " + total + " = add " + sum + ", " + reduced + "\n";
		sum = total;
	}
	if (!w.end.empty()) {
		++value;
	}
	return text + w.end + "  ret " + sum + "\n}\n";
}

/// A loop that carries `count` values and rotates them on its back edge.
std::string carriedValues(const Wide& w, int count) {
	std::string text = w.header;
	text +=
	    "func export @f : (i64) -> i64 {\n^b0(%0: i64):\n  %1 = " + w.splat + " %0 : " + w.type + "\n  br ^b1(0:i64";
	for (int i = 0; i < count; ++i) {
		text += ", %1";
	}
	text += ")\n^b1(%3: i64";
	int value = 4;
	std::vector<std::string> carried;
	for (int i = 0; i < count; ++i) {
		carried.push_back(v(value++));
		text += ", " + carried.back() + ": " + w.type;
	}
	const auto condition = v(value++);
	++value;
	text += "):\n  " + condition + " = cmp.lt.s %3, %0\n  condbr " + condition + ", ^b2, ^b3\n^b2:\n";
	const auto index = v(value++);
	++value;
	text += "  " + index + " = add %3, 1:i64\n  br ^b1(" + index;
	for (int i = 0; i < count; ++i) {
		text += ", " + carried[(i + 1) % count];
	}
	const auto reduced = v(value++);
	return text + ")\n^b3:\n  " + reduced + " = " + w.reduce + " " + carried[0] + " : i64\n" + w.end + "  ret " +
	       reduced + "\n}\n";
}

/// `count` values of one size that are free again in the middle of the block, and then `count` values of another
/// size, one at a time, which none of the free slots fits.
std::string mixedSizes(int count) {
	std::string text = liveValues(QUAD, count);
	text.resize(text.rfind("  ret "));
	int value = 2 + 3 * count;
	std::string sum = v(value - 1);
	for (int i = 0; i < count; ++i) {
		const auto octet = v(value++), low = v(value++), total = v(value++);
		text += "  " + octet + " = passbench.octet_splat %0 : !passbench.octet\n";
		text += "  " + low + " = passbench.octet_sum " + octet + " : i64\n";
		text += "  " + total + " = add " + sum + ", " + low + "\n";
		sum = total;
	}
	return text + "  ret " + sum + "\n}\n";
}

struct Quad {
	alignas(32) int64_t lane[4];
};
struct Octet {
	alignas(64) int64_t lane[8];
};
void quadAdd(Quad* out, const Quad* x, const Quad* y) {
	for (int i = 0; i < 4; ++i) {
		out->lane[i] = x->lane[i] + y->lane[i];
	}
}
void quadSplat(Quad* out, int64_t value) {
	*out = Quad {{value, value, value, value}};
}
int64_t quadSum(const Quad* x) {
	return x->lane[0] + x->lane[1] + x->lane[2] + x->lane[3];
}
void octetSplat(Octet* out, int64_t value) {
	*out = Octet {{value, value, value, value, value, value, value, value}};
}
int64_t octetSum(const Octet* x) {
	return x->lane[0] + x->lane[7];
}

void registerBenchExtensions() {
	using nir::TypeId;
	auto& registry = ext::ExtensionRegistry::instance();
	ext::TypeInfo type;
	type.name = "passbench.quad";
	type.size = 32;
	type.align = 32;
	type.regClass = ext::RegClass::Vector;
	const auto quad = static_cast<TypeId>(registry.registerType(type));
	type = {};
	type.name = "passbench.octet";
	type.size = 64;
	type.align = 64;
	type.regClass = ext::RegClass::Vector;
	const auto octet = static_cast<TypeId>(registry.registerType(type));
	const auto operation = [&](const char* name, TypeId result, std::vector<TypeId> operands, void* fallback) {
		ext::ExtOpInfo op;
		op.name = name;
		op.shape.a = ext::FieldKind::Value;
		if (operands.size() > 1) {
			op.shape.b = ext::FieldKind::Value;
			op.sig = {2, result, 255, {operands[0], operands[1]}};
		} else {
			op.sig = {1, result, 255, {operands[0]}};
		}
		op.traits = ext::TraitPure;
		op.nativeFallback = fallback;
		registry.registerOp(op);
	};
	operation("passbench.quad_add", quad, {quad, quad}, reinterpret_cast<void*>(&quadAdd));
	operation("passbench.quad_splat", quad, {TypeId::I64}, reinterpret_cast<void*>(&quadSplat));
	operation("passbench.quad_sum", TypeId::I64, {quad}, reinterpret_cast<void*>(&quadSum));
	operation("passbench.octet_splat", octet, {TypeId::I64}, reinterpret_cast<void*>(&octetSplat));
	operation("passbench.octet_sum", TypeId::I64, {octet}, reinterpret_cast<void*>(&octetSum));
}

#ifdef NAUTILUS_SPECIALIZATION_PLUGIN
/// The start of a function for the assumption pass: `%0` is assumed to be 7, and the branch on it is what the pass
/// folds, which removes the block `^b2` and with it the only edge that passed something else to `^b3`.
/// The values up to %5 and the blocks up to ^b3 are taken; `arguments` are what both ways pass to `^b3`.
std::string assumedStart(const std::string& arguments, const std::string& other) {
	return "nir 1.0\ncallee #c0 = intrinsic specialization.assume_constant : (i64, i64) -> void\n\n"
	       "func export @f : (i64, i64) -> i64 {\n^b0(%0: i64, %1: i64):\n  call #c0(%0, 7:i64)\n"
	       "  %3 = cmp.eq %0, 7:i64\n  %4 = cmp.lt.s %1, 0:i64\n  condbr %3, ^b1, ^b2\n^b1:\n  br ^b3(" +
	       arguments + ")\n^b2:\n  br ^b3(" + other + ")\n";
}

/// A chain of `n` merges. The argument of a merge is the argument of the one before on one way and `%1` on the other,
/// (`same`: on both ways), so it is the same on all ways only once the one before is known to be `%1`.
std::string argumentChain(int n, bool same) {
	std::string text = assumedStart("%1", "%0") + "^b3(%8: i64):\n";
	int value = 9;
	std::string last = "%8";
	for (int i = 0; i < n; ++i) {
		const int left = 4 + 3 * i;
		++value;
		text += "  condbr %4, " + b(left) + ", " + b(left + 1) + "\n";
		value += 2;
		const auto argument = v(value++);
		text += b(left) + ":\n  br " + b(left + 2) + "(" + last + ")\n" + b(left + 1) + ":\n  br " + b(left + 2) + "(" +
		        (same ? last : std::string("%1")) + ")\n" + b(left + 2) + "(" + argument + ": i64):\n";
		last = argument;
	}
	return text + "  ret " + last + "\n}\n";
}

/// One merge with `n` arguments that become the same on all ways, and `n` instructions behind them.
std::string manyArguments(int n) {
	std::string same, parameters;
	for (int i = 0; i < n; ++i) {
		same += (i ? ", " : "") + std::to_string(i) + ":i64";
		parameters += (i ? ", " : "") + v(8 + i) + ": i64";
	}
	std::string text = assumedStart(same, same) + "^b3(" + parameters + "):\n";
	std::string sum = "%1";
	for (int i = 0; i < n; ++i) {
		const auto next = v(8 + n + i);
		text += "  " + next + " = add " + sum + ", " + v(8 + i) + "\n";
		sum = next;
	}
	return text + "  ret " + sum + "\n}\n";
}

/// `n` branches in a row that the assumed value of `%0` decides.
std::string decidedBranches(int n) {
	std::string text = "nir 1.0\ncallee #c0 = intrinsic specialization.assume_constant : (i64, i64) -> void\n\n"
	                   "func export @f : (i64, i64) -> i64 {\n^b0(%0: i64, %1: i64):\n  call #c0(%0, 7:i64)\n";
	int value = 3;
	std::string sum = "%1";
	for (int i = 0; i < n; ++i) {
		const int yes = 1 + 3 * i;
		const auto condition = v(value++);
		++value;
		text += "  " + condition + " = cmp.lt.s %0, " + std::to_string(i % 16) + ":i64\n  condbr " + condition + ", " +
		        b(yes) + ", " + b(yes + 1) + "\n";
		const auto more = v(value++);
		++value;
		const auto less = v(value++);
		++value;
		const auto merged = v(value++);
		text += b(yes) + ":\n  " + more + " = add " + sum + ", %0\n  br " + b(yes + 2) + "(" + more + ")\n";
		text += b(yes + 1) + ":\n  " + less + " = sub " + sum + ", %0\n  br " + b(yes + 2) + "(" + less + ")\n";
		text += b(yes + 2) + "(" + merged + ": i64):\n";
		sum = merged;
	}
	return text + "  ret " + sum + "\n}\n";
}
#endif

#ifdef NAUTILUS_SIMD_PLUGIN
/// One loop over an array with `n` sums and `n` counters.
std::string wideLoop(int n) {
	std::string text = "nir 1.0\n\nfunc export @f : (ptr, i64) -> i64 {\n^b0(%0: ptr, %1: i64):\n  br ^b1(0:i64";
	for (int i = 0; i < 2 * n; ++i) {
		text += ", 0:i64";
	}
	text += ")\n^b1(%3: i64";
	int value = 4;
	std::vector<std::string> carried;
	for (int i = 0; i < 2 * n; ++i) {
		carried.push_back(v(value++));
		text += ", " + carried.back() + ": i64";
	}
	const auto condition = v(value++);
	++value;
	const auto offset = v(value++), address = v(value++), loaded = v(value++);
	text += "):\n  " + condition + " = cmp.lt.s %3, %1\n  condbr " + condition + ", ^b2, ^b3\n^b2:\n  " + offset +
	        " = mul %3, 8:i64\n  " + address + " = add %0, " + offset + "\n  " + loaded + " = load " + address +
	        " : i64\n";
	std::string next;
	for (int i = 0; i < 2 * n; ++i) {
		const auto to = v(value++);
		text += "  " + to + " = add " + carried[i] + ", " + (i % 2 ? std::string("3:i64") : loaded) + "\n";
		next += ", " + to;
	}
	const auto index = v(value++);
	text += "  " + index + " = add %3, 1:i64\n  br ^b1(" + index + next + ")\n^b3:\n";
	++value;
	std::string sum = carried[0];
	for (int i = 1; i < 2 * n; ++i) {
		const auto to = v(value++);
		text += "  " + to + " = add " + sum + ", " + carried[i] + "\n";
		sum = to;
	}
	return text + "  ret " + sum + "\n}\n";
}
#endif

#ifdef NAUTILUS_SIMD_PLUGIN
/// `loops` loops one after the other that add two arrays into a third.
std::string vectorizableLoops(int loops) {
	std::string text = "nir 1.0\n\nfunc export @f : (ptr, ptr, ptr, i64) -> void {\n^b0(%0: ptr, %1: ptr, %2: ptr, "
	                   "%3: i64):\n";
	int value = 4;
	const auto fresh = [&] {
		return v(value++);
	};
	for (int l = 0; l < loops; ++l) {
		const int header = 1 + 3 * l;
		++value;
		text += "  br " + b(header) + "(0:i64)\n";
		const auto iv = fresh(), condition = fresh();
		++value;
		text += b(header) + "(" + iv + ": i64):\n  " + condition + " = cmp.lt.s " + iv + ", %3\n  condbr " + condition +
		        ", " + b(header + 1) + ", " + b(header + 2) + "\n" + b(header + 1) + ":\n";
		const auto offset = fresh(), left = fresh(), right = fresh(), to = fresh(), x = fresh(), y = fresh(),
		           sum = fresh();
		text += "  " + offset + " = mul " + iv + ", 4:i64\n";
		text += "  " + left + " = add %0, " + offset + "\n  " + right + " = add %1, " + offset + "\n  " + to +
		        " = add %2, " + offset + "\n";
		text += "  " + x + " = load " + left + " : i32\n  " + y + " = load " + right + " : i32\n  " + sum + " = add " +
		        x + ", " + y + "\n";
		++value;
		text += "  store " + to + ", " + sum + "\n";
		const auto index = fresh();
		++value;
		text +=
		    "  " + index + " = add " + iv + ", 1:i64\n  br " + b(header) + "(" + index + ")\n" + b(header + 2) + ":\n";
	}
	return text + "  ret\n}\n";
}
#endif

nir::Module parse(const std::string& text) {
	nir::ParseOptions options;
	auto result = nir::parse(text, options);
	if (!result.ok()) {
		std::fprintf(stderr, "the generated module is not valid: %s\n",
		             result.error                         ? result.error->str().c_str()
		             : result.verifierDiagnostics.empty() ? "?"
		                                                  : result.verifierDiagnostics[0].str().c_str());
		std::exit(2);
	}
	return std::move(*result.module);
}

class OneExporter final : public passes::ImportView {
public:
	explicit OneExporter(std::shared_ptr<const nir::Module> module) : module_(std::move(module)) {
	}
	Exporter exporter(const nir::Module&, uint32_t) const override {
		return Exporter {module_, "lib", std::nullopt};
	}

private:
	std::shared_ptr<const nir::Module> module_;
};

/// What a case does with a module: the number of rewrites (0 if that is not counted), and the module it made if it
/// made one, which `--print` shows.
struct Outcome {
	uint64_t changes = 0;
	std::optional<nir::Module> module = {};
};
using Action = std::function<Outcome(const nir::Module&)>;

Action pass(std::function<std::unique_ptr<passes::Pass>()> make) {
	return [make = std::move(make)](const nir::Module& in) {
		static const engine::Options options;
		passes::PassContext context {options};
		auto out = make()->run(in, context);
		return Outcome {out ? std::max<uint64_t>(context.changes, 1) : 0, std::move(out)};
	};
}

struct Case {
	std::string name;
	int size;
	std::function<std::string(int)> text;
	/// Made per size: the action may need a second module of that size.
	std::function<Action(int)> action;
};

Case simple(std::string name, int size, std::function<std::string(int)> text, Action action) {
	return Case {std::move(name), size, std::move(text), [action = std::move(action)](int) { return action; }};
}

std::vector<Case> cases() {
	const auto licm = pass([] { return passes::makeLicmPass(); });
	const auto strength = pass([] { return passes::makeStrengthReductionPass(); });
	const auto inlining = pass([] { return passes::makeInlinePass({}); });
	const Action verify = [](const nir::Module& m) {
		return Outcome {nir::verify(m).size()};
	};
	const Action layout = [](const nir::Module& m) {
		auto fn = passes::decode(m, 0);
		passes::layoutBlocks(fn);
		auto out = passes::copyForRewrite(m);
		passes::encode(fn, out);
		return Outcome {0, std::move(out)};
	};
	const Action nest = [](const nir::Module& m) {
		const auto fn = passes::decode(m, 0);
		const passes::Cfg cfg(fn);
		return Outcome {passes::LoopNest(cfg).loops.size()};
	};
	const Action all = [](const nir::Module& m) {
		static const engine::Options options;
		passes::PassManager manager;
		passes::OptionalPasses which;
		which.inlining = which.licm = which.strengthReduction = true;
		which.maxIterations = 4;
		passes::addOptionalPasses(manager, which);
		passes::PassContext context {options};
		passes::PipelineReport report;
		auto out = manager.run(m, context, report);
		return Outcome {report.iterations, std::move(out)};
	};
	std::vector<Case> list;
	list.push_back(simple("licm/loops-in-a-row", 500, loopsInARow, licm));
	list.push_back(simple("licm/nest", 250, loopNest, licm));
	list.push_back(simple("strength/loops-in-a-row", 500, loopsInARow, strength));
	list.push_back(simple("strength/nest", 250, loopNest, strength));
	list.push_back(simple("strength/counters", 250, manyCounters, strength));
	list.push_back(simple("loopnest/nest", 250, loopNest, nest));
	list.push_back(simple("layout/nest", 250, loopNest, layout));
	list.push_back(simple("inline/callers", 100, manyCallers, inlining));
	list.push_back(simple("inline/identity-chain", 250, identityChain, inlining));
	list.push_back(simple("inline/call-chain", 250, callChain, inlining));
	list.push_back(Case {"inline/imports", 250, importer, [](int size) -> Action {
		                     auto imports = std::make_shared<OneExporter>(
		                         std::make_shared<const nir::Module>(parse(exporter(size))));
		                     return [imports](const nir::Module& in) {
			                     static const engine::Options options;
			                     passes::PassContext context {options};
			                     context.imports = imports.get();
			                     auto out = passes::makeInlinePass({})->run(in, context);
			                     return Outcome {out ? context.changes : 0, std::move(out)};
		                     };
	                     }});
	list.push_back(Case {"bundle/imports", 250, importer, [](int size) -> Action {
		                     auto source = std::make_shared<passes::BundleExporter>();
		                     auto module = std::make_shared<const nir::Module>(parse(exporter(size)));
		                     source->module = module.get();
		                     return [source, module, size](const nir::Module& in) {
			                     const std::vector<const passes::BundleExporter*> exporters(size, source.get());
			                     auto out = passes::bundleImports(in, exporters);
			                     return Outcome {out.functions.size(), std::move(out)};
		                     };
	                     }});
	list.push_back(simple("pipeline/loops-in-a-row", 500, loopsInARow, all));
	list.push_back(simple("pipeline/callers", 100, manyCallers, all));
	list.push_back(simple("verify/loops-in-a-row", 500, loopsInARow, verify));
	list.push_back(simple("verify/nest", 250, loopNest, verify));
	const Action legalize = [](const nir::Module& m) {
		auto out = passes::legalizeExtensions(m, passes::ExtensionTarget {});
		return Outcome {out.insts.size(), std::move(out)};
	};
	list.push_back(simple("legalize/live-values", 250, [](int n) { return liveValues(QUAD, n); }, legalize));
	list.push_back(simple("legalize/carried-values", 100, [](int n) { return carriedValues(QUAD, n); }, legalize));
	list.push_back(simple("legalize/mixed-sizes", 250, mixedSizes, legalize));
#ifdef NAUTILUS_SIMD_PLUGIN
	const auto scalarize = pass([] { return simd::makeLegalizeVectorsPass(simd::VectorTarget {}); });
	const auto vectorize = pass([] {
		simd::VectorizeConfig config;
		config.target.isa = simd::VectorTarget::Isa::Avx2;
		config.target.bytes = 32;
		return simd::makeVectorizePass(config);
	});
	list.push_back(simple("simd-legalize/live-values", 250, [](int n) { return liveValues(VECTOR, n); }, scalarize));
	list.push_back(
	    simple("simd-legalize/carried-values", 100, [](int n) { return carriedValues(VECTOR, n); }, scalarize));
	list.push_back(simple("vectorize/loops-in-a-row", 250, vectorizableLoops, vectorize));
	list.push_back(simple("vectorize/nest", 100, loopNest, vectorize));
	list.push_back(simple("vectorize/wide-loop", 20, wideLoop, vectorize));
#endif
#ifdef NAUTILUS_SPECIALIZATION_PLUGIN
	const Action assume = [](const nir::Module& m) {
		static const engine::Options options;
		specialization::AssumptionReport report;
		auto out = specialization::consumeAssumptions(m, options, report);
		return Outcome {report.foldedBranches + report.foldedValues, std::move(out)};
	};
	list.push_back(simple("assume/branches", 250, decidedBranches, assume));
	list.push_back(simple("assume/argument-chain", 250, [](int n) { return argumentChain(n, false); }, assume));
	list.push_back(simple("assume/same-argument-chain", 250, [](int n) { return argumentChain(n, true); }, assume));
	list.push_back(simple("assume/arguments", 250, manyArguments, assume));
#endif
	return list;
}

/// (Not inlined, so that callgrind can count the instructions of the actions alone:
/// `valgrind --tool=callgrind --toggle-collect='*runAction*' nautilus-pass-scaling <case> 1 --only=8`.)
[[gnu::noinline]] double runAction(const Action& action, const nir::Module& module, int repetitions, Outcome& outcome) {
	double best = 1e30;
	for (int r = 0; r < repetitions; ++r) {
		const auto start = std::chrono::steady_clock::now();
		outcome = action(module);
		best = std::min(best, std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());
	}
	return best;
}

/// `--file=<path>`: prints the module of a text file after the optional passes of the core, or as it is if none of
/// them changes it.
int optionalPassesOn(const std::string& path) {
	std::ifstream file(path, std::ios::binary);
	if (!file) {
		std::fprintf(stderr, "cannot read %s\n", path.c_str());
		return 2;
	}
	std::stringstream text;
	text << file.rdbuf();
	const auto in = parse(text.str());
	const engine::Options options;
	passes::PassManager manager;
	passes::OptionalPasses which;
	which.inlining = which.licm = which.strengthReduction = true;
	which.maxIterations = 4;
	passes::addOptionalPasses(manager, which);
	passes::PassContext context {options};
	passes::PipelineReport report;
	const auto out = manager.run(in, context, report);
	std::printf("%s", nir::print(out ? *out : in).c_str());
	return 0;
}

} // namespace

int main(int argc, char** argv) {
	registerBenchExtensions();
#ifdef NAUTILUS_SIMD_PLUGIN
	simd::registerVectorExtensions();
#endif
	std::string filter;
	int repetitions = 3;
	double limit = 0;
	int only = 0; // run this multiple of the size alone, for a profiler
	bool print = false;
	for (int i = 1; i < argc; ++i) {
		const std::string arg = argv[i];
		if (arg.rfind("--limit=", 0) == 0) {
			limit = std::atof(arg.c_str() + 8);
		} else if (arg.rfind("--only=", 0) == 0) {
			only = std::atoi(arg.c_str() + 7);
		} else if (arg == "--print") {
			print = true;
		} else if (arg.rfind("--file=", 0) == 0) {
			return optionalPassesOn(arg.substr(7));
		} else if (filter.empty() && (arg.empty() || arg[0] < '0' || arg[0] > '9')) {
			filter = arg;
		} else {
			repetitions = std::max(1, std::atoi(arg.c_str()));
		}
	}
	std::printf("%-32s %9s %9s %9s  %s\n", "case", "size", "insts", "changes", "ns/inst at 1x 2x 4x 8x      exponent");
	bool failed = false;
	for (const auto& c : cases()) {
		if (!filter.empty() && c.name.find(filter) == std::string::npos) {
			continue;
		}
		double first = 0, last = 0, firstInsts = 0, lastInsts = 0;
		std::string row;
		Outcome outcome;
		size_t insts = 0;
		for (int factor = only != 0 ? only : 1; factor <= (only != 0 ? only : 8); factor *= 2) {
			const int size = c.size * factor;
			const auto module = parse(c.text(size));
			const auto action = c.action(size);
			const double s = runAction(action, module, repetitions, outcome);
			if (print && outcome.module) {
				std::printf("; %s at %d\n%s\n", c.name.c_str(), size, nir::print(*outcome.module).c_str());
			}
			insts = module.insts.size();
			char cell[32];
			std::snprintf(cell, sizeof cell, " %8.1f", s * 1e9 / static_cast<double>(insts));
			row += cell;
			if (factor == 1) {
				first = s;
				firstInsts = static_cast<double>(insts);
			}
			last = s;
			lastInsts = static_cast<double>(insts);
		}
		const double exponent = std::log(last / first) / std::log(lastInsts / firstInsts);
		std::printf("%-32s %9d %9zu %9llu %s   %5.2f\n", c.name.c_str(), c.size * 8, insts,
		            static_cast<unsigned long long>(outcome.changes), row.c_str(), exponent);
		std::fflush(stdout);
		failed = failed || (limit > 0 && exponent > limit);
	}
	return failed ? 1 : 0;
}
