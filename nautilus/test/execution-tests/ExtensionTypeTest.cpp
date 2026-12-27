// Extension types and operations on every backend (docs/plans/nautilus-0.4/04-extensions.md §3.2, §3.3; plan M6.5):
// modules written as NIR text, with a test plugin that has a type kept in a stack slot, a type of two parts, and
// operations with a native fallback, an expansion or both. Each module runs with the expansions and without, which has
// to give the same results.
#include "nautilus/CompilationStatistics.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/compiler/DumpHandler.hpp"
#include "nautilus/compiler/backends/nir/NirBackend.hpp"
#include "nautilus/exceptions/NotImplementedException.hpp"
#include "nautilus/extensions/ExtensionRegistry.hpp"
#include "nautilus/extensions/IntrinsicRegistration.hpp"
#include "nautilus/nir/Parser.hpp"
#include "nautilus/nir/Printer.hpp"
#include "nautilus/nir/Verifier.hpp"
#include "nautilus/passes/Legalization.hpp"
#include <array>
#include <catch2/catch_all.hpp>
#include <stdexcept>

#ifdef ENABLE_COMPILER
#ifdef ENABLE_TBC_JIT
namespace nautilus::compiler::tbc::jit {
bool jitRuntimeAvailable(); // needs the stencils of Clang 19 and no ASan
} // namespace nautilus::compiler::tbc::jit
#endif

