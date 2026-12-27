#include "ExecutionTest.hpp"
#include "nautilus/Engine.hpp"
#include "nautilus/inline.hpp"
#include <catch2/catch_all.hpp>
#include <llvm/AsmParser/Parser.h>
#include <llvm/Bitcode/BitcodeWriter.h>
#include <llvm/IR/LLVMContext.h>
#include <llvm/IR/Module.h>
#include <llvm/Support/SourceMgr.h>
#include <llvm/Support/raw_ostream.h>
#include <sstream>

// What the compiler does with the bitcode of a function. The Clang pass registers bitcode that is what the function
// does; here it is written by hand and adds 100 where the function adds 1, so a result tells which of them ran.
namespace nautilus::engine {
namespace {

using Function = int32_t (*)(int32_t);

/// A function of its own for every test, as a registration is for good.
template <int id>
__attribute__((noinline)) int32_t addOne(int32_t x) {
	return x + 1;
}

void registerIR(Function function, const std::string& text) {
	llvm::LLVMContext context;
	llvm::SMDiagnostic error;
	const auto module = llvm::parseAssemblyString(text, error, context);
	INFO(error.getMessage().str());
	REQUIRE(module != nullptr);
	std::string bitcode;
	llvm::raw_string_ostream stream(bitcode);
	llvm::WriteBitcodeToFile(*module, stream);
	stream.flush();
	registerBitcodePleaseIgnoreThisThanks(reinterpret_cast<void*>(function), bitcode.data(), bitcode.size());
}

void registerSymbol(const std::string& name, void* address) {
	registerSymbolPleaseIgnoreThisThanks(name.data(), name.size(), address);
}

/// A function `name` that returns `x + 100` plus the value `%more`, which `body` computes from `%x`.
std::string addsHundred(const std::string& name, const std::string& body = "  %more = add i32 0, 0\n") {
	return "define i32 @" + name + "(i32 %x) #0 {\n" + body +
	       "  %sum = add i32 %x, 100\n  %result = add i32 %sum, %more\n  ret i32 %result\n}\n" +
	       "attributes #0 = { \"is_target\" }\n";
}

/// Calls `functions` one after the other, each with the result of the one before.
template <Function... functions>
val<int32_t> callAll(val<int32_t> x) {
	((x = invoke(functions, x)), ...);
	return x;
}

template <Function... functions>
int32_t compiledResult(int32_t x) {
	auto engine = nautilus::testing::makeEngine("mlir", [](engine::Options& options) {
		options.setOption("mlir.enableMultithreading", false);
		options.setOption("mlir.inline_invoke_calls", true);
	});
	auto f = engine.registerFunction(callAll<functions...>);
	return f(x);
}

int32_t fortyTwo = 42;
__attribute__((noinline)) int32_t twice(int32_t x) {
	return 2 * x;
}

/// Returns `x` plus the number of functions from `id` on; the bitcode adds 100 instead of 1 and calls the next one.
constexpr int chainLength = 40;
template <int id>
__attribute__((noinline)) int32_t chain(int32_t x) {
	if constexpr (id + 1 < chainLength) {
		return chain<id + 1>(x) + 1;
	}
	return x + 1;
}
template <int id>
void registerChain() {
	if constexpr (id + 1 < chainLength) {
		const auto next = "chain_" + std::to_string(id + 1);
		registerSymbol(next, reinterpret_cast<void*>(&chain<id + 1>));
		registerIR(&chain<id>, "declare i32 @" + next + "(i32)\ndefine i32 @link_" + std::to_string(id) +
		                           "(i32 %x) #0 {\n  %y = call i32 @" + next +
		                           "(i32 %x)\n  %r = add i32 %y, 100\n  ret i32 %r\n}\n"
		                           "attributes #0 = { \"is_target\" }\n");
		registerChain<id + 1>();
	}
}

} // namespace

TEST_CASE("A call with bitcode runs the bitcode", "[inlining][fallback]") {
	registerIR(&addOne<0>, addsHundred("hundred"));
	REQUIRE(compiledResult<&addOne<0>>(5) == 105);
	REQUIRE(compiledResult<&addOne<0>, &addOne<0>>(5) == 205);
}

TEST_CASE("A function whose bitcode cannot be used is called", "[inlining][fallback]") {
	SECTION("no bitcode at all") {
		const std::string text = "not bitcode";
		registerBitcodePleaseIgnoreThisThanks(reinterpret_cast<void*>(&addOne<1>), text.data(), text.size());
		REQUIRE(compiledResult<&addOne<1>>(5) == 6);
	}
	SECTION("a call of a function without an address") {
		registerIR(&addOne<2>, "declare i32 @unknown_function(i32)\n" +
		                           addsHundred("callsUnknown", "  %more = call i32 @unknown_function(i32 %x)\n"));
		REQUIRE(compiledResult<&addOne<2>>(5) == 6);
	}
	SECTION("a variable without an address") {
		registerIR(&addOne<3>, "@unknown_variable = external global i32\n" +
		                           addsHundred("readsUnknown", "  %more = load i32, ptr @unknown_variable\n"));
		REQUIRE(compiledResult<&addOne<3>>(5) == 6);
	}
	SECTION("no function is marked as the target") {
		registerIR(&addOne<4>, "define i32 @unmarked(i32 %x) {\n  ret i32 0\n}\n");
		REQUIRE(compiledResult<&addOne<4>>(5) == 6);
	}
	SECTION("the others are inlined") {
		const std::string text = "not bitcode either";
		registerBitcodePleaseIgnoreThisThanks(reinterpret_cast<void*>(&addOne<5>), text.data(), text.size());
		registerIR(&addOne<6>, addsHundred("afterBroken"));
		REQUIRE(compiledResult<&addOne<5>, &addOne<6>, &addOne<5>>(5) == 107);
	}
}

/// The names of declarations become the addresses that the registry has for them.
TEST_CASE("Bitcode that uses functions and variables of the program", "[inlining][fallback]") {
	registerSymbol("twice_symbol", reinterpret_cast<void*>(&twice));
	registerSymbol("fortyTwo_symbol", &fortyTwo);
	registerIR(&addOne<10>, "declare i32 @twice_symbol(i32)\n@fortyTwo_symbol = external global i32\n" +
	                            addsHundred("usesBoth", "  %a = call i32 @twice_symbol(i32 %x)\n"
	                                                    "  %b = load i32, ptr @fortyTwo_symbol\n"
	                                                    "  %more = add i32 %a, %b\n"));
	REQUIRE(compiledResult<&addOne<10>>(5) == 5 + 100 + 10 + 42);
	fortyTwo = 43;
	REQUIRE(compiledResult<&addOne<10>>(5) == 5 + 100 + 10 + 43);
	fortyTwo = 42;
}

/// Such as the names of an alias and of what it stands for.
TEST_CASE("Bitcode with several names of one address", "[inlining][fallback]") {
	for (const char* name : {"twice_a", "twice_b", "twice_c"}) {
		registerSymbol(name, reinterpret_cast<void*>(&twice));
	}
	for (const char* name : {"fortyTwo_a", "fortyTwo_b", "fortyTwo_c"}) {
		registerSymbol(name, &fortyTwo);
	}
	SECTION("the same declarations") {
		registerIR(&addOne<11>, "declare i32 @twice_a(i32)\ndeclare i32 @twice_b(i32)\ndeclare i32 @twice_c(i32)\n"
		                        "@fortyTwo_a = external global i32\n@fortyTwo_b = external global i32\n"
		                        "@fortyTwo_c = external global i32\n" +
		                            addsHundred("manyNames", "  %a = call i32 @twice_a(i32 %x)\n"
		                                                     "  %b = call i32 @twice_b(i32 %a)\n"
		                                                     "  %c = call i32 @twice_c(i32 %b)\n"
		                                                     "  %d = load i32, ptr @fortyTwo_a\n"
		                                                     "  %e = load i32, ptr @fortyTwo_b\n"
		                                                     "  %f = load i32, ptr @fortyTwo_c\n"
		                                                     "  %g = add i32 %c, %d\n"
		                                                     "  %h = add i32 %g, %e\n"
		                                                     "  %more = add i32 %h, %f\n"));
		REQUIRE(compiledResult<&addOne<11>>(5) == 5 + 100 + 40 + 3 * 42);
	}
	SECTION("declarations that disagree") {
		// twice_a has promises that the other names do not make, twice_c another type; the variable is a constant to
		// one name, and bytes to another one
		registerIR(&addOne<12>, "declare range(i32 0, 8) i32 @twice_a(i32 noundef range(i32 0, 4))\n"
		                        "declare i32 @twice_b(i32)\ndeclare i64 @twice_c(i64)\n"
		                        "@fortyTwo_a = external constant i32\n@fortyTwo_b = external global [4 x i8]\n" +
		                            addsHundred("disagree", "  %a = call i32 @twice_a(i32 3)\n"
		                                                    "  %b = call i32 @twice_b(i32 %x)\n"
		                                                    "  %big = icmp ugt i32 %b, 7\n"
		                                                    "  %c = select i1 %big, i32 1000, i32 0\n"
		                                                    "  %wide = zext i32 %x to i64\n"
		                                                    "  %d = call i64 @twice_c(i64 %wide)\n"
		                                                    "  %e = trunc i64 %d to i32\n"
		                                                    "  %before = load i32, ptr @fortyTwo_a\n"
		                                                    "  store i8 7, ptr @fortyTwo_b\n"
		                                                    "  %after = load i32, ptr @fortyTwo_a\n"
		                                                    "  store i8 42, ptr @fortyTwo_b\n"
		                                                    "  %f = add i32 %a, %c\n"
		                                                    "  %g = add i32 %f, %e\n"
		                                                    "  %h = add i32 %g, %before\n"
		                                                    "  %i = mul i32 %after, 10000\n"
		                                                    "  %more = add i32 %h, %i\n"));
		REQUIRE(compiledResult<&addOne<12>>(50) == 50 + 100 + 6 + 1000 + 100 + 42 + 70000);
		REQUIRE(fortyTwo == 42);
	}
	SECTION("a function whose name is that address") {
		const auto address = [] {
			std::ostringstream text;
			text << "0x" << std::uppercase << std::hex << reinterpret_cast<uintptr_t>(&twice);
			return text.str();
		}();
		registerIR(&addOne<13>, "declare i32 @twice_a(i32)\ndefine i32 @\"" + address +
		                            "\"(i32 %x) noinline {\n  %r = add i32 %x, 1000\n  ret i32 %r\n}\n" +
		                            addsHundred("namedLikeAnAddress", "  %a = call i32 @twice_a(i32 %x)\n"
		                                                              "  %more = call i32 @\"" +
		                                                                  address + "\"(i32 %a)\n"));
		REQUIRE(compiledResult<&addOne<13>>(5) == 5 + 100 + 10 + 1000);
		// the function of the program that has that address, called first
		REQUIRE(compiledResult<&twice, &addOne<13>>(5) == 10 + 100 + 20 + 1000);
	}
}

/// Functions with internal linkage of several source files, which may all have the same name.
TEST_CASE("Several functions of one name", "[inlining][fallback]") {
	registerIR(&addOne<20>, addsHundred("helper"));
	registerIR(&addOne<21>, addsHundred("helper", "  %more = add i32 0, 1000\n"));
	registerIR(&addOne<22>, addsHundred("helper", "  %more = add i32 0, 10000\n"));
	REQUIRE(compiledResult<&addOne<20>, &addOne<21>, &addOne<22>>(5) == 5 + 100 + 1100 + 10100);
}

TEST_CASE("A function that is called directly and by an inlined function", "[inlining][fallback]") {
	registerIR(&addOne<30>, addsHundred("inner"));
	registerSymbol("inner_symbol", reinterpret_cast<void*>(&addOne<30>));
	registerIR(&addOne<31>,
	           "declare i32 @inner_symbol(i32)\n" + addsHundred("outer", "  %more = call i32 @inner_symbol(i32 0)\n"));
	REQUIRE(compiledResult<&addOne<30>, &addOne<31>>(5) == 5 + 100 + 200);
	REQUIRE(compiledResult<&addOne<31>, &addOne<30>>(5) == 5 + 200 + 100);
}

TEST_CASE("Inlining stops somewhere in a long chain of calls", "[inlining][fallback]") {
	registerChain<0>();
	// `inlined` functions add 100, the others 1
	const int32_t added = compiledResult<&chain<0>>(5) - 5;
	const int32_t inlined = (added - chainLength) / 99;
	REQUIRE(added == 100 * inlined + (chainLength - inlined));
	REQUIRE(inlined > 1);
	REQUIRE(inlined < chainLength);
}

} // namespace nautilus::engine