namespace nautilus::compiler {
namespace {

using nir::TypeId;

struct alignas(32) Quad {
	int64_t lane[4];
};
struct Pair {
	uint64_t low, high;
};

int quadAddCalls = 0;
int pairAddCalls = 0;

void requireAligned(const void* p, size_t align) {
	if (reinterpret_cast<uintptr_t>(p) % align != 0) {
		throw std::logic_error("an extension slot is not aligned");
	}
}
void quadAdd(Quad* out, const Quad* a, const Quad* b) {
	requireAligned(out, 32);
	requireAligned(a, 32);
	requireAligned(b, 32);
	++quadAddCalls;
	for (int i = 0; i < 4; ++i) {
		out->lane[i] = 0; // an operand that aliases the result would be lost here
	}
	for (int i = 0; i < 4; ++i) {
		out->lane[i] = a->lane[i] + b->lane[i];
	}
}
void quadSplat(Quad* out, int64_t v) {
	*out = Quad {{v, v + 1, v + 2, v + 3}};
}
int64_t quadSum(const Quad* a) {
	return a->lane[0] + 10 * a->lane[1] + 100 * a->lane[2] + 1000 * a->lane[3];
}
void quadCheckedDivide(Quad* out, const Quad* a, int64_t by) {
	if (by == 0) {
		throw std::runtime_error("quad division");
	}
	for (int i = 0; i < 4; ++i) {
		out->lane[i] = a->lane[i] / by;
	}
}
void pairAdd(Pair* out, const Pair* a, const Pair* b) {
	++pairAddCalls;
	out->low = a->low + b->low;
	out->high = a->high + b->high + (out->low < a->low);
}

struct Plugin {
	uint8_t quad, pair;
	Plugin() {
		auto& registry = ext::ExtensionRegistry::instance();
		ext::TypeInfo t;
		t.name = "exttest.quad";
		t.size = 32;
		t.align = 32;
		t.regClass = ext::RegClass::Vector;
		quad = registry.registerType(t);
		t = {};
		t.name = "exttest.pair";
		t.size = 16;
		t.align = 8;
		t.regClass = ext::RegClass::MultiPart;
		t.parts = 2;
		pair = registry.registerType(t);
		const auto quadType = static_cast<TypeId>(quad), pairType = static_cast<TypeId>(pair);

		ext::ExtOpInfo op;
		op.name = "exttest.quad_add";
		op.shape.a = op.shape.b = ext::FieldKind::Value;
		op.sig = {2, quadType, 255, {quadType, quadType}};
		op.traits = ext::TraitPure | ext::TraitCommutative;
		op.nativeFallback = reinterpret_cast<void*>(&quadAdd);
		registry.registerOp(op);

		op = {};
		op.name = "exttest.quad_splat";
		op.shape.a = ext::FieldKind::Value;
		op.sig = {1, quadType, 255, {TypeId::I64}};
		op.traits = ext::TraitPure;
		op.nativeFallback = reinterpret_cast<void*>(&quadSplat);
		registry.registerOp(op);

		op = {};
		op.name = "exttest.quad_sum";
		op.shape.a = ext::FieldKind::Value;
		op.sig = {1, TypeId::I64, 255, {quadType}};
		op.traits = ext::TraitPure;
		op.nativeFallback = reinterpret_cast<void*>(&quadSum);
		registry.registerOp(op);

		// both a fallback and an expansion: the same results either way
		op = {};
		op.name = "exttest.pair_add";
		op.shape.a = op.shape.b = ext::FieldKind::Value;
		op.sig = {2, pairType, 255, {pairType, pairType}};
		op.traits = ext::TraitPure;
		op.nativeFallback = reinterpret_cast<void*>(&pairAdd);
		op.expand = [](ext::ExpandContext& c) {
			const auto low = c.emit(nir::Op::Add, TypeId::I64, 0, c.operand(0, 0), c.operand(1, 0));
			const auto carry = c.emit(nir::Op::Cmp, TypeId::Bool, 2 | 8, low, c.operand(0, 0));
			const auto wide = c.emit(nir::Op::Cast, TypeId::I64, 1, carry);
			const auto high = c.emit(nir::Op::Add, TypeId::I64, 0, c.operand(0, 1), c.operand(1, 1));
			c.setResult(0, low);
			c.setResult(1, c.emit(nir::Op::Add, TypeId::I64, 0, high, wide));
		};
		registry.registerOp(op);

		// expansions only
		op = {};
		op.name = "exttest.pair_make";
		op.shape.a = op.shape.b = ext::FieldKind::Value;
		op.sig = {2, pairType, 255, {TypeId::I64, TypeId::I64}};
		op.traits = ext::TraitPure;
		op.expand = [](ext::ExpandContext& c) {
			c.setResult(0, c.operand(0));
			c.setResult(1, c.operand(1));
		};
		registry.registerOp(op);
		op.name = "exttest.pair_high";
		op.shape.b = ext::FieldKind::Unused;
		op.sig = {1, TypeId::I64, 255, {pairType}};
		op.expand = [](ext::ExpandContext& c) {
			c.setResult(0, c.operand(0, 1));
		};
		registry.registerOp(op);

		// what no backend here can compile: an operation of other targets, and an expansion that is wrong
		op.name = "exttest.gpu_only";
		op.sig = {1, TypeId::I64, 255, {TypeId::I64}};
		op.expand = nullptr;
		op.targets = 1u << 31;
		registry.registerOp(op);
		op.name = "exttest.no_result";
		op.targets = 0;
		op.expand = [](ext::ExpandContext&) {
		};
		registry.registerOp(op);

		ext::registerIntrinsicFor(
		    "exttest.quad_div", &quadCheckedDivide,
		    {nir::makeTypeWord(quadType), nir::makeTypeWord(quadType), nir::makeTypeWord(TypeId::I64)});
	}
};
const Plugin plugin;

std::shared_ptr<const nir::Module> parseModule(const std::string& text) {
	auto parsed = nir::parse(text);
	INFO((parsed.error ? parsed.error->str() : std::string()));
	INFO((parsed.verifierDiagnostics.empty() ? std::string() : parsed.verifierDiagnostics.front().str()));
	REQUIRE(parsed.ok());
	return std::make_shared<const nir::Module>(std::move(*parsed.module));
}

/// Runs `check` with the module compiled by every NIR backend, with the expansions and handlers and without.
template <class Check>
void onEveryBackend(const std::string& text, Check&& check) {
	const auto module = parseModule(text);
	for (const char* name : {"tbc", "tbc-jit", "cpp", "asmjit", "mlir"}) {
		const bool jit = std::string(name) == "tbc-jit";
#ifdef ENABLE_TBC_JIT
		if (jit && !compiler::tbc::jit::jitRuntimeAvailable()) {
			continue;
		}
#else
		if (jit) {
			continue;
		}
#endif
		const auto* backend = nirbackend::NirBackendRegistry::instance().find(jit ? "tbc" : name);
		if (backend == nullptr) {
			continue;
		}
		for (const bool handlers : {true, false}) {
			DYNAMIC_SECTION(name << (handlers ? " with handlers" : " without handlers")) {
				engine::Options options;
				options.setOption("ir.expandExtensions", handlers);
				options.setOption("asmjit.enableIntrinsics", handlers);
				options.setOption("mlir.enableIntrinsics", handlers);
				options.setOption("tracing.verifyNir", true);
				options.setOption("tbc.mode", std::string(jit ? "jit" : "interp"));
				const DumpHandler dumps(options, "extension-type-test");
				auto executable = backend->compile(module, {dumps, options});
				REQUIRE(executable != nullptr);
				check(*executable, handlers);
			}
		}
	}
}

} // namespace

TEST_CASE("extension types: values in slots survive a loop that swaps them", "[extension]") {
	onEveryBackend(R"(nir 1.0
func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = exttest.quad_splat 1:i64 : !exttest.quad
  %2 = exttest.quad_splat 5:i64 : !exttest.quad
  br ^b1(0:i64, %1, %2)
^b1(%4: i64, %5: !exttest.quad, %6: !exttest.quad):
  %7 = cmp.lt.s %4, %0
  condbr %7, ^b2, ^b3
^b2:
  %9 = add %4, 1:i64
  %10 = exttest.quad_add %5, %6 : !exttest.quad
  br ^b1(%9, %6, %10)
^b3:
  %12 = exttest.quad_sum %5 : i64
  ret %12
}
)",
	               [](Executable& executable, bool) {
		               auto f = executable.getInvocableMember<int64_t, int64_t>("f");
		               auto expected = [](int64_t n) {
			               Quad a, b, c;
			               quadSplat(&a, 1);
			               quadSplat(&b, 5);
			               for (int64_t i = 0; i < n; ++i) {
				               quadAdd(&c, &a, &b);
				               a = b;
				               b = c;
			               }
			               return quadSum(&a);
		               };
		               for (int64_t n : {0, 1, 2, 7}) {
			               CHECK(f(n) == expected(n));
		               }
	               });
}

TEST_CASE("extension types: both edges of a branch carry values in slots, one of them a swap", "[extension]") {
	onEveryBackend(R"(nir 1.0
func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = exttest.quad_splat 1:i64 : !exttest.quad
  %2 = exttest.quad_splat 5:i64 : !exttest.quad
  br ^b1(%0, %1, %2)
^b1(%4: i64, %5: !exttest.quad, %6: !exttest.quad):
  %7 = sub %4, 1:i64
  %8 = cmp.gt.s %7, 0:i64
  condbr %8, ^b1(%7, %6, %5), ^b2(%6, %5)
^b2(%10: !exttest.quad, %11: !exttest.quad):
  %12 = exttest.quad_sum %10 : i64
  %13 = exttest.quad_sum %11 : i64
  %14 = mul %13, 100000:i64
  %15 = add %12, %14
  ret %15
}
)",
	               [](Executable& executable, bool) {
		               auto f = executable.getInvocableMember<int64_t, int64_t>("f");
		               // 1 2 3 4 and 5 6 7 8, swapped n - 1 times and then once more by the names of the last block
		               CHECK(f(1) == 8765 + 100000ll * 4321);
		               CHECK(f(2) == 4321 + 100000ll * 8765);
		               CHECK(f(3) == 8765 + 100000ll * 4321);
	               });
}

TEST_CASE("extension types: select, constants, loads and stores with any alignment", "[extension]") {
	onEveryBackend(R"(nir 1.0
func export @f : (bool zext, ptr, ptr) -> i64 {
^b0(%0: bool, %1: ptr, %2: ptr):
  %3 = load %1 : !exttest.quad align 8
  %4 = select %0, %3, x"0100000000000000020000000000000003000000000000000400000000000000":!exttest.quad
  %5 = exttest.quad_add %4, x"0100000000000000010000000000000001000000000000000100000000000000":!exttest.quad : !exttest.quad
  store %2, %5 align 1
  %7 = exttest.quad_sum %4 : i64
  ret %7
}
)",
	               [](Executable& executable, bool) {
		               auto f = executable.getInvocableMember<int64_t, bool, void*, void*>("f");
		               alignas(32) std::array<int64_t, 5> in {99, 5, 6, 7, 8};
		               std::array<char, 40> out {};
		               auto lanes = [&] {
			               std::array<int64_t, 4> lane;
			               std::memcpy(lane.data(), out.data() + 1, 32);
			               return lane;
		               };
		               CHECK(f(true, &in[1], out.data() + 1) == 8765);
		               CHECK(lanes() == std::array<int64_t, 4> {6, 7, 8, 9});
		               CHECK(f(false, &in[1], out.data() + 1) == 4321);
		               CHECK(lanes() == std::array<int64_t, 4> {2, 3, 4, 5});
	               });
}

TEST_CASE("extension types: internal functions take and return them", "[extension]") {
	// the recursion keeps a value of each frame alive across the call
	onEveryBackend(R"(nir 1.0
callee #c0 = internal @sum : (i64, !exttest.quad, !exttest.pair) -> !exttest.quad
callee #c1 = internal @twice : (!exttest.pair) -> !exttest.pair

func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = exttest.quad_splat 0:i64 : !exttest.quad
  %2 = exttest.pair_make -1:i64, 1:i64 : !exttest.pair
  %3 = call #c0(%0, %1, %2)
  %4 = exttest.quad_sum %3 : i64
  ret %4
}

func @sum : (i64, !exttest.quad, !exttest.pair) -> !exttest.quad {
^b0(%0: i64, %1: !exttest.quad, %2: !exttest.pair):
  %3 = cmp.eq %0, 0:i64
  condbr %3, ^b1, ^b2
^b1:
  %5 = exttest.pair_high %2 : i64
  %6 = exttest.quad_splat %5 : !exttest.quad
  ret %6
^b2:
  %8 = sub %0, 1:i64
  %9 = exttest.quad_splat %0 : !exttest.quad
  %10 = call #c1(%2)
  %11 = call #c0(%8, %1, %10)
  %12 = exttest.quad_add %9, %11 : !exttest.quad
  ret %12
}

func @twice : (!exttest.pair) -> !exttest.pair {
^b0(%0: !exttest.pair):
  %1 = exttest.pair_add %0, %0 : !exttest.pair
  ret %1
}
)",
	               [](Executable& executable, bool) {
		               auto f = executable.getInvocableMember<int64_t, int64_t>("f");
		               auto expected = [](int64_t n) {
			               Pair p {~0ull, 1};
			               Quad sum;
			               for (int64_t i = 0; i < n; ++i) {
				               Pair q;
				               pairAdd(&q, &p, &p);
				               p = q;
			               }
			               quadSplat(&sum, static_cast<int64_t>(p.high));
			               for (int64_t i = 1; i <= n; ++i) {
				               Quad q, r;
				               quadSplat(&q, i);
				               quadAdd(&r, &q, &sum);
				               sum = r;
			               }
			               return quadSum(&sum);
		               };
		               for (int64_t n : {0, 1, 5}) {
			               CHECK(f(n) == expected(n));
		               }
	               });
}

TEST_CASE("extension types: a multi-part value is carried in parts, expanded or through the fallback", "[extension]") {
	onEveryBackend(R"(nir 1.0
func export @f : (i64, ptr) -> i64 {
^b0(%0: i64, %1: ptr):
  %2 = load %1 : !exttest.pair
  br ^b1(0:i64, x"00000000000000000000000000000000":!exttest.pair)
^b1(%4: i64, %5: !exttest.pair):
  %6 = cmp.lt.s %4, %0
  condbr %6, ^b2, ^b3
^b2:
  %8 = add %4, 1:i64
  %9 = exttest.pair_add %5, %2 : !exttest.pair
  %10 = cmp.eq %4, 3:i64
  %11 = select %10, %5, %9
  br ^b1(%8, %11)
^b3:
  store %1, %5
  %14 = exttest.pair_high %5 : i64
  ret %14
}
)",
	               [](Executable& executable, bool handlers) {
		               auto f = executable.getInvocableMember<int64_t, int64_t, void*>("f");
		               Pair p {~0ull, 0};
		               const auto before = pairAddCalls;
		               CHECK(f(7, &p) == 5); // six times 2^64 - 1
		               CHECK(p.low == static_cast<uint64_t>(-6));
		               CHECK(p.high == 5);
		               CHECK((pairAddCalls == before) == handlers);
	               });
}

TEST_CASE("extension types: an intrinsic with extension types in its signature may throw", "[extension]") {
	onEveryBackend(R"(nir 1.0
callee #c0 = intrinsic exttest.quad_div : (!exttest.quad, i64) -> !exttest.quad
func export @f : (i64) -> i64 {
^b0(%0: i64):
  %1 = exttest.quad_splat 40:i64 : !exttest.quad
  %2 = call #c0(%1, %0) unwind caller
  %3 = exttest.quad_sum %2 : i64
  ret %3
}
)",
	               [](Executable& executable, bool) {
		               auto f = executable.getInvocableMember<int64_t, int64_t>("f");
		               CHECK(f(2) == 20 + 200 + 2100 + 21000);
		               CHECK_THROWS_WITH(f(0), "quad division");
		               CHECK(f(1) == 40 + 410 + 4200 + 43000);
	               });
}

TEST_CASE("extension types: a slot is reused within a block but not across the loop around it", "[extension]") {
	// %3 is live around the loop while the blocks in it use slots for a few values each
	onEveryBackend(R"(nir 1.0
func export @f : (i64) -> i64 {
^b0(%0: i64):
  br ^b1(0:i64, 0:i64)
^b1(%2: i64, %3: i64):
  %4 = exttest.quad_splat %2 : !exttest.quad
  %5 = exttest.quad_add %4, %4 : !exttest.quad
  %6 = exttest.quad_add %5, %4 : !exttest.quad
  %7 = exttest.quad_sum %6 : i64
  %8 = exttest.quad_splat %7 : !exttest.quad
  %9 = cmp.lt.s %2, %0
  condbr %9, ^b2, ^b3
^b2:
  %11 = exttest.quad_splat 7:i64 : !exttest.quad
  %12 = exttest.quad_add %11, %8 : !exttest.quad
  %13 = exttest.quad_add %12, %8 : !exttest.quad
  %14 = exttest.quad_sum %13 : i64
  %15 = add %14, %3
  %16 = add %2, 1:i64
  br ^b1(%16, %15)
^b3:
  %18 = exttest.quad_sum %8 : i64
  %19 = add %18, %3
  ret %19
}
)",
	               [](Executable& executable, bool) {
		               auto f = executable.getInvocableMember<int64_t, int64_t>("f");
		               auto sumOf = [](int64_t v) {
			               Quad q;
			               quadSplat(&q, v);
			               return quadSum(&q);
		               };
		               auto expected = [&](int64_t n) {
			               int64_t total = 0;
			               for (int64_t i = 0;; ++i) {
				               const auto inner = 3 * sumOf(i);
				               if (i >= n) {
					               return sumOf(inner) + total;
				               }
				               total += sumOf(7) + 2 * sumOf(inner);
			               }
		               };
		               for (int64_t n : {0, 1, 4}) {
			               CHECK(f(n) == expected(n));
		               }
	               });
}

TEST_CASE("extension types: a module is copied only for a backend that lacks something", "[extension]") {
	const auto plain = parseModule(R"(nir 1.0
func export @f : (i64) -> i64 {
^b0(%0: i64):
  ret %0
}
)");
	const auto quads = parseModule(R"(nir 1.0
func export @f : (ptr) -> i64 {
^b0(%0: ptr):
  %1 = load %0 : !exttest.quad align 8
  %2 = exttest.quad_add %1, %1 : !exttest.quad
  %3 = exttest.quad_sum %2 : i64
  ret %3
}
)");
	const auto sum = quads->insts[3].op;
	passes::ExtensionTarget all {[](nir::TypeId) { return true; }, [](uint16_t) { return true; }, {}};
	passes::ExtensionTarget noSum {[](nir::TypeId) { return true; }, [&](uint16_t op) { return op != sum; }, {}};
	passes::ExtensionTarget noType {[](nir::TypeId) { return false; }, [](uint16_t) { return true; }, {}};
	for (const auto& target : {all, noSum, noType, passes::ExtensionTarget {}}) {
		CHECK(passes::supportsExtensions(*plain, target));
		CHECK(passes::legalizedFor(plain, target) == plain);
	}
	CHECK(passes::legalizedFor(quads, all) == quads);
	for (const auto& target : {noSum, noType, passes::ExtensionTarget {}}) {
		CHECK_FALSE(passes::supportsExtensions(*quads, target));
		const auto legal = passes::legalizedFor(quads, target);
		CHECK(legal != quads);
		CHECK(passes::supportsExtensions(*legal, target));
	}
}

TEST_CASE("extension types: what cannot be legalized is an error that names it", "[extension]") {
	// the verifier rejects most of these too: the pass does not rely on it having run
	const auto problem = [](const std::string& text) {
		const auto parsed = nir::parse("nir 1.0\n" + text);
		INFO((parsed.error ? parsed.error->str() : std::string()));
		REQUIRE(parsed.module);
		try {
			(void) passes::legalizedFor(std::make_shared<const nir::Module>(*parsed.module), {});
		} catch (const passes::UnsupportedExtension& e) {
			return std::string(e.what());
		}
		return std::string("no error");
	};
	using Catch::Matchers::ContainsSubstring;
	CHECK_THAT(problem("func export @f : (i64) -> i64 {\n^b0(%0: i64):\n"
	                   "  %1 = exttest.gpu_only %0 : i64\n  ret %1\n}\n"),
	           ContainsSubstring("'exttest.gpu_only' is restricted to other targets and has no fallback"));
	CHECK_THAT(problem("func export @f : (i64) -> i64 {\n^b0(%0: i64):\n"
	                   "  %1 = exttest.no_result %0 : i64\n  ret %1\n}\n"),
	           ContainsSubstring("the expansion of 'exttest.no_result' does not set its result"));
	CHECK_THAT(problem("import #i0 = \"other\" :: \"g\" : (!exttest.quad) -> i64 attrs(noUnwind)\n"
	                   "callee #c0 = imported #i0 : (!exttest.quad) -> i64 attrs(noUnwind)\n"
	                   "func export @f : (i64) -> i64 {\n^b0(%0: i64):\n"
	                   "  %1 = exttest.quad_splat %0 : !exttest.quad\n  %2 = call #c0(%1)\n  ret %2\n}\n"),
	           ContainsSubstring("a call of an external or imported function passes a value of an extension type"));
	CHECK_THAT(problem("callee #c0 = intrinsic exttest.quad_div : (!exttest.quad, i64) -> !exttest.quad\n"
	                   "func export @f : () -> ptr {\n^b0:\n  %0 = exttest.quad_splat 1:i64 : !exttest.quad\n"
	                   "  %1 = funcaddr #c0\n  ret %1\n}\n"),
	           ContainsSubstring("the address of a function with an extension type in its signature"));
	CHECK_THAT(problem("callee #c0 = internal @g : (!exttest.quad) -> i64 attrs(noUnwind)\n"
	                   "func export @f : () -> ptr {\n^b0:\n  %0 = funcaddr #c0\n  ret %0\n}\n"
	                   "func @g : (!exttest.quad) -> i64 attrs(noUnwind) {\n^b0(%0: !exttest.quad):\n"
	                   "  %1 = exttest.quad_sum %0 : i64\n  ret %1\n}\n"),
	           ContainsSubstring("the address of a function with an extension type in its signature"));
	CHECK_THAT(problem("func export @f : (ptr) -> i64 {\n^b0(%0: ptr):\n"
	                   "  %1 = exttest.quad_splat 1:i64 : !exttest.quad\n"
	                   "  %2 = call.indirect %0(%1) : (!exttest.quad) -> i64 attrs(noUnwind)\n  ret %2\n}\n"),
	           ContainsSubstring("an indirect call passes a value of an extension type"));
}

TEST_CASE("extension types: a backend that cannot pass one by value says so", "[extension]") {
	auto parsed = nir::parse(R"(nir 1.0
func export @f : (!exttest.quad) -> i64 {
^b0(%0: !exttest.quad):
  %1 = exttest.quad_sum %0 : i64
  ret %1
}
)");
	REQUIRE(parsed.module);
	// the type has no C ABI, so the verifier rejects the export; a module that was not verified gets a clear error
	const auto& diagnostics = parsed.verifierDiagnostics;
	REQUIRE_FALSE(diagnostics.empty());
	CHECK(diagnostics.front().str().find("NIR-V035") != std::string::npos);
	if (const auto* backend = nirbackend::NirBackendRegistry::instance().find("tbc"); backend != nullptr) {
		const engine::Options options;
		const DumpHandler dumps(options, "extension-type-test");
		CHECK_THROWS_AS(backend->compile(std::make_shared<const nir::Module>(*parsed.module), {dumps, options}),
		                NotImplementedException);
	}
}

} // namespace nautilus::compiler

#endif
